// The crowd by tier on the client: near ghosts are skinned bodies; mid, far and every body not yet resident are the static level-of-detail mesh baked from that body, instanced by cloth colour

#include "mv_sound_events.h"
#include "ff_visual.c"

// batch kinds: a human body slot by vest colour, then a creature coat (a family's tint, then the stable's two horse coats)
enum { MC_HUMAN = 0, MC_MOB = MV_BODY_SLOTS * CL_COUNT, MC_KINDS = MC_MOB + MV_TINTS };
#define MV_CROWD_CAP 2048u // instances a kind holds: the village's 12,000 walkers spread over 56 human kinds
#define MV_NEAR_MAX (MV_NEAR_SET + MV_NEAR_SET / 8u) // near ghosts a frame: the near set and the eighth more a view holds past it

// one near ghost for the main lane: everything the procedural figure or a name plate needs, copied by the system that tracked it
typedef struct MvNearEntry {
  v3 feet, pos;
  f32 yaw, phase;
  u32 look, owner, class_id, emote, moving, skinned;
  u32 slot;         // the body slot it wears: its skeleton's joints hold the weapon and the shield
  EcsEntity entity; // its ghost
  EcsEntity body;   // its pooled skinned body, for the weapon in its hand; 0 without one
} MvNearEntry;

// a wolf or an NPC for the main lane's figure builder: where it stands at the interpolation tick
typedef struct MvMobEntry {
  v3 pos;
  f32 yaw, phase;
  u32 kind, look, id, moving, dead, skinned;
  u32 slot; // the body slot it wears
  EcsEntity entity;
  EcsEntity body; // its pooled skinned body; 0 without one
} MvMobEntry;

// a skinned body that has just been given to a ghost and still needs its colours: the ghost wearing it, the body slot and the packed vest, trousers and skin
typedef struct MvDressReq {
  EcsEntity entity;
  u32 slot, key;
} MvDressReq;

// a ghost that found its slot's parked bodies all taken: the main lane makes it one after the flush
typedef struct MvBodyWant {
  EcsEntity owner;
  u32 slot;
} MvBodyWant;

// the skinned bodies, each an entity of its own that keeps its model instance, bones and animation layer for the session: a ghost borrows one and gives it back, so crossing the body radius builds nothing
typedef struct MvBodyPool {
  EcsEntity *ent;           // [MV_BODY_MAX] every body made
  u32 *slot;                // [MV_BODY_MAX] the body slot it is a model of
  EcsEntity *owner;         // [MV_BODY_MAX] the ghost wearing it, 0 parked; written by the one lane that took it
  u32 *lend;                // [MV_BODY_MAX] bumped at each lending: the body restarts its clip for its new ghost
  u32 n;                    // bodies made
  u32 *free[MV_BODY_ALL];   // [MV_BODY_MAX] each slot's parked bodies, a stack
  u32 free_n[MV_BODY_ALL];  // parked at the start of the frame
  u32 taken[MV_BODY_ALL];   // popped from the top this frame, an atomic add per lending
  u32 *back;                // [MV_BODY_MAX] parked this frame by the body system, an atomic add each; stacked after the flush
  u32 back_n;
  MvBodyWant *want;         // [MV_BODY_MAX] an atomic add each
  u32 want_n;
} MvBodyPool;

// a pooled body: its index in the pool, the lending it drives and the clip it plays for that ghost
typedef struct MvBodyOf {
  u32 index;
  u32 lend;     // the pool's lend count it last drove; 0 parked
  u32 playing;  // the clip its layer plays, 0xff none
  u32 shot_done;
  u32 step_clip; // the clip its heel-strike phase is of
  f32 step_ph;
} MvBodyOf;
ECS_COMPONENT_TYPEDEF(MvBodyOf);

enum { MVW_SWORD, MVW_SHIELD, MVW_STAFF, MVW_COUNT };
#define MV_WEAPON_CAP 640u // a prop's instances a frame: every near ghost and NPC

struct MvCrowdDraw {
  FfFigureBatches figures;
  HzHandleT(ModelBlobAsset) wp_model[MVW_COUNT]; // the weapon props, one batch each, written on the main lane from the hands' poses
  HzHandleT(MaterialBlobAsset) wp_mat[MVW_COUNT];
  HzHandleT(RendererInstanceBatch) wp_batch[MVW_COUNT];
  Transform *wp_buf[MVW_COUNT];
  u32 wp_count[MVW_COUNT];
  b32 wp_loaded, wp_ready;
  HzHandleT(RendererInstanceBatch) batch[MC_KINDS];
  Transform *buf[MC_KINDS];
  u32 count[MC_KINDS]; // reserved with an atomic add by the tracking system's lanes
  HzHandleT(ModelBlobAsset) lod_model[MV_BODY_TOTAL]; // the level-of-detail meshes and the materials they draw with
  HzHandleT(MaterialBlobAsset) lod_mat[MV_BODY_TOTAL];
  b32 lod_loaded, lod_ready;
  MvNearEntry *listed;
  u32 near_n;
  MvMobEntry *wolves, *npcs;
  u32 wolf_n, npc_n;
  MvDressReq *dress; // bodies given this frame, for the main lane
  u32 dress_n;
};

// the crowd draw's input and counters for the frame: set on the main lane before the systems, the counters bumped atomically by them
typedef struct MvCrowdView {
  MvCrowdDraw *draw;
  MvBodies *bodies;
  const NetcodeClient *nc;
  v4 planes[6];
  v3 eye;
  f32 now, dt, draw_frac;
  u32 frame, draw_tick;
  const MvTerrain *terrain;
  b32 hide_own;
  u32 drawn[4]; // figures by NetcodeGhostTier
  MvBodyPool *pool; // the pooled skinned bodies; NULL without bodies
  v3 hero;      // the own avatar's feet, or the camera without one: the humanoids' body radius is measured from here
  MvSoundEvents *sev; // the steps, swings, casts and calls heard this frame; NULL: none collected
} MvCrowdView;
ECS_COMPONENT_TYPEDEF(MvCrowdView);

enum { MV_TRK_SHOWN = 1u, MV_TRK_DEAD = 2u, MV_TRK_ACTS = 4u };

// what the client keeps of one ghost between frames: tracking for the cheap tiers, the emote it last played, and its skinned body
typedef struct MvTrack {
  v3 last;
  f32 yaw, speed, emote_start, phase, rate;
  v4 trig; // sin and cos of the yaw, then of half the yaw
  u32 stamp, emote_seq;
  f32 height; // the seeded height its skinned body stands at
  u32 body;   // 1 + the body slot while the ghost wears a skinned body, else 0
  u32 body_i; // 1 + its pooled body's index, 0 while the main lane makes it one
  u32 clip, flags;
  f32 atk_t0, hit_t0, die_t0, start, shot_key; // a mob's action clips: the time each began (contact lands on its feed tick), the offset the next one-shot starts at, which one is playing
  u32 shot, once, strike_key, seen_dead;
  u32 gesture;   // 1 + the one-shot emote its body plays this frame (mv_gesture.c), 0 none
  f32 gesture_t; // seconds into it
  v3 vel_at;     // the feet last frame, and the planar velocity smoothed from them: the way a body travels against its facing picks its strafe
  v2 vel;
  f32 air_t0, land_t0, swing_t0, cast_t0; // when it left the ground, landed, began its last swing, began its cast
  u32 aloft, swing_seen, swing_k, casting, act; // act: the one-shot that holds the body (an MvClipId), 0 none
  f32 act_t0;                                 // when that one-shot began: a new start replays it
  u32 cast_ab, alive_seen;                    // the spell being cast; a mob seen alive (its death is heard)
  u32 dressed;                                // its skinned body wears its look's material (a tier body is painted as it is)
  u32 shadow;                                 // its skinned body casts a shadow: players, NPCs and mobs always, walkers near the hero
} MvTrack;
ECS_COMPONENT_TYPEDEF(MvTrack);

// the figure parts of one ghost: where they go and whether it is a far one
typedef struct MvPut {
  MvCrowdDraw *d;
} MvPut;

// any lane: a slot in the kind's buffer is reserved with an atomic add
hz_internal void mv_crowd_put(const MvPut *c, u32 kind, v3 pos, quat rot, v3 size) {
  u32 slot = atomic_u32_add_eval(&c->d->count[kind], 1u) - 1u;
  if (slot < MV_CROWD_CAP)
    c->d->buf[kind][slot] = (Transform){.position = pos, .rotation = rot, .scale = size};
}

// a walker of the village at its tier: the body's level-of-detail mesh in its vest colour, bobbing when it walks and lowered when it sits
hz_internal void mv_crowd_lod(const MvPut *c, v3 p, v4 trig, const MvAppearance *ap, u32 class_id, u32 st, f32 speed, f32 phase, f32 grow) {
  quat q = {0.0f, trig.z, 0.0f, trig.w};
  f32 g = grow * ap->height / (ap->female ? 0.94f : 1.0f);
  b32 moving = speed >= 0.4f, sitting = !moving && (st == MV_STATE_SIT || st == MV_STATE_KNEEL);
  f32 y = p.y - (sitting ? 0.4f * g : 0.0f) + (moving ? 0.04f * g * m_absf(m_sinf(phase * 0.78f)) : 0.0f);
  mv_crowd_put(c, MC_HUMAN + mv_body_slot(class_id, ap->female) * CL_COUNT + ap->vest, (v3){p.x, y, p.z}, q, (v3){g, g, g});
}

// a mob or horse of the village: its coat's level-of-detail mesh at the body's size, on its side when dead
hz_internal void mv_crowd_lod_mob(const MvPut *c, u32 key, v3 p, f32 yaw, f32 size, b32 dead, b32 moving, f32 phase) {
  quat q = quat_axis_angle(V3_UP, yaw);
  f32 y = p.y + (moving && !dead ? 0.03f * size * m_absf(m_sinf(phase * 0.78f)) : 0.0f);
  if (dead) {
    q = quat_mul(q, quat_axis_angle((v3){0.0f, 0.0f, 1.0f}, 1.4f));
    y += 0.2f * size;
  }
  mv_crowd_put(c, MC_MOB + key, (v3){p.x, y, p.z}, q, (v3){size, size, size});
}

// a sphere in the camera's frustum
hz_internal b32 mv_crowd_seen(const v4 *planes, v3 p, f32 r) {
  for (u32 k = 0; k < 6u; k++)
    if (planes[k].x * p.x + planes[k].y * p.y + planes[k].z * p.z + planes[k].w < -r)
      return false;
  return true;
}
