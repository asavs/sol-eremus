#include "lib/hzmath.h"
#include <stdio.h>
#include <stdlib.h>
#include "collision.h"

// the line query between two points given as six arguments: hit and t along the segment
int main(int argc, char **argv) {
  if (argc < 7) return 2;
  v3 from = {strtof(argv[1], NULL), strtof(argv[2], NULL), strtof(argv[3], NULL)};
  v3 to = {strtof(argv[4], NULL), strtof(argv[5], NULL), strtof(argv[6], NULL)};
  f32 t = -1;
  b32 hit = ff_collision_line(from, to, FF_COLL_CLIENT, &t);
  printf("%d %.6f\n", hit, hit ? t : -1);
  return 0;
}
