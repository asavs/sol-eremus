#include "lib/hzmath.h"
#include <stdio.h>
#include <stdlib.h>
#include "collision.h"

// per side, client, predictor, then server: GetUnderHeight's object half from 10 m and a line from 5 m to the ground
int main(int argc, char **argv) {
  if (argc != 3) return 2;
  f32 x = strtof(argv[1], NULL), z = -strtof(argv[2], NULL);
  u32 sides[] = {FF_COLL_CLIENT, FF_COLL_PREDICT, FF_COLL_SERVER};
  for (u32 k = 0; k < 3; ++k) {
    f32 y = -1, t = -1;
    b32 under = ff_collision_under((v3){x, 10, z}, sides[k], &y);
    b32 line = ff_collision_line((v3){x, 5, z}, (v3){x, 0, z}, sides[k], &t);
    printf("%d %.5f %d %.5f\n", under, under ? y : -1, line, line ? t : -1);
  }
  return 0;
}
