#include "lib/hzmath.h"
#include <stdio.h>
#include "collision.h"

// for each x, the support, the line and the wall queries across the authored object: whether each met it
int main(void) {
  const f32 xs[2] = {0.5f, 1.5f};
  for (u32 i = 0; i < 2; ++i) {
    f32 x = xs[i], top = 0, t = 0;
    v3 slide;
    b32 under = ff_collision_under((v3){x, 1, -0.5f}, &top, &slide);
    b32 line = ff_collision_line((v3){x, 0.2f, 1}, (v3){x, 0.2f, -2}, &t);
    v3 probe = {0, 0, -2}, out = ff_collision_slide((v3){x, 0.2f, 1}, probe);
    printf("%d %d %d ", under, line, out.x != probe.x || out.z != probe.z);
  }
  printf("\n");
  return 0;
}
