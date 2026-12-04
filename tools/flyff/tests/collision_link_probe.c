#include "lib/hzmath.h"
#include <stdio.h>
#include <stdlib.h>
#include "collision.h"

int main(int argc, char **argv) {
  if (argc != 3) return 2;
  f32 x = strtof(argv[1], NULL), z = -strtof(argv[2], NULL);
  for (i32 server = 0; server <= 1; ++server) {
    f32 height = 0, t = -1;
    v3 slide = {0};
    ff_collision_support((v3){x, 5, z}, server, &height, &slide);
    b32 roof = ff_collision_over((v3){x, 2.5f, z}, server, &t);
    printf("%.5f %d %.5f\n", height, slide.y != 0, roof ? t : -1);
  }
  return 0;
}
