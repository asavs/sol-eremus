// Route finder for the parity runner's walks: prints ground waypoints from (sx, sz) to within reach of
// (gx, gz) that the client's own mover (ff_motion_process over src/flyff/motion_world.h: the knee probe at the
// ground's height, X then Z against the height attribute, the support and the window edge) walks straight between
// without meeting anything, so the runner can click the ground along them the way a player who knows the streets would.
// Coordinates are the trace's server frame (x east, z north); the engine's frame negates z.
//
// cc -std=c11 -O2 -isystem hz/src -I .flyff-build/project/src/flyff tools/flyff/parity/route.c -lm -o route
// ./route sx sz gx gz reach
#include "lib/hzmath.h"
#include <stdio.h>
#include <stdlib.h>
#include "collision.h"

typedef int EcsWorld, AssetSystem, FfModelInstance;
void ff_model_release(EcsWorld *, AssetSystem *, FfModelInstance *);
i32 ff_model_motion_id(EcsWorld *, AssetSystem *, FfModelInstance *, u32);
i32 ff_model_play(EcsWorld *, AssetSystem *, FfModelInstance *, const char *, b32, b32);
void ff_model_speed(EcsWorld *, FfModelInstance *, f32);
b32 ff_model_spawn_binding(EcsWorld *, AssetSystem *, u32, u32, i32, Transform, FfModelInstance *);
b32 ff_model_spawn_asset(EcsWorld *, AssetSystem *, CString, Transform, FfModelInstance *);
#include "world.h"
#include "motion_world.h"

#define CELL 0.5f
#define MARGIN 40.0f
// the avatar's propMover fSpeed in metres a step
#define SPEED 0.1f

static f32 x0, z0, clearance;
static int nx, nz;

static v3 ground(f32 x, f32 z) {
  v3 p = {x, 0, z};
  flyff_world_height(x, z, &p.y);
  return p;
}

// a click from a to b is clear when no step of the mover meets a wall or takes an axis back, lands on a slope that
// slides it, or steps on a DIE cell, and it arrives; the mover reports these itself and arrives once it has crossed
// the destination (MoverMove.cpp:360-389), so the only guard here is that every step goes further along the leg: a
// step's length is whatever float allows at that distance from the origin, so no step budget is assumed
static b32 clear_line(v3 a, v3 b) {
  FfMotion m = ff_motion_start(ground(a.x, a.z), 0);
  ff_motion_set_dest(&m, b);
  v3 leg = {b.x - a.x, 0, b.z - a.z};
  f32 along = 0;
  while (m.has_dest) {
    ff_motion_process(&m, SPEED, &ff_motion_world);
    if (m.died || m.blocked || m.ground == 2) return false;
    f32 now = (m.pos.x - a.x) * leg.x + (m.pos.z - a.z) * leg.z;
    if (m.has_dest && !(now > along)) return false;
    along = now;
  }
  return true;
}

// a leg is clear when the centre line and two lines clearance to either side all pass, so the route keeps off
// the walls the player would otherwise slide along at a crawl
static b32 clear(v3 a, v3 b) {
  if (!clear_line(a, b)) return false;
  v3 to = v3_sub(b, a);
  to.y = 0;
  f32 d = v3_length(to);
  if (clearance <= 0 || d < 1e-4f) return true;
  v3 side = {-to.z / d * clearance, 0, to.x / d * clearance};
  return clear_line(v3_add(a, side), v3_add(b, side)) && clear_line(v3_sub(a, side), v3_sub(b, side));
}

static v3 cell(int c) { return ground(x0 + (f32)(c % nx) * CELL, z0 + (f32)(c / nx) * CELL); }

int main(int argc, char **argv) {
  if (argc != 6) {
    fprintf(stderr, "usage: route sx sz gx gz reach\n");
    return 2;
  }
  ff_collision_init();
  clearance = getenv("ROUTE_CLEARANCE") ? (f32)atof(getenv("ROUTE_CLEARANCE")) : 0.6f;
  v3 start = ground((f32)atof(argv[1]), -(f32)atof(argv[2])), goal = ground((f32)atof(argv[3]), -(f32)atof(argv[4]));
  f32 reach = (f32)atof(argv[5]);
  x0 = m_minf(start.x, goal.x) - MARGIN, z0 = m_minf(start.z, goal.z) - MARGIN;
  nx = (int)((m_maxf(start.x, goal.x) + MARGIN - x0) / CELL) + 1;
  nz = (int)((m_maxf(start.z, goal.z) + MARGIN - z0) / CELL) + 1;
  int *prev = malloc(sizeof(int) * (size_t)(nx * nz)), *queue = malloc(sizeof(int) * (size_t)(nx * nz));
  for (int i = 0; i < nx * nz; ++i) prev[i] = -2;
  int first = (int)((start.z - z0) / CELL + .5f) * nx + (int)((start.x - x0) / CELL + .5f), head = 0, tail = 0, found = -1;
  queue[tail++] = first;
  prev[first] = -1;
  while (head < tail && found < 0) {
    int c = queue[head++];
    v3 p = cell(c);
    if (v3_length(v3_sub((v3){p.x, 0, p.z}, (v3){goal.x, 0, goal.z})) < reach) {
      found = c;
      break;
    }
    for (int dz = -1; dz <= 1; ++dz)
      for (int dx = -1; dx <= 1; ++dx) {
        int x = c % nx + dx, z = c / nx + dz, n = z * nx + x;
        if ((!dx && !dz) || x < 0 || z < 0 || x >= nx || z >= nz || prev[n] != -2 || !clear(p, cell(n))) continue;
        prev[n] = c;
        queue[tail++] = n;
      }
  }
  if (found < 0) {
    printf("no path\n");
    return 1;
  }
  int count = 0;
  for (int c = found; c >= 0; c = prev[c]) queue[count++] = c;
  // keep only the corners: from each point, jump to the furthest path cell in straight clear reach
  v3 at = start;
  for (int i = count - 1; i > 0;) {
    int best = i - 1;
    for (int j = 0; j < i; ++j)
      if (clear(at, cell(queue[j]))) {
        best = j;
        break;
      }
    at = cell(queue[best]);
    printf("%.1f %.1f\n", at.x, -at.z);
    i = best;
  }
  return 0;
}
