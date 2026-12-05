#include "lib/hzmath.h"
#include <stdio.h>
#include "collision.h"

// prints the ceiling query from (0.5, 0, -0.5) for the authored objects: hit and distance
int main(void) {
  f32 t = -1;
  b32 hit = ff_collision_over((v3){0.5f, 0, -0.5f}, FF_COLL_CLIENT, &t);
  printf("%d %.6f\n", hit, hit ? t : -1);
  return 0;
}
