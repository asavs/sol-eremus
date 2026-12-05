#ifndef FLYFF_COLLISION_H
#define FLYFF_COLLISION_H

// Native static-object collision: CWorld::ProcessCollision (WorldIntersect.cpp) over
// CObject3D::SlideVectorXZ2 (Object3D.cpp) in its __VER >= 11 branch (L1747, marked __FIX_COLLISION in a comment),
// driven from CActionMover::ProcessCollisionGround (ActionMoverCollision.cpp).

// lo/hi bound the collision mesh and only cull; bound_lo/bound_hi are the model's own box, CModelObject's
// m_vMin/m_vMax from the o3d header's m_vBBMin/m_vBBMax (ModelObject.cpp:738-744), which every query tests before the
// mesh: support, walls, lines and the roof candidate (ModelObject.cpp:390-412; WorldIntersect.cpp:370-400, 559-569,
// 785-795, 859-865, 1282-1297)
typedef struct { u32 vert_first, vert_count, tri_first, tri_count; v3 lo, hi, bound_lo, bound_hi; } FfCollModel;
typedef struct { u32 model; Transform transform; } FfCollInstance;
// a query's side: the movement it replays (link nodes, __SLIDE_060502) and, apart, the model box test it runs. The
// predicting client replays WorldServer's movement through Neuz's box test
enum { FF_COLL_CLIENT = 0u, FF_COLL_SERVER_MOVES = 1u, FF_COLL_SERVER_BOX = 2u, FF_COLL_SERVER = 3u };
enum { FF_COLL_PREDICT = FF_COLL_SERVER_MOVES };
typedef struct { i32 level, z, x; u32 first, count; b32 client_has_head; } FfCollBucket;

#include "private/collision.inc"

static v3 ff_coll_box_lo[FF_COLL_INSTANCES ? FF_COLL_INSTANCES : 1], ff_coll_box_hi[FF_COLL_INSTANCES ? FF_COLL_INSTANCES : 1];
static b32 ff_coll_ready;

static v3 ff_coll_world(const Transform *t, v3 p) {
  return v3_add(t->position, quat_rotate(t->rotation, (v3){p.x*t->scale.x, p.y*t->scale.y, p.z*t->scale.z}));
}

static void ff_collision_init(void) {
  for (u32 i = 0; i < FF_COLL_INSTANCES; ++i) {
    const FfCollInstance *inst = ff_coll_instances + i;
    const FfCollModel *m = ff_coll_models + inst->model;
    v3 lo = {FLT_MAX, FLT_MAX, FLT_MAX}, hi = {-FLT_MAX, -FLT_MAX, -FLT_MAX};
    for (u32 c = 0; c < 8; ++c) {
      v3 w = ff_coll_world(&inst->transform, (v3){c & 1 ? m->hi.x : m->lo.x, c & 2 ? m->hi.y : m->lo.y,
                                                  c & 4 ? m->hi.z : m->lo.z});
      lo = (v3){m_minf(lo.x, w.x), m_minf(lo.y, w.y), m_minf(lo.z, w.z)};
      hi = (v3){m_maxf(hi.x, w.x), m_maxf(hi.y, w.y), m_maxf(hi.z, w.z)};
    }
    ff_coll_box_lo[i] = lo;
    ff_coll_box_hi[i] = hi;
  }
  ff_coll_ready = true;
}

// IsTouchRayTri (xUtil3D.cpp): front faces only, t in units of dir, no range clamp
static b32 ff_coll_ray_tri(v3 v0, v3 v1, v3 v2, v3 orig, v3 dir, f32 *t) {
  v3 e1 = v3_sub(v1, v0), e2 = v3_sub(v2, v0);
  v3 p = v3_cross(dir, e2);
  f32 det = v3_dot(e1, p);
  if (det < 0.0001f) return false;
  v3 tv = v3_sub(orig, v0);
  f32 u = v3_dot(tv, p);
  if (u < 0 || u > det) return false;
  v3 q = v3_cross(tv, e1);
  f32 v = v3_dot(dir, q);
  if (v < 0 || u + v > det) return false;
  *t = v3_dot(e2, q) / det;
  return true;
}

// CalcOutCode's Cohen-Sutherland bits (xUtil3D.cpp:80-115), two an axis, the low one past the maximum
static u32 ff_coll_outcode(v3 lo, v3 hi, v3 v) {
  u32 c = v.x > hi.x ? 1u : v.x < lo.x ? 2u : 0u;
  c |= v.y > hi.y ? 4u : v.y < lo.y ? 8u : 0u;
  return c | (v.z > hi.z ? 16u : v.z < lo.z ? 32u : 0u);
}

// IsTouchAABB_Line (xUtil3D.cpp:127-202) as written: an endpoint inside, else the first endpoint's clipped faces each
// tested for the crossing inside the other two axes. A box reversed on an axis holds no point on it
static b32 ff_coll_aabb_line(v3 lo, v3 hi, v3 a, v3 b, f32 *fraction) {
  u32 c1 = ff_coll_outcode(lo, hi, a);
  if (!c1) { if (fraction) *fraction = 0; return true; }
  u32 c2 = ff_coll_outcode(lo, hi, b);
  if (!c2) { if (fraction) *fraction = 1; return true; }
  if (c1 & c2) return false;
  for (u32 axis = 0; axis < 3; ++axis) {
    u32 bits = c1 >> (2 * axis) & 3u;
    if (!bits) continue;
    f32 span = V3_IDX(b, axis) - V3_IDX(a, axis);
    f32 run = (bits & 1u ? V3_IDX(hi, axis) : V3_IDX(lo, axis)) - V3_IDX(a, axis);
    b32 inside = true;
    for (u32 o = 0; o < 3; ++o) {
      if (o == axis) continue;
      f32 c = V3_IDX(a, o) + run * (V3_IDX(b, o) - V3_IDX(a, o)) / span;
      inside = inside && c <= V3_IDX(hi, o) && c >= V3_IDX(lo, o);
    }
    if (inside) { if (fraction) *fraction = run / span; return true; }
  }
  return false;
}

// CModelObject::TestIntersectionOBB_Line (ModelObject.cpp:390-412) against the model's m_vMin/m_vMax under the
// instance's world matrix, not the collision mesh's extent. WORLDSERVER builds __CPU_UTILDOWN_060502
// (WORLDSERVER/VersionCommon.h:22-26): IntrSegment3Box3_Test over half-extents it takes absolutely (Obj.cpp:152;
// xUtil3D.cpp:305-398), so a reversed box is its sorted one there; Neuz runs IsTouchOBB_Line, which no reversed box meets
// on more than its own faces. An ordered box gives both the same slab test
static b32 ff_coll_box_meets(u32 i, v3 from, v3 to, u32 side) {
  const Transform *tr = &ff_coll_instances[i].transform;
  const FfCollModel *m = ff_coll_models + ff_coll_instances[i].model;
  quat inv = quat_conjugate(tr->rotation);
  v3 lp = quat_rotate(inv, v3_sub(from, tr->position)), ld = quat_rotate(inv, v3_sub(to, from));
  b32 reversed = m->bound_lo.x > m->bound_hi.x || m->bound_lo.y > m->bound_hi.y || m->bound_lo.z > m->bound_hi.z;
  if (reversed && !(side & FF_COLL_SERVER_BOX)) {
    // CalcOutCode tests > max before < min, which a reversed interval does not mirror: run it in the native frame,
    // where Z is negated and the header's Z min and max are the port's negated max and min (whole_models.py)
    v3 lo = {m->bound_lo.x, m->bound_lo.y, -m->bound_hi.z}, hi = {m->bound_hi.x, m->bound_hi.y, -m->bound_lo.z};
    v3 a = {lp.x / tr->scale.x, lp.y / tr->scale.y, -lp.z / tr->scale.z};
    v3 d = {ld.x / tr->scale.x, ld.y / tr->scale.y, -ld.z / tr->scale.z};
    return ff_coll_aabb_line(lo, hi, a, v3_add(a, d), NULL);
  }
  f32 enter = 0, leave = 1;
  for (u32 axis = 0; axis < 3; ++axis) {
    f32 s = V3_IDX(tr->scale, axis), p = V3_IDX(lp, axis) / s, d = V3_IDX(ld, axis) / s;
    f32 lo = m_minf(V3_IDX(m->bound_lo, axis), V3_IDX(m->bound_hi, axis));
    f32 hi = m_maxf(V3_IDX(m->bound_lo, axis), V3_IDX(m->bound_hi, axis));
    if (d == 0) {
      if (p < lo || p > hi) return false;
      continue;
    }
    f32 a = (lo - p) / d, b = (hi - p) / d;
    enter = m_maxf(enter, m_minf(a, b));
    leave = m_minf(leave, m_maxf(a, b));
    if (enter > leave) return false;
  }
  return true;
}

static b32 ff_coll_slide_object(const FfCollInstance *inst, v3 pos, v3 end, v3 *out) {
  const Transform *tr = &inst->transform;
  const FfCollModel *m = ff_coll_models + inst->model;
  quat inv = quat_conjugate(tr->rotation);
  v3 lp = quat_rotate(inv, v3_sub(pos, tr->position)), dir = v3_sub(end, pos);
  v3 ld = quat_rotate(inv, dir);
  lp = (v3){lp.x / tr->scale.x, lp.y / tr->scale.y, lp.z / tr->scale.z};
  ld = (v3){ld.x / tr->scale.x, ld.y / tr->scale.y, ld.z / tr->scale.z};
  f32 length = v3_length(dir);
  const f32 *vb = ff_coll_verts + 3 * m->vert_first;
  const u16 *ib = ff_coll_tris + 3 * m->tri_first;
  for (u32 j = 0; j < m->tri_count; ++j, ib += 3) {
    v3 a = {vb[3*ib[0]], vb[3*ib[0]+1], vb[3*ib[0]+2]};
    v3 b = {vb[3*ib[1]], vb[3*ib[1]+1], vb[3*ib[1]+2]};
    v3 c = {vb[3*ib[2]], vb[3*ib[2]+1], vb[3*ib[2]+2]};
    f32 t;
    if (!ff_coll_ray_tri(a, b, c, lp, ld, &t)) continue;
    if (length > 3.0f ? m_absf(t) >= length : (t < 0 || t >= 1)) continue;
    v3 n = v3_cross(v3_sub(b, a), v3_sub(c, a));
    n = quat_rotate(tr->rotation, (v3){n.x*tr->scale.x, n.y*tr->scale.y, n.z*tr->scale.z});
    n.y = 0;
    if (n.x == 0 && n.z == 0) continue;
    n = v3_normalize(n);
    if (length > 3.0f) {
      // long rays reflect off the face and keep a fifth of the reflection
      *out = v3_scale(v3_add(dir, v3_scale(n, 2 * v3_dot(v3_scale(dir, -1), n))), 0.2f);
      return true;
    }
    v3 rest = v3_sub(end, v3_add(pos, v3_scale(dir, t)));
    *out = v3_sub(rest, v3_scale(n, v3_dot(rest, n)));
    return true;
  }
  return false;
}

static i32 ff_collision_process(v3 *out, v3 pos, v3 dir, i32 count, u32 side) {
  *out = dir;
  v3 end = v3_add(pos, dir);
  v3 lo = {m_minf(pos.x, end.x), m_minf(pos.y, end.y), m_minf(pos.z, end.z)};
  v3 hi = {m_maxf(pos.x, end.x), m_maxf(pos.y, end.y), m_maxf(pos.z, end.z)};
  for (u32 i = 0; i < FF_COLL_INSTANCES; ++i) {
    v3 bl = ff_coll_box_lo[i], bh = ff_coll_box_hi[i];
    if (hi.x < bl.x || lo.x > bh.x || hi.y < bl.y || lo.y > bh.y || hi.z < bl.z || lo.z > bh.z) continue;
    if (!ff_coll_box_meets(i, pos, end, side)) continue;
    v3 slide;
    if (!ff_coll_slide_object(ff_coll_instances + i, pos, end, &slide)) continue;
    *out = slide;
    // a slide that hits again stops the actor (two hits: no forward motion)
    if (++count <= 1 && ff_collision_process(out, pos, slide, count, side)) *out = (v3){0};
    return 2;
  }
  return 0;
}

// FindTouchTriLine on one instance's collision mesh, which is the mesh the omitted argument selects
// (WorldIntersect.cpp:851-864, Object3D.h:360, Object3D.cpp:2042-2054): the first front face met with 0 <= t < 1
static b32 ff_coll_mesh_line(u32 i, v3 from, v3 to, f32 *t, v3 *local_normal) {
  const FfCollInstance *inst = ff_coll_instances + i;
  const Transform *tr = &inst->transform;
  const FfCollModel *m = ff_coll_models + inst->model;
  quat inv = quat_conjugate(tr->rotation);
  v3 lp = quat_rotate(inv, v3_sub(from, tr->position)), ld = quat_rotate(inv, v3_sub(to, from));
  lp = (v3){lp.x / tr->scale.x, lp.y / tr->scale.y, lp.z / tr->scale.z};
  ld = (v3){ld.x / tr->scale.x, ld.y / tr->scale.y, ld.z / tr->scale.z};
  const f32 *vb = ff_coll_verts + 3 * m->vert_first;
  const u16 *ib = ff_coll_tris + 3 * m->tri_first;
  for (u32 j = 0; j < m->tri_count; ++j, ib += 3) {
    v3 a = {vb[3*ib[0]], vb[3*ib[0]+1], vb[3*ib[0]+2]};
    v3 b = {vb[3*ib[1]], vb[3*ib[1]+1], vb[3*ib[1]+2]};
    v3 c = {vb[3*ib[2]], vb[3*ib[2]+1], vb[3*ib[2]+2]};
    f32 u;
    if (!ff_coll_ray_tri(a, b, c, lp, ld, &u) || u < 0 || u >= 1) continue;
    *t = u;
    if (local_normal) *local_normal = v3_normalize(v3_cross(v3_sub(b, a), v3_sub(c, a)));
    return true;
  }
  return false;
}

// CWorld::IntersectObjLine2's __CAM_FAST_RECOVER branch: per object the first front face FindTouchTriLine meets
// with 0 <= t < 1 (WorldIntersect.cpp:832-885). Where parity stops: the broad-phase segment is built with a normalized
// direction (xUtil3D.cpp:296-302), and after a hit retail writes the original absolute ray end into that direction while
// the mesh tests keep the original endpoints (l.842-847, 864, 869-882), so an object met later can fail the box test
// and a nearer hit be missed: two narrow objects at t .8 and .1, the far one listed first, give retail .8. This keeps
// the nearest hit on the original segment over every object instead, .1 there. Retail also skips translucent models;
// the prepared data carries no translucency flag.
static b32 ff_collision_line(v3 from, v3 to, u32 side, f32 *t) {
  if (!ff_coll_ready) ff_collision_init();
  v3 lo = {m_minf(from.x, to.x), m_minf(from.y, to.y), m_minf(from.z, to.z)};
  v3 hi = {m_maxf(from.x, to.x), m_maxf(from.y, to.y), m_maxf(from.z, to.z)};
  b32 hit = false;
  for (u32 i = 0; i < FF_COLL_INSTANCES; ++i) {
    v3 bl = ff_coll_box_lo[i], bh = ff_coll_box_hi[i];
    if (hi.x < bl.x || lo.x > bh.x || hi.y < bl.y || lo.y > bh.y || hi.z < bl.z || lo.z > bh.z) continue;
    f32 u;
    if (!ff_coll_box_meets(i, from, to, side) || !ff_coll_mesh_line(i, from, to, &u, NULL)) continue;
    if (!hit || u < *t) *t = u;
    hit = true;
  }
  return hit;
}

typedef struct { v3 at; b32 server; u32 cell, member; const FfCollBucket *bucket; } FfCollLinks;

static const FfCollBucket *ff_coll_bucket(i32 level, i32 z, i32 x) {
  i32 lo = 0, hi = FF_COLL_BUCKETS;
  while (lo < hi) {
    i32 mid = lo + (hi-lo)/2;
    const FfCollBucket *b = ff_coll_buckets + mid;
    if (b->level == level && b->z == z && b->x == x) return b;
    if (b->level < level || (b->level == level && (b->z < z || (b->z == z && b->x < x)))) lo = mid + 1;
    else hi = mid;
  }
  return NULL;
}

// FOR_LINKMAP range zero (World.h:802–825,875–902): ascending level, native Z, X. Test the integer half-cell strictly.
static b32 ff_coll_next(FfCollLinks *it, u32 *instance) {
  for (;;) {
    const FfCollBucket *b = it->bucket;
    if (b && it->member < b->count && (!it->server || it->member < 1000)) {
      u32 n = it->member++;
      // InsNextNode leaves the first node alone and pushes the rest behind it (Obj.cpp:199–205).
      b32 head = it->server || b->client_has_head;
      u32 slot = head ? (n == 0 ? 0 : b->count - n) : b->count - 1 - n;
      *instance = ff_coll_members[b->first + slot];
      return true;
    }
    if (it->cell >= 7*4) return false;
    u32 cell = it->cell++;
    i32 level = (i32)(cell/4), span = FF_COLL_LINK_MPU << level;
    i32 x = (i32)it->at.x, z = (i32)-it->at.z;
    i32 bx = x/span - (x % span <= span/2) + (i32)(cell & 1);
    i32 bz = z/span - (z % span <= span/2) + (i32)((cell >> 1) & 1);
    it->bucket = bx < 0 || bz < 0 ? NULL : ff_coll_bucket(level, bz, bx);
    it->member = 0;
  }
}

// GetOverHeightForPlayer under __BOUND_BOX_COLLISION (WorldIntersect.cpp:356-400): the candidate is the first static
// object whose box the 1 m segment meets without holding its start, else the last whose box holds it; only that
// object's mesh is tested, so a miss there means no ceiling even when another object's mesh is crossed. The
// prepared link buckets preserve the native candidate order.
static b32 ff_collision_over(v3 from, u32 side, f32 *t) {
  if (!ff_coll_ready) ff_collision_init();
  *t = 0;
  v3 to = {from.x, from.y + 1, from.z};
  i32 pick = -1;
  FfCollLinks links = {.at = from, .server = (side & FF_COLL_SERVER_MOVES) != 0};
  u32 i;
  while (ff_coll_next(&links, &i)) {
    if (!ff_coll_box_meets(i, from, to, side)) continue;
    pick = (i32)i;
    if (!ff_coll_box_meets(i, from, from, side)) break;
  }
  return pick >= 0 && ff_coll_mesh_line((u32)pick, from, to, t, NULL);
}

// CWorld::GetUnderHeight's object half (WorldIntersect.cpp:283-320): the first static object in link order whose box
// the 1000 m drop meets is the only one whose mesh is tested; false when it has no face there or none is met, which
// leaves the land height to the caller
static b32 ff_collision_under(v3 from, u32 side, f32 *y) {
  if (!ff_coll_ready) ff_collision_init();
  v3 to = {from.x, from.y - 1000.0f, from.z};
  FfCollLinks links = {.at = from, .server = (side & FF_COLL_SERVER_MOVES) != 0};
  u32 i;
  while (ff_coll_next(&links, &i)) {
    if (!ff_coll_box_meets(i, from, to, side)) continue;
    f32 t;
    if (!ff_coll_mesh_line(i, from, to, &t, NULL)) return false;
    *y = from.y - 1000.0f * t;
    return true;
  }
  return false;
}

// 937ca24: WORLDSERVER/VersionCommon.h:26 enables __SLIDE_060502; Neuz/VersionCommon.h:255-262,400-405,465 does not on main.
static b32 ff_collision_support(v3 from, u32 side, f32 *top, v3 *slide) {
  if (!ff_coll_ready) ff_collision_init();
  b32 server = (side & FF_COLL_SERVER_MOVES) != 0;
  v3 to = {from.x, from.y - 1.5f, from.z}, last = {0}, winner = {0};
  f32 highest = -65535.0f;
  FfCollLinks links = {.at = from, .server = (side & FF_COLL_SERVER_MOVES) != 0};
  u32 i;
  while (ff_coll_next(&links, &i)) {
    v3 bl = ff_coll_box_lo[i], bh = ff_coll_box_hi[i];
    if (from.x < bl.x || from.x > bh.x || from.z < bl.z || from.z > bh.z || from.y < bl.y || to.y > bh.y) continue;
    f32 t;
    v3 n;
    if (!ff_coll_box_meets(i, from, to, side) || !ff_coll_mesh_line(i, from, to, &t, &n)) continue;
    const Transform *tr = &ff_coll_instances[i].transform;
    f32 y = from.y - 1.5f * t;
    // Object3D.cpp:1926-1939 vs 2001-2021: server projects locally then transforms; client transforms the normal first.
    if (server) last = (v3){0};
    else n = quat_rotate(tr->rotation, (v3){n.x*tr->scale.x, n.y*tr->scale.y, n.z*tr->scale.z});
    if (server ? n.y < 0.19080f : n.y <= 0.19080f) {
      v3 down = {0, server ? -0.2f : -0.01f, 0};
      v3 v = v3_sub(down, v3_scale(n, v3_dot(down, n)));
      if (server) v = quat_rotate(tr->rotation, (v3){v.x*tr->scale.x, v.y*tr->scale.y, v.z*tr->scale.z});
      last = v3_add((v3){from.x, y, from.z}, v);
    }
    if (y > highest) {
      highest = y;
      winner = last;
    }
  }
  if (highest == -65535.0f) return false;
  // WorldIntersect.cpp:1197-1211 vs 1356-1379: only the server clamps an object's slide and gives a tie to terrain.
  if (highest > *top || (!server && highest == *top)) {
    if (server && winner.y != 0) winner.y = m_maxf(winner.y, *top);
    *top = highest;
    *slide = winner;
    return true;
  }
  if (!server) *slide = last;
  return false;
}

// the horizontal probe from knee height after colliding with static objects; the caller stretches the
// frame's step by the retail COLL_TEST_DIR 6.5 and divides it back (ActionMoverCollision.cpp:146, 165, 218)
static v3 ff_collision_slide(v3 knee, v3 probe, u32 side) {
  if (!ff_coll_ready) ff_collision_init();
  v3 out;
  probe.y = 0;
  if (probe.x == 0 && probe.z == 0) return probe;
  if (!ff_collision_process(&out, knee, probe, 0, side)) return probe;
  return (v3){out.x, 0, out.z};
}

#endif
