#include "lib/hzmath.h"
#include <stdio.h>
#include <stdlib.h>
#include "collision.h"

int main(int argc, char **argv) {
  if (argc != 3) return 2;
  f32 x = strtof(argv[1], NULL), z = -strtof(argv[2], NULL);
  u32 sides[] = {FF_COLL_CLIENT, FF_COLL_PREDICT, FF_COLL_SERVER};
  for (u32 k = 0; k < 3; ++k) {
    f32 height = 0, t = -1;
    v3 slide = {0};
    ff_collision_support((v3){x, 5, z}, sides[k], &height, &slide);
    b32 roof = ff_collision_over((v3){x, 2.5f, z}, sides[k], &t);
    printf("%.5f %d %.5f\n", height, slide.y != 0, roof ? t : -1);
  }
  return 0;
}
