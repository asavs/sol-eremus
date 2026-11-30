// The model slots and the skinned near-tier bodies: a slot with a cooked asset replaces its procedural builder, so no gameplay or netcode changes

typedef enum MvClipId {
  MVC_IDLE, MVC_TALK, MVC_WALK, MVC_JOG, MVC_SPRINT, MVC_CROUCH, MVC_JUMP_START, MVC_JUMP_LOOP, MVC_JUMP_LAND, MVC_DEATH, MVC_HIT, MVC_INTERACT, MVC_PICKUP,
  MVC_SWORD_ATTACK, MVC_SWORD_IDLE, MVC_SPELL_ENTER, MVC_SPELL_IDLE, MVC_SPELL_SHOOT, MVC_SWIM, MVC_SWIM_IDLE, MVC_DANCE, MVC_SIT_ENTER, MVC_SIT_IDLE, MVC_SIT_EXIT,
  MVC_JOG_B, MVC_JOG_L, MVC_JOG_R, MVC_JOG_FL, MVC_JOG_FR, MVC_JOG_BL, MVC_JOG_BR, // UAL1's eight-way jog: forward is MVC_JOG
  MVC_WALK_F, MVC_WALK_B, MVC_WALK_L, MVC_WALK_R, MVC_WALK_FL, MVC_WALK_FR, MVC_WALK_BL, MVC_WALK_BR, // UAL2's walk set
  MVC_SWORD_A, MVC_SWORD_B, MVC_SWORD_C, MVC_SHIELD_IDLE, MVC_SHIELD_SPRINT,
  MVC_COUNT
} MvClipId;

hz_global const char *const mv_clip_files[MVC_COUNT] = {"Idle_Loop", "Idle_Talking_Loop", "Walk_Loop", "Jog_Fwd_Loop", "Sprint_Loop", "Crouch_Idle_Loop", "Jump_Start", "Jump_Loop", "Jump_Land",
                                                         "Death01", "Hit_Chest", "Interact", "PickUp_Table", "Sword_Attack", "Sword_Idle", "Spell_Simple_Enter", "Spell_Simple_Idle_Loop",
                                                         "Spell_Simple_Shoot", "Swim_Fwd_Loop", "Swim_Idle_Loop", "Dance_Party", "Sitting_Enter", "Sitting_Idle_Loop", "Sitting_Exit",
                                                         "Jog_Bwd_Loop", "Jog_Left_Loop", "Jog_Right_Loop", "Jog_Fwd_L_Loop", "Jog_Fwd_R_Loop", "Jog_Bwd_L_Loop", "Jog_Bwd_R_Loop",
                                                         "Walk_Fwd_Loop", "Walk_Bwd_Loop", "Walk_L_Loop", "Walk_R_Loop", "Walk_Fwd_L_Loop", "Walk_Fwd_R_Loop", "Walk_Bwd_L_Loop", "Walk_Bwd_R_Loop",
                                                         "Sword_Regular_A", "Sword_Regular_B", "Sword_Regular_C", "Idle_Shield_Loop", "Sprint_Shield_Loop"};

#define MV_PLAYER_WALK_MS 2.29f
#define MV_PLAYER_RUN_MS 6.4f

#define MV_BODY_SLOTS 4u // sex * 2 + class: warrior male, mage male, warrior female, mage female
#define MV_CREATURE_SLOTS 12u // mobs after the human slots: the wolf, the boar, the spider, the kobold, the fish-folk, then the critters (rabbit, chicken, deer, sheep, cow), the stable's horse and the village cat
#define MV_SLOT_HORSE (MV_BODY_SLOTS + 10u)
#define MV_BODY_TOTAL (MV_BODY_SLOTS + MV_CREATURE_SLOTS)
// the hero tier: painted bodies for player warriors and the named NPCs, each with its own clips baked against its own rest pose
typedef enum MvTierBody { MVT_HERO_M, MVT_HERO_F, MVT_MARSHAL, MVT_DRESS, MVT_BAKER, MVT_COUNT, MVT_NONE = 0xff } MvTierBody;
#define MV_HERO_SLOT MV_BODY_TOTAL // the first tier slot
#define MV_TIER_SLOT(t) (MV_HERO_SLOT + (u32)(t))
#define MV_BODY_ALL (MV_BODY_TOTAL + MVT_COUNT)
#define MV_HUMAN_BODY_NEAR_M 200.0f // every player, NPC and walker this near the hero wears its animated body, on screen or not
#define MV_HUMAN_BODY_LEAVE_M 210.0f // and keeps it until it is farther than this, so a border never flickers
#define MV_WALKER_SHADOW_M 14.0f       // a walker's body casts its shadow this near the hero, as far as its body reached before: its static figure casts none, and 200 skinned casters cost 5 ms of GPU
#define MV_WALKER_SHADOW_LEAVE_M 17.0f // and keeps casting it until it is farther than this

// per tier body: the cooked glb (its clips' ground speeds are in mv_clip_gait.h)
hz_global const char *const mv_tier_bodies[MVT_COUNT] = {
    "village_mmo/characters/hero_warrior_m", "village_mmo/characters/hero_warrior_f", "village_mmo/characters/npc_marshal", "village_mmo/characters/npc_dress_woman", "village_mmo/characters/npc_baker",
};
// per NPC row (mv_npcs): the tier body it wears, MVT_NONE keeps its walker body
hz_global const u8 mv_npc_tier[MV_NPC_COUNT] = {
    MVT_BAKER, MVT_MARSHAL, MVT_NONE, MVT_DRESS, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_DRESS, MVT_NONE,
    MVT_NONE, MVT_NONE, MVT_DRESS, MVT_NONE, MVT_DRESS, MVT_DRESS, MVT_NONE, MVT_DRESS, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE,
    MVT_BAKER, MVT_DRESS, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE, MVT_NONE,
};

// per human slot: the cooked glb under assets/
hz_global const char *const mv_human_slots[MV_BODY_SLOTS] = {"village_mmo/characters/warrior_m", "village_mmo/characters/mage_m", "village_mmo/characters/warrior_f", "village_mmo/characters/mage_f"};

// the creature slots' glbs; their clips are Idle_Loop and Walk_Loop (the locomotion clips all play the walk)
hz_global const char *const mv_creature_paths[MV_CREATURE_SLOTS] = {"village_mmo/creatures/wolf", "village_mmo/creatures/boar", "village_mmo/creatures/spider", "village_mmo/creatures/kobold", "village_mmo/creatures/fishfolk", "village_mmo/creatures/rabbit", "village_mmo/creatures/chicken", "village_mmo/creatures/deer", "village_mmo/creatures/sheep", "village_mmo/creatures/cow", "village_mmo/creatures/horse", "village_mmo/creatures/cat"};
hz_global const char *const mv_creature_mats[MV_CREATURE_SLOTS] = {"village_mmo/creatures/materials/wolf_mat_skinned_mat.hzt", "village_mmo/creatures/materials/boar_mat_skinned_mat.hzt", "village_mmo/creatures/materials/spider_mat_skinned_mat.hzt", "village_mmo/creatures/materials/kobold_mat_skinned_mat.hzt", "village_mmo/creatures/materials/fishfolk_mat_skinned_mat.hzt", "village_mmo/creatures/materials/rabbit_mat_skinned_mat.hzt", "village_mmo/creatures/materials/chicken_mat_skinned_mat.hzt", "village_mmo/creatures/materials/deer_mat_skinned_mat.hzt", "village_mmo/creatures/materials/sheep_mat_skinned_mat.hzt", "village_mmo/creatures/materials/cow_mat_skinned_mat.hzt", "village_mmo/creatures/materials/horse_mat_skinned_mat.hzt", "village_mmo/creatures/materials/cat_mat_skinned_mat.hzt"};
// the tint a mob family multiplies its creature material by (rgb); a family without a creature slot is unused
#define MV_TINTS (MV_FAMILIES + 2u) // the families, then the stable's two horse coats
hz_global const v3 mv_creature_tint[MV_TINTS] = {{1.05f, 1.0f, 0.92f}, {0.62f, 0.6f, 0.58f}, {0.8f, 0.74f, 0.72f}, {0.85f, 0.8f, 0.78f}, {1.0f, 0.92f, 0.85f}, {0.82f, 0.86f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}, {1.0f, 1.0f, 1.0f}};
// per creature slot: ground m/s the walk and run clips cover at rate 1 and scale 1 (measured from the planted feet), and the action clips' contact and lengths in seconds;
// a slot without `acts` plays its walk for every locomotion and its idle for the rest
typedef struct MvCreatureSpec {
  f32 walk_ms, run_ms, contact, attack_s, hit_s, death_s;
  b32 acts;
} MvCreatureSpec;
hz_global const MvCreatureSpec mv_creature_specs[MV_CREATURE_SLOTS] = {
    {2.5f, 5.1f, 0.3f, 0.8f, 0.45f, 1.3f, true}, // wolf (its own clips: trot, gallop, lunging bite, flinch, fall onto its side)
    {1.11f, 3.95f, 0.333f, 0.867f, 0.5f, 0.9f, true}, // boar
    {1.12f, 2.69f, 0.333f, 0.867f, 0.5f, 0.9f, true}, // spider
    {0.61f, 2.43f, 0.433f, 0.867f, 1.033f, 2.4f, true}, // kobold (Studio biped presets: walk, run, front kick, hit to body, fall)
    {0.49f, 1.94f, 0.433f, 0.867f, 1.033f, 1.77f, true}, // fish-folk
    {1.16f, 4.29f, 0.333f, 0.867f, 0.5f, 0.9f, true}, // rabbit (the critters never swing; the attack clip is the quadruped's)
    {0.50f, 2.37f, 0.333f, 0.867f, 0.5f, 0.9f, true}, // chicken
    {0.92f, 3.12f, 0.333f, 0.867f, 0.5f, 0.9f, true}, // deer
    {0.95f, 3.61f, 0.333f, 0.867f, 0.5f, 0.9f, true}, // sheep
    {1.13f, 4.43f, 0.333f, 0.867f, 0.5f, 0.9f, true}, // cow
    {1.5f, 5.5f, 0.333f, 0.867f, 0.5f, 0.9f, false}, // horse
    {0.8f, 3.2f, 0.333f, 0.867f, 0.5f, 0.9f, false}, // cat
};

// the creature slot of a mob family (an index after the human slots), or UINT32_MAX while it is drawn procedurally
hz_internal u32 mv_creature_slot(u32 family) {
  switch (family) {
  case MV_FAM_PUP: case MV_FAM_MANGY: return MV_BODY_SLOTS;
  case MV_FAM_TUSKER: return MV_BODY_SLOTS + 1u;
  case MV_FAM_SPIDER: return MV_BODY_SLOTS + 2u;
  case MV_FAM_DIGGER: case MV_FAM_MINER: return MV_BODY_SLOTS + 3u;
  case MV_FAM_MARSH: return MV_BODY_SLOTS + 4u;
  case MV_FAM_RABBIT: return MV_BODY_SLOTS + 5u;
  case MV_FAM_CHICKEN: return MV_BODY_SLOTS + 6u;
  case MV_FAM_DEER: return MV_BODY_SLOTS + 7u;
  case MV_FAM_SHEEP: return MV_BODY_SLOTS + 8u;
  case MV_FAM_COW: return MV_BODY_SLOTS + 9u;
  case MV_FAM_CAT: return MV_BODY_SLOTS + 11u;
  default: return UINT32_MAX;
  }
}

// the joints an emote's gesture turns (mv_gesture.c): [0] right, [1] left
typedef struct MvBodyJoints {
  u32 arm[2], fore[2], hand[2], spine, head;
  b32 found;
} MvBodyJoints;

// the assets of the skinned near-tier bodies: read-only while the frame's systems run
typedef struct MvBodies {
  HzHandleT(ModelBlobAsset) model[MV_BODY_ALL];
  HzHandleT(AnimationBlobAsset) clip[MV_BODY_ALL][MVC_COUNT];
  b32 loaded[MV_BODY_ALL], ready[MV_BODY_ALL];
  u32 hand_r[MV_BODY_ALL], hand_l[MV_BODY_ALL]; // the hands' joints in each slot's skeleton: the weapon's grip and the shield's (UINT32_MAX: none)
  u32 fore_l[MV_BODY_ALL], index_l[MV_BODY_ALL], pinky_l[MV_BODY_ALL]; // the shield's strap: the left forearm, and the knuckles that give the back of the arm
  f32 len[MV_BODY_ALL][MVC_COUNT]; // each clip's length in seconds, once resident
  MvBodyJoints joints[MV_BODY_SLOTS];
} MvBodies;

hz_internal u32 mv_body_slot(u32 class_id, u32 female) { return female * 2u + (class_id == MV_MAGE ? 1u : 0u); }

hz_internal void mv_bodies_init(MvBodies *b, AssetSystem *assets) {
  TempAllocator ta = tctx_temp_allocator_begin(NULL);
  for (u32 s = 0; s < MV_BODY_SLOTS; s++) {
    b->model[s] = asset_load(ModelBlobAsset, assets, .path = str_format(&ta.allocator, "%.glb", fmt_cstr(mv_human_slots[s])).value);
    for (u32 c = 0; c < MVC_COUNT; c++)
      b->clip[s][c] = asset_load(AnimationBlobAsset, assets, .path = str_format(&ta.allocator, "%/%.hza", fmt_cstr(mv_human_slots[s]), fmt_cstr(mv_clip_files[c])).value);
    b->loaded[s] = true;
  }
  for (u32 t = 0; t < MVT_COUNT; t++) {
    u32 at = MV_TIER_SLOT(t);
    b->model[at] = asset_load(ModelBlobAsset, assets, .path = str_format(&ta.allocator, "%.glb", fmt_cstr(mv_tier_bodies[t])).value);
    for (u32 c = 0; c < MVC_COUNT; c++)
      b->clip[at][c] = asset_load(AnimationBlobAsset, assets, .path = str_format(&ta.allocator, "%/%.hza", fmt_cstr(mv_tier_bodies[t]), fmt_cstr(mv_clip_files[c])).value);
    b->loaded[at] = true;
  }
  for (u32 s = 0; s < MV_CREATURE_SLOTS; s++) {
    u32 at = MV_BODY_SLOTS + s;
    const char *path = mv_creature_paths[s];
    b->model[at] = asset_load(ModelBlobAsset, assets, .path = str_format(&ta.allocator, "%.glb", fmt_cstr(path)).value);
    HzHandleT(AnimationBlobAsset) idle = asset_load(AnimationBlobAsset, assets, .path = str_format(&ta.allocator, "%/Idle_Loop.hza", fmt_cstr(path)).value);
    HzHandleT(AnimationBlobAsset) walk = asset_load(AnimationBlobAsset, assets, .path = str_format(&ta.allocator, "%/Walk_Loop.hza", fmt_cstr(path)).value);
    HzHandleT(AnimationBlobAsset) run = walk, atk = idle, hit = idle, die = idle;
    if (mv_creature_specs[s].acts) {
      run = asset_load(AnimationBlobAsset, assets, .path = str_format(&ta.allocator, "%/Run_Loop.hza", fmt_cstr(path)).value);
      atk = asset_load(AnimationBlobAsset, assets, .path = str_format(&ta.allocator, "%/Attack.hza", fmt_cstr(path)).value);
      hit = asset_load(AnimationBlobAsset, assets, .path = str_format(&ta.allocator, "%/Hit.hza", fmt_cstr(path)).value);
      die = asset_load(AnimationBlobAsset, assets, .path = str_format(&ta.allocator, "%/Death.hza", fmt_cstr(path)).value);
    }
    for (u32 c = 0; c < MVC_COUNT; c++) { // a creature has no strafes or combos: every way of moving is its walk or run, every swing its attack
      b32 walks = c == MVC_WALK || c == MVC_JOG || (c >= MVC_JOG_B && c <= MVC_WALK_BR);
      b32 swings = c == MVC_SWORD_ATTACK || (c >= MVC_SWORD_A && c <= MVC_SWORD_C);
      b->clip[at][c] = walks ? walk : (c == MVC_SPRINT || c == MVC_SHIELD_SPRINT) ? run : swings ? atk : c == MVC_HIT ? hit : c == MVC_DEATH ? die : idle;
    }
    b->loaded[at] = true;
  }
  tctx_temp_allocator_end(ta);
}

// main lane, once a frame before the systems: which slots have every asset resident
hz_internal void mv_bodies_update(MvBodies *b, AssetSystem *assets) {
  for (u32 s = 0; s < MV_BODY_ALL; s++) {
    if (!b->loaded[s] || b->ready[s])
      continue;
    b32 ok = asset_is_ready(assets, b->model[s]);
    for (u32 c = 0; c < MVC_COUNT && ok; c++)
      ok = asset_is_ready(assets, b->clip[s][c]);
    b->ready[s] = ok;
    for (u32 c = 0; c < MVC_COUNT && ok; c++) {
      AnimationBlobAsset *clip = asset_get(assets, b->clip[s][c], AnimationBlobAsset);
      b->len[s][c] = clip ? clip->length : 1.0f;
    }
    b->hand_r[s] = b->hand_l[s] = b->fore_l[s] = b->index_l[s] = b->pinky_l[s] = UINT32_MAX;
    ModelBlobAsset *m = ok ? asset_get(assets, b->model[s], ModelBlobAsset) : NULL;
    Array(StringBlob) names = {0};
    if (m)
      names = blob_array_get(StringBlob, &m->joint_names);
    MvBodyJoints bj = {.arm = {UINT32_MAX, UINT32_MAX}, .fore = {UINT32_MAX, UINT32_MAX}, .hand = {UINT32_MAX, UINT32_MAX}, .spine = UINT32_MAX, .head = UINT32_MAX};
    for (u32 j = 0; j < names.len; j++) {
      const char *jn = string_blob_get(&names.items[j]);
      if (!jn)
        continue;
      if (cstr_equal(jn, "mixamorig:RightHand"))
        b->hand_r[s] = bj.hand[0] = j;
      else if (cstr_equal(jn, "mixamorig:LeftHand"))
        b->hand_l[s] = bj.hand[1] = j;
      else if (cstr_equal(jn, "mixamorig:RightArm"))
        bj.arm[0] = j;
      else if (cstr_equal(jn, "mixamorig:LeftArm"))
        bj.arm[1] = j;
      else if (cstr_equal(jn, "mixamorig:RightForeArm"))
        bj.fore[0] = j;
      else if (cstr_equal(jn, "mixamorig:LeftForeArm"))
        b->fore_l[s] = bj.fore[1] = j;
      else if (cstr_equal(jn, "mixamorig:LeftHandIndex1"))
        b->index_l[s] = j;
      else if (cstr_equal(jn, "mixamorig:LeftHandPinky1"))
        b->pinky_l[s] = j;
      else if (cstr_equal(jn, "mixamorig:Spine1"))
        bj.spine = j;
      else if (cstr_equal(jn, "mixamorig:Head"))
        bj.head = j;
    }
    bj.found = bj.arm[0] != UINT32_MAX && bj.arm[1] != UINT32_MAX && bj.fore[0] != UINT32_MAX && bj.fore[1] != UINT32_MAX && bj.hand[0] != UINT32_MAX &&
               bj.hand[1] != UINT32_MAX && bj.spine != UINT32_MAX && bj.head != UINT32_MAX;
    if (s < MV_BODY_SLOTS)
      b->joints[s] = bj;
  }
}

#include "mv_clip_gait.h"

// the row of mv_clip_speed / mv_clip_steps a body slot reads, or -1 for a creature
hz_internal i32 mv_gait_row(u32 slot) { return slot < MV_BODY_SLOTS ? (i32)slot : slot >= MV_HERO_SLOT ? (i32)(MV_BODY_SLOTS + slot - MV_HERO_SLOT) : -1; }

// the rate that matches a moving clip's feet to `speed` m/s at `scale`: its measured ground speed, else the forward jog's
hz_internal f32 mv_clip_rate(u32 slot, u32 clip, f32 speed, f32 scale) {
  i32 row = mv_gait_row(slot);
  f32 native = 0.0f;
  if (row < 0) {
    const MvCreatureSpec *cs = &mv_creature_specs[slot - MV_BODY_SLOTS];
    native = clip == MVC_SPRINT || clip == MVC_SHIELD_SPRINT ? cs->run_ms : cs->walk_ms;
  } else {
    native = mv_clip_speed[row][clip] > 0.0f ? mv_clip_speed[row][clip] : mv_clip_speed[row][MVC_JOG];
  }
  return native > 0.0f ? speed / (m_maxf(scale, 0.1f) * native) : 1.0f;
}

// the eight-way sector of a body's travel against its facing: 0 forward, counting toward its left in 45 degree steps (2 left, 4 back, 6 right)
hz_internal u32 mv_travel_sector(v2 vel, f32 yaw) {
  f32 fwd = vel.x * m_sinf(yaw) + vel.y * m_cosf(yaw), left = vel.x * m_cosf(yaw) - vel.y * m_sinf(yaw); // a body facing +z has its left at +x
  i32 k = (i32)m_floorf(m_atan2f(left, fwd) / (0.25f * M_PI) + 0.5f);
  return (u32)(((k % 8) + 8) % 8);
}
hz_global const u8 mv_jog_dirs[8] = {MVC_JOG, MVC_JOG_FL, MVC_JOG_L, MVC_JOG_BL, MVC_JOG_B, MVC_JOG_BR, MVC_JOG_R, MVC_JOG_FR};
hz_global const u8 mv_walk_dirs[8] = {MVC_WALK_F, MVC_WALK_FL, MVC_WALK_L, MVC_WALK_BL, MVC_WALK_B, MVC_WALK_BR, MVC_WALK_R, MVC_WALK_FR};

// the clip a body of `slot` plays and its rate: states first, then the way it moves; a moving clip's rate matches its feet to `speed` m/s at `scale`
hz_internal u32 mv_body_clip(u32 slot, f32 speed, f32 scale, u32 st, b32 moving, b32 walking, f32 *rate) {
  *rate = 1.0f;
  if (moving) {
    b32 human = mv_gait_row(slot) >= 0;
    u32 clip = walking ? MVC_WALK : human ? MVC_JOG : MVC_SPRINT;
    *rate = mv_clip_rate(slot, clip, speed, scale);
    return clip;
  }
  switch (st) {
  case MV_STATE_DANCE: return MVC_DANCE;
  case MV_STATE_SIT: return MVC_SIT_IDLE;
  case MV_STATE_SLEEP: return MVC_DEATH;
  case MV_STATE_KNEEL: return MVC_CROUCH;
  case MV_STATE_WAVE: return MVC_TALK;
  case MV_STATE_CHEER: return MVC_SPELL_IDLE;
  case MV_STATE_FIGHT: return MVC_SWORD_ATTACK;
  default: break;
  }
  return MVC_IDLE;
}
