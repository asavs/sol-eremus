#include <stdio.h>
#include "lib/hzmath.h"
#include "player_motion.h"

typedef struct {
  f32 ground;
  f32 wall_x;
} Flat;

static v3 slide(void *context, v3 knee, v3 probe) {
  return probe;
}

static b32 height(void *context, f32 x, f32 z, f32 *y) {
  *y = ((Flat *)context)->ground;
  return true;
}

static u32 attribute(void *context, f32 x, f32 z) {
  return x >= ((Flat *)context)->wall_x ? FF_ATTR_NOWALK : FF_ATTR_NONE;
}

static FfMotionWorld world(Flat *flat) {
  return (FfMotionWorld){.context = flat, .slide = slide, .height = height, .attribute = attribute};
}

#define SPEED 0.1f

static f32 run_for(FfMotionInput in, i32 frames) {
  Flat flat = {0, 1e9f};
  FfMotionWorld w = world(&flat);
  FfMotion m = ff_motion_start((v3){0}, 0);
  for (i32 i = 0; i < frames; ++i) ff_motion_step(&m, in, SPEED, &w);
  return m.pos.z;
}

int main(void) {
  Flat flat = {0, 1e9f};
  FfMotionWorld w = world(&flat);

  FfMotion m = ff_motion_start((v3){0}, 0);
  f32 apex = 0;
  i32 apex_frame = 0, land_frame = 0;
  for (i32 i = 1; i <= 200 && !land_frame; ++i) {
    ff_motion_step(&m, (FfMotionInput){.jump = i == 1}, SPEED, &w);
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
  for (i32 i = 0; i < 30; ++i) ff_motion_step(&m, (FfMotionInput){.turn = 1}, SPEED, &w);
  printf("turn_left_30 %.6f\n", m.angle);
  m = ff_motion_start((v3){0}, 0);
  for (i32 i = 0; i < 30; ++i) ff_motion_step(&m, (FfMotionInput){.turn = -1}, SPEED, &w);
  printf("turn_right_30 %.6f\n", m.angle);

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
  m.ground = false;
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
  flat.ground = 0.2f;
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("step_up_y %.6f\n", m.pos.y);
  flat.ground = -0.2f;
  ff_motion_step(&m, (FfMotionInput){.ahead = 1}, SPEED, &w);
  printf("step_down_y %.6f\n", m.pos.y);
  flat.ground = 0;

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
  ff_camera_keys(&c, 0, 0, true, false);
  printf("pageup_from_min %.6f\n", c.zoom);
  for (i32 i = 0; i < 5; ++i) ff_camera_keys(&c, 0, 0, false, true);
  printf("pagedown_5 %.6f\n", c.zoom);
  for (i32 i = 0; i < 20; ++i) ff_camera_keys(&c, 0, 0, false, true);
  printf("pagedown_max %.6f\n", c.zoom);
  for (i32 i = 0; i < 20; ++i) ff_camera_keys(&c, 0, 0, true, false);
  printf("pageup_min %.6f\n", c.zoom);
  c = ff_camera_start();
  ff_camera_drag(&c, 10, 0);
  printf("drag_rotx_10px %.6f\n", c.rotx);
  ff_camera_drag(&c, 0, 1000);
  printf("drag_roty_max %.6f\ndrag_pitch_max %.6f\n", c.roty, ff_camera_pitch(&c));
  ff_camera_drag(&c, 0, -5000);
  printf("drag_roty_min %.6f\n", c.roty);
  c = ff_camera_start();
  ff_camera_frame(&c, 0);
  v3 eye = ff_camera_eye(&c, (v3){0});
  printf("cam_eye_y %.6f\ncam_eye_z %.6f\ncam_target_y %.6f\n", eye.y, eye.z, ff_camera_target((v3){0}).y);
  ff_camera_frame(&c, 90);
  printf("cam_ease_x %.6f\n", ff_camera_eye(&c, (v3){0}).x);
  return 0;
}
