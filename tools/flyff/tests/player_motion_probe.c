#include <stdio.h>
#include <string.h>
#include "lib/hzmath.h"
#include "player_motion.h"

typedef struct {
  f32 ground;
  f32 wall_x, wall_z;
  v3 knee, probe;
  b32 slope;
  v3 slope_at;
  b32 obstacle, roof, platform, die;
  f32 obstacle_z, roof_y, platform_y, edge;
} Flat;

// a wall across +z at wall_z that the knee-height probe may not cross; records what the mover asked
static v3 slide(void *context, v3 knee, v3 probe) {
  Flat *flat = context;
  flat->knee = knee;
  flat->probe = probe;
  if (knee.z + probe.z > flat->wall_z) probe.z = flat->wall_z - knee.z;
  return probe;
}

static b32 land_slide(void *context, f32 x, f32 z, v3 *out) {
  Flat *flat = context;
  *out = v3_add((v3){x, 0, z}, flat->slope_at);
  return flat->slope;
}

// the prepared terrain ends at x = edge
static b32 height(void *context, f32 x, f32 z, f32 *y) {
  *y = ((Flat *)context)->ground;
  return x < ((Flat *)context)->edge;
}

// NOWALK past wall_x; with die, every cell at z >= 0 is DIE
static u32 attribute(void *context, f32 x, f32 z) {
  Flat *flat = context;
  return x >= flat->wall_x ? FF_ATTR_NOWALK : flat->die && z >= 0 ? FF_ATTR_DIE : FF_ATTR_NONE;
}

// static objects: a wall filling the plane z = obstacle_z and a roof filling y = roof_y
static b32 line(void *context, v3 from, v3 to, f32 *t) {
  Flat *flat = context;
  b32 hit = false;
  f32 u;
  if (flat->obstacle && to.z != from.z && (u = (flat->obstacle_z - from.z) / (to.z - from.z)) >= 0 && u < 1) {
    *t = u;
    hit = true;
  }
  if (flat->roof && to.y != from.y && (u = (flat->roof_y - from.y) / (to.y - from.y)) >= 0 && u < 1 &&
      (!hit || u < *t)) {
    *t = u;
    hit = true;
  }
  return hit;
}

// the roof straight above, as one candidate object
static b32 over(void *context, v3 from, f32 *t) {
  Flat *flat = context;
  if (!flat->roof || from.y > flat->roof_y || from.y + 1 <= flat->roof_y) return false;
  *t = flat->roof_y - from.y;
  return true;
}

// a flat platform top at platform_y over -1 < x < 1
static b32 support(void *context, v3 from, f32 *top, v3 *slide) {
  Flat *flat = context;
  if (!flat->platform || from.x <= -1 || from.x >= 1 || from.y < flat->platform_y ||
      from.y - 1.5f >= flat->platform_y || flat->platform_y < *top)
    return false;
  *top = flat->platform_y;
  *slide = (v3){0};
  return true;
}

static FfMotionWorld world(Flat *flat) {
  return (FfMotionWorld){.context = flat, .slide = slide, .height = height, .attribute = attribute,
                         .land_slide = land_slide, .line = line, .support = support, .over = over};
}

#define SPEED 0.1f

// STAND 0, WALK 1, RUN 2, BACK 3, JUMP1..4 11..14
static int clip_code(const char *clip) {
  static const char *names[] = {"MTI_STAND", "MTI_WALK", "MTI_RUN", "MTI_BACK"};
  for (int i = 0; i < 4; ++i)
    if (!strcmp(clip, names[i])) return i;
  return 10 + (clip[8] - '0');
}

static f32 run_for(FfMotionInput in, i32 frames) {
  Flat flat = {.wall_x = 1e9f, .wall_z = 1e9f, .edge = 1e9f};
  FfMotionWorld w = world(&flat);
  FfMotion m = ff_motion_start((v3){0}, 0);
  for (i32 i = 0; i <= frames; ++i) ff_motion_step(&m, in, SPEED, &w);
  return m.pos.z;
}

// the DIE signal is read after Z only on a step with horizontal motion (ActionMoverCollision.cpp:135, 251-274):
// standing or jumping in place on a DIE cell reports nothing, walking onto one does; prints died after standing,
// after a jump in place has landed (and the steps that took), and the step and z of the walk's entry
static void die_cells(void) {
  Flat flat = {.wall_x = 1e9f, .wall_z = 1e9f, .edge = 1e9f, .die = true};
  FfMotionWorld w = world(&flat);
  FfMotion m = ff_motion_start((v3){0, 0, 5}, 0);
  b32 died = false;
  for (i32 i = 0; i < 5; ++i) ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w), died |= m.died;
  printf("die_standing %d\n", died);
  ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  i32 steps = 1;
  for (; steps < 200 && m.jump != FF_JUMP_NONE; ++steps) ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w), died |= m.died;
  printf("die_jump_in_place %d %d %.6f %d\n", died, steps, m.pos.y, m.ground);
  m = ff_motion_start((v3){0, 0, -0.25f}, 0);
  i32 entry = -1;
  for (i32 i = 0; i < 10 && entry < 0; ++i) {
    ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
    if (m.died) entry = i;
  }
  printf("die_entry %d %.6f\n", entry, m.pos.z);
  // the signal is this step's: once the walk stops on the DIE cell a stationary step reports nothing
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  b32 stopping = m.died;
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("die_after_stop %d %d %d\n", stopping, m.died, m.move);
}

int main(void) {
  die_cells();
  Flat flat = {.wall_x = 1e9f, .wall_z = 1e9f, .edge = 1e9f};
  FfMotionWorld w = world(&flat);

  FfMotion m = ff_motion_start((v3){0}, 0);
  f32 apex = 0;
  i32 apex_frame = 0, land_frame = 0;
  // step 0 only reads the press: the world runs before the commands, so physics starts on step 1
  for (i32 i = 0; i <= 200 && !land_frame; ++i) {
    ff_motion_step(&m, (FfMotionInput){.jump = i == 0}, SPEED, &w);
    if (m.pos.y > apex) apex = m.pos.y, apex_frame = i;
    if (i > 1 && m.ground) land_frame = i;
  }
  printf("jump_apex %.6f\njump_apex_frame %d\njump_land_frame %d\n", apex, apex_frame, land_frame);
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("jump_state_after_landing %d\n", m.jump);

  printf("run_60 %.6f\n", run_for((FfMotionInput){.ahead = 1}, 60));
  printf("walk_60 %.6f\n", run_for((FfMotionInput){.ahead = 1, .walk = true}, 60));
  printf("back_60 %.6f\n", run_for((FfMotionInput){.ahead = -1}, 60));
  printf("back_walk_60 %.6f\n", run_for((FfMotionInput){.ahead = -1, .walk = true}, 60));

  m = ff_motion_start((v3){0}, 0);
  for (i32 i = 0; i <= 30; ++i) ff_motion_step(&m, (FfMotionInput){.turn = 1}, SPEED, &w);
  printf("turn_left_30 %.6f\n", m.angle);
  m = ff_motion_start((v3){0}, 0);
  for (i32 i = 0; i <= 30; ++i) ff_motion_step(&m, (FfMotionInput){.turn = -1}, SPEED, &w);
  printf("turn_right_30 %.6f\n", m.angle);
  printf("standing_turn_xz %.9g %.9g\n", m.pos.x, m.pos.z);
  // A held into Space: OBJMSG_JUMP stops the turn, and the held A is refused in the air
  m = ff_motion_start((v3){0}, 0);
  ff_motion_step(&m, (FfMotionInput){.turn = 1}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){.turn = 1, .jump = true}, SPEED, &w);
  f32 jump_angle = m.angle;
  i32 jump_turn = m.turn;
  for (i32 i = 0; i < 200 && m.jump != FF_JUMP_NONE; ++i) ff_motion_step(&m, (FfMotionInput){.turn = 1}, SPEED, &w);
  printf("turn_into_jump %d %.6f\n", jump_turn, m.angle - jump_angle);

  m = ff_motion_start((v3){0}, 0);
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){.ahead = 1, .jump = true}, SPEED, &w);
  f32 takeoff_z = m.pos.z, takeoff_angle = m.angle;
  i32 air = 0;
  while (m.jump != FF_JUMP_NONE && air < 200) {
    ff_motion_step(&m, (FfMotionInput){.turn = 1, .ahead = -1}, SPEED, &w);
    ++air;
  }
  printf("air_frames %d\nair_distance %.6f\nair_angle_change %.6f\n", air, m.pos.z - takeoff_z, m.angle - takeoff_angle);

  m = ff_motion_start((v3){0, 300, 0}, 0);
  m.ground = 0;
  i32 terminal_frame = 0, fall_state_frame = 0;
  f32 dy = 0;
  for (i32 i = 1; i <= 200; ++i) {
    f32 y = m.pos.y;
    ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
    dy = m.pos.y - y;
    if (!terminal_frame && m.vy <= -0.5f) terminal_frame = i;
    if (!fall_state_frame && m.jump == FF_JUMP_FALL) fall_state_frame = i;
  }
  printf("terminal_vy %.6f\nterminal_frame %d\nterminal_dy %.6f\nfall_state_frame %d\n", m.vy, terminal_frame, dy,
         fall_state_frame);

  m = ff_motion_start((v3){0}, 0);
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  m.pos = (v3){0};
  flat.ground = 0.2f;
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("step_up_y %.6f\n", m.pos.y);
  flat.ground = -0.2f;
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("step_down_y %.6f\n", m.pos.y);
  flat.ground = 0;
  // a running mover meets ground lower by 0.25 m plus that step's fall, less or more 5 mm: the first lands on it, the
  // second leaves the ground
  m = ff_motion_start((v3){0}, 0);
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  flat.ground = -100;
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  f32 fall = m.pos.y;
  printf("ledge_fall %.6f\n", fall);
  for (i32 k = 0; k < 2; ++k) {
    m = ff_motion_start((v3){0}, 0);
    ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
    flat.ground = fall - 0.25f + (k ? -0.005f : 0.005f);
    ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
    printf("ledge_%s %.6f %d\n", k ? "over" : "under", m.pos.y, m.ground);
    flat.ground = 0;
  }

  m = ff_motion_start((v3){0}, 0);
  flat.wall_x = 0.5f;
  for (i32 i = 0; i < 40; ++i) ff_motion_step(&m, (FfMotionInput){.ahead = 1, .turn = i < 10 ? 1 : 0}, SPEED, &w);
  printf("nowalk_x %.6f\nnowalk_z %.6f\n", m.pos.x, m.pos.z);
  flat.wall_x = 1e9f;

  m = ff_motion_start((v3){0}, 0);
  ff_motion_set_dest(&m, (v3){10, 0, 9.8f});
  i32 frames = 0;
  while (m.has_dest && frames < 1000) {
    ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
    if (m.has_dest) ++frames;
  }
  printf("arrival_frames %d\narrival_x %.6f\narrival_z %.6f\narrival_moving %d\n", frames, m.pos.x, m.pos.z, m.move);
  m = ff_motion_start((v3){0}, 0);
  ff_motion_set_dest(&m, (v3){10, 0, 0});
  frames = 0;
  while (m.has_dest && frames < 1000) {
    ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
    if (m.has_dest) ++frames;
  }
  printf("arrival_axis_frames %d\narrival_axis_x %.6f\narrival_axis_z %.6f\narrival_axis_moving %d\n", frames, m.pos.x,
         m.pos.z, m.move);

  // a click from (1, 0) to (0, 1), checked from (0.5, 1) facing +X: X has not crossed, Z sits on the destination
  m = ff_motion_start((v3){1, 0, 0}, 0);
  ff_motion_set_dest(&m, (v3){0, 0, 1});
  m.pos = (v3){0.5f, 0, 1};
  m.angle = ff_motion_angle(90);
  m.move = FF_MOVE_FORWARD;
  ff_motion_process(&m, 0, &w);
  printf("arrival_equal_z %d %.6f\n", m.has_dest, m_sinf(ff_motion_heading(&m)));

  m = ff_motion_start((v3){0, 2, 0}, 0);
  flat.ground = 2;
  flat.wall_z = 1;
  ff_motion_command(&m, (FfMotionInput){.ahead = 1});
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("wall_knee_y %.6f\nwall_probe_z %.9g\n", flat.knee.y, flat.probe.z);
  for (i32 i = 1; i < 30; ++i) ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("wall_z_30 %.9g\n", m.pos.z);
  flat.wall_z = 1e9f;
  flat.ground = 0;

  f32 clock = 0;
  u32 coarse = 0, fine = 0;
  for (i32 i = 0; i < 5; ++i) coarse += ff_motion_ticks(&clock, 0.2f);
  clock = 0;
  for (i32 i = 0; i < 60; ++i) fine += ff_motion_ticks(&clock, 0.0167f);
  printf("ticks_5x200 %u\nticks_60x16_7 %u\n", coarse, fine);
  clock = 0.5f;
  u32 hitch = ff_motion_ticks(&clock, 2.5f);
  printf("ticks_hitch %u\nclock_after_hitch %.6f\n", hitch, clock);
  clock = 0;
  u32 batches = 0;
  for (i32 i = 0; i < 4; ++i) batches += ff_motion_ticks(&clock, 0.3f);
  batches += ff_motion_ticks(&clock, 0.8f);
  printf("ticks_2s_batches %u\n", batches);
  clock = 0;
  u32 long_frame = ff_motion_ticks(&clock, 0.9f);
  printf("ticks_900ms %u\n", long_frame);
  clock = 0;
  u32 second = ff_motion_ticks(&clock, 1.0f);
  f32 after_second = clock;
  clock = 0;
  printf("ticks_1000ms %u %.6f %u\n", second, after_second, ff_motion_ticks(&clock, 0.999f));

  m = ff_motion_start((v3){0}, 0);
  clock = 0;
  m.jump_latch = true;
  u32 idle = ff_motion_ticks(&clock, 0.005f);
  for (u32 i = 0; i < idle; ++i) ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  u32 next = ff_motion_ticks(&clock, 0.016f);
  for (u32 i = 0; i < next; ++i) ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("latch_idle_ticks %u\nlatch_next_ticks %u\nlatch_jumped %d\n", idle, next, m.jump != FF_JUMP_NONE);
  m = ff_motion_start((v3){0}, 0);
  for (i32 i = 0; i < 3; ++i) ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  i32 held = m.jump != FF_JUMP_NONE;
  for (i32 i = 0; i < 200 && m.jump != FF_JUMP_NONE; ++i) ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  printf("held_jumps %d\nheld_rejumps %d\n", held, m.jump == FF_JUMP_TAKEOFF || m.jump == FF_JUMP_RISE);

  m = ff_motion_start((v3){0}, 0);
  ff_motion_set_dest(&m, (v3){0, 0, 20});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  i32 following = m.has_dest;
  ff_motion_step(&m, (FfMotionInput){.turn = 1}, SPEED, &w);
  i32 dest_after_turn = m.has_dest;
  ff_motion_step(&m, (FfMotionInput){.turn = 1}, SPEED, &w);
  printf("dest_following %d\ndest_after_turn %d\nturned_after_turn %d\n", following, dest_after_turn, m.angle != 0);
  m = ff_motion_start((v3){0}, 0);
  ff_motion_set_dest(&m, (v3){0, 0, 20});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  printf("dest_after_jump %d\njumped_from_dest %d\n", m.has_dest, m.jump != FF_JUMP_NONE);
  ff_motion_set_dest(&m, (v3){0, 0, 20});
  ff_motion_step(&m, (FfMotionInput){.turn = 1}, SPEED, &w);
  printf("dest_kept_turn_midair %d\n", m.has_dest);
  m = ff_motion_start((v3){0}, 0);
  ff_motion_set_dest(&m, (v3){0, 0, 40});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  i32 kept_forward = m.has_dest;
  ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  f32 click_takeoff_z = m.pos.z;
  i32 click_air = 0, cleared_on_jump = !m.has_dest;
  do {
    ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
    ++click_air;
  } while (!m.ground && click_air < 200);
  f32 click_air_distance = m.pos.z - click_takeoff_z;
  for (i32 i = 0; i < 10 && m.jump != FF_JUMP_NONE; ++i) ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("dest_kept_forward %d\ndest_cleared_on_click_jump %d\nclick_jump_frames %d\nclick_jump_distance %.6f\n"
         "click_jump_landed_moving %d\n", kept_forward, cleared_on_jump, click_air, click_air_distance, m.move);
  ff_motion_set_dest(&m, (v3){0, 0, 80});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  ff_motion_set_dest(&m, (v3){0, 0, 80});
  ff_motion_step(&m, (FfMotionInput){.ahead = -1}, SPEED, &w);
  i32 kept_refused_back = m.has_dest;
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("dest_kept_refused_back %d\ndest_kept_refused_forward %d\n", kept_refused_back, m.has_dest);
  m = ff_motion_start((v3){0}, 0);
  ff_motion_set_dest(&m, (v3){0, 0, 40});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  ff_motion_step(&m, (FfMotionInput){.ahead = -1}, SPEED, &w);
  printf("dest_after_back %d\nback_move %d\n", m.has_dest, m.move);

  m = ff_motion_start((v3){3, 0, 4}, 0);
  ff_motion_set_dest(&m, m.pos);
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("dest_on_spot %d\ndest_on_spot_moving %d\ndest_on_spot_angle %.6f\n", m.has_dest, m.move, m.angle);
  for (i32 i = 0; i < 5; ++i) ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("dest_on_spot_arrived %d\ndest_on_spot_x %.6f\ndest_on_spot_z %.6f\n", m.has_dest, m.pos.x, m.pos.z);
  // GetDegree's whole degrees: a destination 1 m to +x and 1 m to +z, and one just short of due -x
  m = ff_motion_start((v3){0}, 0);
  ff_motion_set_dest(&m, (v3){1, 0, 1});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  f32 diagonal = m.angle;
  m = ff_motion_start((v3){0}, 0);
  ff_motion_set_dest(&m, (v3){-10, 0, 0.01f});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("degree_diagonal %.6f\ndegree_west %.6f\n", diagonal, m.angle);
  // already running at SetAngle(12), 11.997070, a click whose GetDegree is 11 is a void TURNMOVE
  m = ff_motion_start((v3){0}, 0);
  ff_motion_process(&m, SPEED, &w);
  ff_motion_click(&m, (FfMotionInput){0},
                  (v3){50 * m_sinf(12.5f * (f32)M_PI / 180), 0, 50 * m_cosf(12.5f * (f32)M_PI / 180)});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  f32 running = m.angle;
  ff_motion_process(&m, SPEED, &w);
  ff_motion_click(&m, (FfMotionInput){0}, (v3){m.pos.x + 2.1f, 0, m.pos.z + 10.1f});
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("turnmove_running %.6f\nturnmove_same_degree %.6f\n", running, m.angle);

  m = ff_motion_start((v3){0, 0.1f, 0}, 0);
  m.ground = 0;
  flat.slope = true;
  flat.slope_at = (v3){0.05f, -0.15f, 0.02f};
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("slope_x %.6f\nslope_y %.6f\nslope_z %.6f\nslope_ground %d\n", m.pos.x, m.pos.y, m.pos.z, m.ground);
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("slope_x_next %.6f\nslope_ground_next %d\n", m.pos.x, m.ground);
  flat.slope = false;
  m = ff_motion_start((v3){0, 0.1f, 0}, 0);
  m.ground = 0;
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("flat_y %.6f\nflat_ground %d\n", m.pos.y, m.ground);
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("flat_x_next %.6f\nflat_ground_next %d\n", m.pos.x, m.ground);

  flat.platform = true;
  flat.platform_y = 2;
  m = ff_motion_start((v3){0, 5, 0}, M_PI / 2);
  m.ground = 0;
  for (i32 i = 0; i < 200 && m.ground != 1; ++i) ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("platform_y %.6f\nplatform_ground %d\n", m.pos.y, m.ground);
  for (i32 i = 0; i < 5; ++i) ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("platform_walk_x %.6f\nplatform_walk_y %.6f\n", m.pos.x, m.pos.y);
  for (i32 i = 0; i < 200 && (m.pos.y > 0 || m.ground != 1); ++i)
    ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("off_platform_x %.6f\noff_platform_y %.6f\n", m.pos.x, m.pos.y);
  flat.platform = false;

  flat.roof = true;
  flat.roof_y = 3;
  m = ff_motion_start((v3){0}, 0);
  f32 roof_top = 0, roof_vy = 0;
  ff_motion_step(&m, (FfMotionInput){.jump = true}, SPEED, &w);
  for (i32 i = 0; i < 200 && m.jump != FF_JUMP_NONE; ++i) {
    f32 vy = m.vy;
    ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
    if (m.pos.y > roof_top) roof_top = m.pos.y;
    if (vy > 0 && m.vy < 0 && !roof_vy) roof_vy = m.vy;
  }
  printf("roof_top %.6f\nroof_vy %.6f\nroof_landed_y %.6f\n", roof_top, roof_vy, m.pos.y);
  flat.roof = false;

  m = ff_motion_start((v3){0, 0.1f, 0}, 0);
  m.ground = 0;
  flat.slope = true;
  flat.slope_at = (v3){0.05f, -0.15f, 0.02f};
  flat.edge = 0.02f;
  ff_motion_step(&m, (FfMotionInput){0}, SPEED, &w);
  printf("edge_slide_x %.6f\nedge_slide_y %.6f\nedge_slide_ground %d\n", m.pos.x, m.pos.y, m.ground);
  flat.slope = false;
  flat.edge = 1e9f;

  // clips in the client's order (process, then commands), a landing clip of 10 motion frames lasting 21 steps
  for (i32 run = 0; run < 2; ++run) {
    m = ff_motion_start((v3){0}, 0);
    const char *last = "";
    i32 landing = 0, loops = 0;
    printf("clips_%s", run ? "running" : "standing");
    for (i32 i = 0; i < 160; ++i) {
      ff_motion_process(&m, SPEED, &w);
      ff_motion_command(&m, (FfMotionInput){.ahead = run, .jump = i == 1});
      if (m.jump == FF_JUMP_LAND) landing = 21;
      else if (landing > 0) --landing;
      b32 loop;
      const char *clip = ff_motion_clip(&m, landing > 0, &loop);
      loops |= loop << (clip[4] == 'J' ? 0 : 1);
      if (strcmp(clip, last)) printf(" %d %d", i, clip_code(clip));
      last = clip;
    }
    printf("\nclips_%s_loops %d\n", run ? "running" : "standing", loops);
  }
  m = ff_motion_start((v3){0}, 0);
  ff_motion_command(&m, (FfMotionInput){.ahead = -1});
  b32 back_loop;
  int back_clip = clip_code(ff_motion_clip(&m, false, &back_loop));
  printf("clip_back %d\nclip_back_loop %d\n", back_clip, back_loop);

  FfCamera c = ff_camera_start();
  printf("cam_start_distance %.6f\ncam_start_pitch %.6f\n", ff_camera_distance(&c), ff_camera_pitch(&c));
  c.zoom = 0;
  printf("cam_zoom0_distance %.6f\ncam_zoom0_pitch %.6f\n", ff_camera_distance(&c), ff_camera_pitch(&c));
  c.zoom = 7;
  printf("cam_zoom7_distance %.6f\ncam_zoom7_pitch %.6f\n", ff_camera_distance(&c), ff_camera_pitch(&c));
  c = ff_camera_start();
  ff_camera_wheel(&c, 1);
  printf("wheel_one %.6f\n", c.zoom);
  ff_camera_wheel(&c, 5);
  printf("wheel_max %.6f\n", c.zoom);
  ff_camera_wheel(&c, -40);
  printf("wheel_min %.6f\n", c.zoom);
  // one notch in then one out at the far limit, as two messages: the first clamps, so the pair ends 0.5 closer
  FfCamera far = ff_camera_start();
  far.zoom = 7;
  ff_camera_wheel(&far, 1);
  ff_camera_wheel(&far, -1);
  printf("wheel_in_out_at_max %.6f\n", far.zoom);
  ff_camera_keys(&c, (FfCameraKeys){.page_up = true});
  printf("pageup_from_min %.6f\n", c.zoom);
  for (i32 i = 0; i < 5; ++i) ff_camera_keys(&c, (FfCameraKeys){.page_down = true});
  printf("pagedown_5 %.6f\n", c.zoom);
  for (i32 i = 0; i < 20; ++i) ff_camera_keys(&c, (FfCameraKeys){.page_down = true});
  printf("pagedown_max %.6f\n", c.zoom);
  for (i32 i = 0; i < 20; ++i) ff_camera_keys(&c, (FfCameraKeys){.page_up = true});
  printf("pageup_min %.6f\n", c.zoom);
  c = ff_camera_start();
  ff_camera_drag(&c, 10, 0);
  printf("drag_rotx_10px %.6f\n", c.rotx);
  ff_camera_drag(&c, 0, 1000);
  printf("drag_roty_max %.6f\ndrag_pitch_max %.6f\n", c.roty, ff_camera_pitch(&c));
  ff_camera_drag(&c, 0, -5000);
  printf("drag_roty_min %.6f\n", c.roty);
  // one held arrow each way, a 10 px vertical drag well inside the pitch clamp, and PageDown after the wheel's -1.5
  c = ff_camera_start();
  c.rotx = 100;
  ff_camera_keys(&c, (FfCameraKeys){.right = true});
  f32 arrow_right = c.rotx - 100;
  c.rotx = 100;
  ff_camera_keys(&c, (FfCameraKeys){.left = true});
  printf("cam_arrow_yaw %.6f %.6f\n", arrow_right, c.rotx - 100);
  c = ff_camera_start();
  c.roty = 0;
  ff_camera_drag(&c, 0, 10);
  printf("cam_drag_pitch_10px %.6f\n", c.roty);
  c = ff_camera_start();
  ff_camera_wheel(&c, -40);
  f32 wheeled = c.zoom;
  ff_camera_keys(&c, (FfCameraKeys){.page_down = true});
  printf("cam_page_down_from_wheel %.6f %.6f\n", wheeled, c.zoom);
  printf("cam_planes %.6f %.6f %.6f\n", FF_CAMERA_NEAR, FF_CAMERA_FAR, FF_CAMERA_FOV);
  c = ff_camera_start();
  ff_camera_frame(&c, 0, 4);
  printf("cam_first_eye_z %.6f\n", ff_camera_eye(&c, (v3){0}).z);
  for (i32 i = 0; i < 200; ++i) ff_camera_frame(&c, 0, 4);
  v3 eye = ff_camera_eye(&c, (v3){0});
  printf("cam_eye_y %.6f\ncam_eye_z %.6f\ncam_target_y %.6f\n", eye.y, eye.z, ff_camera_target((v3){0}).y);
  ff_camera_frame(&c, 90, 4);
  printf("cam_ease_x %.6f\n", ff_camera_eye(&c, (v3){0}).x);

  c = ff_camera_start();
  ff_camera_lock(&c, 90);
  ff_camera_frame(&c, 90, 15);
  printf("login_locked %d\nlogin_offset_x %.6f\nlogin_offset_y %.6f\n", c.locked, c.offset.x, c.offset.y);
  for (i32 i = 0; i < 300; ++i) ff_camera_frame(&c, 90, 4);
  v3 settled = c.offset;
  for (i32 i = 0; i < 300; ++i) ff_camera_frame(&c, 180, 4);
  printf("locked_settled_x %.6f\nlocked_click_turn_moved %.6f\n", settled.x, v3_length(v3_sub(c.offset, settled)));
  ff_camera_drag(&c, 100, 0);
  f32 orbit = c.rotx;
  ff_camera_recentre(&c, 180, true, true);
  f32 held_right = c.rotx;
  ff_camera_recentre(&c, 180, false, false);
  f32 no_keys = c.rotx;
  ff_camera_recentre(&c, 180, false, true);
  for (i32 i = 0; i < 300; ++i) ff_camera_frame(&c, 180, 4);
  printf("orbit_rotx %.6f\nrecentre_held_right %.6f\nrecentre_no_keys %.6f\nrecentre_rotx %.6f\n"
         "recentred_x %.6f\nrecentred_z %.6f\n", orbit, held_right, no_keys, c.rotx, c.offset.x, c.offset.z);

  // the move keys as held levels: W over S, A over D, then through the public step
  FfMotionInput both = ff_motion_keys(true, true, true, true, false, false);
  m = ff_motion_start((v3){0}, 0);
  for (i32 i = 0; i < 3; ++i) ff_motion_step(&m, ff_motion_keys(true, true, false, false, false, false), .1f, &w);
  printf("keys_both %d %d\nkeys_ws_moved %.6f\n", both.ahead, both.turn, m.pos.z);
  // camera keys come after the step's camera process: the first RIGHT from a settled eye moves it only next step
  flat.ground = 0;
  flat.obstacle = false;
  c = ff_camera_start();
  ff_camera_lock(&c, 0);
  for (i32 i = 0; i < 300; ++i) ff_camera_update(&c, 0, (v3){0}, (FfCameraKeys){0}, &w);
  v3 e0 = ff_camera_update(&c, 0, (v3){0}, (FfCameraKeys){0}, &w);
  v3 e1 = ff_camera_update(&c, 0, (v3){0}, (FfCameraKeys){.right = true}, &w);
  v3 e2 = ff_camera_update(&c, 0, (v3){0}, (FfCameraKeys){0}, &w);
  printf("key_first_step_dx %.6f\nkey_next_step_dx %.6f\n", e1.x - e0.x, e2.x - e1.x);
  // UP and DOWN held at the pitch limit clamp one after the other, so the tilt settles 2 degrees under it
  c.roty = 80 - c.zoom * 4;
  for (i32 i = 0; i < 3; ++i) ff_camera_update(&c, 0, (v3){0}, (FfCameraKeys){.up = true, .down = true}, &w);
  printf("updown_at_limit %.6f\n", c.roty);
  // W with RIGHT held: each step's recentre undoes the turn before it shows, so the eyes match W alone
  FfCamera plain = ff_camera_start(), turned = plain;
  FfMotion mp = ff_motion_start((v3){0}, 0), mt = mp;
  f32 apart = 0;
  for (i32 i = 0; i < 20; ++i) {
    FfMotionInput run = ff_motion_keys(true, false, false, false, false, false);
    ff_camera_recentre(&plain, mp.angle, false, true);
    ff_camera_recentre(&turned, mt.angle, false, true);
    ff_motion_step(&mp, run, .1f, &w);
    ff_motion_step(&mt, run, .1f, &w);
    v3 a = ff_camera_update(&plain, mp.angle, mp.pos, (FfCameraKeys){0}, &w);
    v3 b = ff_camera_update(&turned, mt.angle, mt.pos, (FfCameraKeys){.right = true}, &w);
    apart = m_maxf(apart, v3_length(v3_sub(a, b)));
  }
  printf("wasd_right_apart %.6f\n", apart);

  c = ff_camera_start();
  ff_camera_lock(&c, 0);
  for (i32 i = 0; i < 300; ++i) ff_camera_frame(&c, 0, 4);
  flat.ground = 0;
  v3 clear = ff_camera_view(&c, (v3){0}, &w);
  flat.obstacle = true;
  flat.obstacle_z = -5;
  v3 blocked = ff_camera_view(&c, (v3){0}, &w);
  printf("clear_eye_z %.6f\nblocked_eye_z %.6f\nblocked_length %.6f\n", clear.z, blocked.z, c.length);
  flat.obstacle = false;
  f32 full = v3_length(v3_sub(ff_camera_eye(&c, (v3){0}), ff_camera_target((v3){0})));
  i32 recover_steps = 0;
  f32 first_back = 0;
  v3 back;
  do {
    back = ff_camera_view(&c, (v3){0}, &w);
    if (!recover_steps) first_back = v3_length(v3_sub(back, ff_camera_target((v3){0})));
    ++recover_steps;
  } while (c.recovering && recover_steps < 200);
  printf("clear_length %.6f\nrecover_first %.6f\nrecover_steps %d\nrecovered_eye_z %.6f\n", full, first_back,
         recover_steps, back.z);
  flat.ground = 5;
  v3 buried = ff_camera_view(&c, (v3){0, 5, 0}, &w);
  flat.ground = 8;
  v3 hill = ff_camera_view(&c, (v3){0, 5, 0}, &w);
  printf("terrain_clear_eye_y %.6f\nterrain_hit_eye_y %.6f\nterrain_hit_crashed %d\n", buried.y, hill.y, c.crashed);
  flat.ground = 0;

  v3 from = {0, 10, 10}, at = {0, 1, 0};
  v3 fwd = v3_normalize(v3_sub(at, from));
  v3 centre = ff_camera_pick_ray(from, at, 1600, 900, 800, 450);
  v3 top = ff_camera_pick_ray(from, at, 1600, 900, 800, 0);
  v3 edge = ff_camera_pick_ray(from, at, 1600, 900, 1600, 450);
  printf("pick_centre_dot %.6f\npick_top_degrees %.6f\npick_top_up %d\npick_edge_degrees %.6f\npick_edge_x %.6f\n",
         v3_dot(centre, fwd), m_acosf(v3_dot(v3_normalize(top), fwd)) * (180.0f / M_PI), top.y > centre.y,
         m_acosf(v3_dot(v3_normalize(edge), fwd)) * (180.0f / M_PI), edge.x);
  return 0;
}
