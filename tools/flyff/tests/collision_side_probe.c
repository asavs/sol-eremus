#include "lib/hzmath.h"
#include <stdio.h>
#include <stdlib.h>
#include "collision.h"

// per side, client then server: GetUnderHeight's object half from 10 m and a line from 5 m to the ground
int main(int argc, char **argv) {
  if (argc != 3) return 2;
  f32 x = strtof(argv[1], NULL), z = -strtof(argv[2], NULL);
  for (i32 server = 0; server <= 1; ++server) {
    f32 y = -1, t = -1;
    b32 under = ff_collision_under((v3){x, 10, z}, server, &y);
    b32 line = ff_collision_line((v3){x, 5, z}, (v3){x, 0, z}, server, &t);
    printf("%d %.5f %d %.5f\n", under, under ? y : -1, line, line ? t : -1);
  }
  return 0;
}
