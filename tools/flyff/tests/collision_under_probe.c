#include "lib/hzmath.h"
#include <stdio.h>
#include <stdlib.h>
#include "collision.h"

// the support query from the point given as three arguments: hit and the support height
int main(int argc, char **argv) {
  if (argc < 4) return 2;
  f32 top = -65535.0f;
  v3 slide = {0};
  b32 hit = ff_collision_support((v3){strtof(argv[1], NULL), strtof(argv[2], NULL), strtof(argv[3], NULL)}, FF_COLL_CLIENT, &top, &slide);
  printf("%d %.6f\n", hit, hit ? top : -1);
  return 0;
}
