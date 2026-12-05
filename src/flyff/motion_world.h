#ifndef FLYFF_MOTION_WORLD_H
#define FLYFF_MOTION_WORLD_H

// The mover's world queries over the prepared terrain (world.h) and static objects (collision.h), shared by the
// client and the parity router so both walk the same collision
#include "player_motion.h"

static v3 ff_motion_slide(void *context, v3 knee, v3 probe) {
  UNUSED(context);
  return ff_collision_slide(knee, probe, FF_COLL_CLIENT);
}

static v3 ff_motion_server_slide(void *context, v3 knee, v3 probe) {
  UNUSED(context);
  return ff_collision_slide(knee, probe, FF_COLL_SERVER);
}

static b32 ff_motion_height(void *context, f32 x, f32 z, f32 *y) {
  UNUSED(context);
  return flyff_world_height(x, z, y);
}

static b32 ff_motion_land(void *context, f32 x, f32 z, f32 *y) {
  UNUSED(context);
  return flyff_world_land_height(x, z, y);
}

static u32 ff_motion_attribute(void *context, f32 x, f32 z) {
  UNUSED(context);
  return flyff_world_attribute(x, z);
}

static b32 ff_motion_land_slide(void *context, f32 x, f32 z, v3 *out) {
  UNUSED(context);
  return flyff_world_land_slide(x, z, out);
}

static b32 ff_motion_line(void *context, v3 from, v3 to, f32 *t) {
  UNUSED(context);
  return ff_collision_line(from, to, FF_COLL_CLIENT, t);
}

static b32 ff_motion_server_line(void *context, v3 from, v3 to, f32 *t) {
  UNUSED(context);
  return ff_collision_line(from, to, FF_COLL_SERVER, t);
}

static b32 ff_motion_support(void *context, v3 from, f32 *top, v3 *slide) {
  UNUSED(context);
  return ff_collision_support(from, FF_COLL_CLIENT, top, slide);
}

static b32 ff_motion_server_support(void *context, v3 from, f32 *top, v3 *slide) {
  UNUSED(context);
  return ff_collision_support(from, FF_COLL_SERVER, top, slide);
}

static b32 ff_motion_over(void *context, v3 from, f32 *t) {
  UNUSED(context);
  return ff_collision_over(from, FF_COLL_CLIENT, t);
}

static b32 ff_motion_server_over(void *context, v3 from, f32 *t) {
  UNUSED(context);
  return ff_collision_over(from, FF_COLL_SERVER, t);
}

static v3 ff_motion_predict_slide(void *context, v3 knee, v3 probe) {
  UNUSED(context);
  return ff_collision_slide(knee, probe, FF_COLL_PREDICT);
}

static b32 ff_motion_predict_line(void *context, v3 from, v3 to, f32 *t) {
  UNUSED(context);
  return ff_collision_line(from, to, FF_COLL_PREDICT, t);
}

static b32 ff_motion_predict_support(void *context, v3 from, f32 *top, v3 *slide) {
  UNUSED(context);
  return ff_collision_support(from, FF_COLL_PREDICT, top, slide);
}

static b32 ff_motion_predict_over(void *context, v3 from, f32 *t) {
  UNUSED(context);
  return ff_collision_over(from, FF_COLL_PREDICT, t);
}

static f32 ff_motion_bound(void *context, u32 axis, f32 value) {
  UNUSED(context);
  return flyff_world_clip(axis, value);
}

static const FfMotionWorld ff_motion_world = {.slide = ff_motion_slide, .height = ff_motion_height,
                                              .land = ff_motion_land, .attribute = ff_motion_attribute, .land_slide = ff_motion_land_slide,
                                              .line = ff_motion_line, .support = ff_motion_support,
                                              .over = ff_motion_over, .clip = ff_motion_bound};

// The authority replays WORLDSERVER movement, including __SLIDE_060502, through its own box test.
static FfMotionWorld ff_motion_server_world(void) {
  FfMotionWorld w = ff_motion_world;
  w.slide = ff_motion_server_slide;
  w.line = ff_motion_server_line;
  w.support = ff_motion_server_support;
  w.over = ff_motion_server_over;
  return w;
}

// The predicting client replays the same movement, but a model box is met as Neuz meets it (IsTouchOBB_Line).
static FfMotionWorld ff_motion_predict_world(void) {
  FfMotionWorld w = ff_motion_world;
  w.slide = ff_motion_predict_slide;
  w.line = ff_motion_predict_line;
  w.support = ff_motion_predict_support;
  w.over = ff_motion_predict_over;
  return w;
}

#endif
