#include "lib/hzmath.h"
#include <stdio.h>
#include <stdlib.h>
#include "collision.h"

// the first instance's model box against one engine-frame segment, as the client, the predictor and the server meet it
int main(int argc, char **argv) {
  if (argc != 7) return 2;
  v3 a = {strtof(argv[1], NULL), strtof(argv[2], NULL), strtof(argv[3], NULL)};
  v3 b = {strtof(argv[4], NULL), strtof(argv[5], NULL), strtof(argv[6], NULL)};
  printf("%d %d %d\n", ff_coll_box_meets(0, a, b, FF_COLL_CLIENT), ff_coll_box_meets(0, a, b, FF_COLL_PREDICT),
         ff_coll_box_meets(0, a, b, FF_COLL_SERVER));
  return 0;
}
