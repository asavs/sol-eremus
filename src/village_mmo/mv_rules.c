// Numbers and small helpers every system shares: hashes, names, class stats by level
#include "ff_math.h"

force_inline u32 mv_hash(u64 x) {
  x ^= x >> 33;
  x *= 0xff51afd7ed558ccdull;
  x ^= x >> 33;
  x *= 0xc4ceb9fe1a85ec53ull;
  x ^= x >> 33;
  return (u32)x;
}

#define MV_NAME_COUNT 32
hz_global const char *const mv_first_names[MV_NAME_COUNT] = {
    "Aldric", "Brenna", "Cael",   "Dunya", "Edric", "Fenna", "Garrick", "Hilda", "Ivor",   "Jessa", "Kellan",
    "Lorna",  "Marek",  "Nessa",  "Osric", "Petra", "Quill", "Rowan",   "Sigrid", "Tobin", "Una",   "Varek",
    "Wynne",  "Xander", "Ysolde", "Zane",  "Bram",  "Cora",  "Doran",    "Elsa",   "Finn",  "Greta"};

// the name a walker's look picks; players carry multiplayer's
hz_internal String mv_look_name_str(const MvLook *l) { return cstr_to_str(mv_first_names[mv_look_hash(l) % MV_NAME_COUNT]); }

// the name's bytes, up to the first zero
hz_internal String mv_name_str(const MvName *n) {
  const char *s = (const char *)n->text;
  u32 len = 0;
  while (len < sizeof(n->text) && s[len])
    len++;
  return (String){.value = (char *)s, .len = len};
}

hz_global const f32 mv_hp_table[MV_CLASS_COUNT][3] = {{60.0f, 136.0f, 231.0f}, {51.0f, 102.0f, 177.0f}};
hz_global const f32 mv_mana_table[3] = {165.0f, 331.0f, 486.0f};

// life by level: the level 1, 5 and 10 values, linear between
hz_internal i32 mv_class_hp(u32 class_id, u32 level) {
  f32 l = (f32)(level < 1u ? 1u : level > 10u ? 10u : level);
  const f32 *h = mv_hp_table[class_id];
  return (i32)(l <= 5.0f ? m_lerpf(h[0], h[1], (l - 1.0f) / 4.0f) : m_lerpf(h[1], h[2], (l - 5.0f) / 5.0f) + 0.5f);
}

// mana by level (mage); a warrior's rage pool is 100
hz_internal i32 mv_class_power_max(u32 class_id, u32 level) {
  if (class_id == MV_WARRIOR)
    return 100;
  f32 l = (f32)(level < 1u ? 1u : level > 10u ? 10u : level);
  return (i32)(l <= 5.0f ? m_lerpf(mv_mana_table[0], mv_mana_table[1], (l - 1.0f) / 4.0f) : m_lerpf(mv_mana_table[1], mv_mana_table[2], (l - 5.0f) / 5.0f) + 0.5f);
}

// a fresh avatar at `level`: full life, full mana (rage starts empty), nothing in the bag
hz_internal void mv_avatar_stats_init(EcsWorld *w, EcsEntity e, u32 class_id, u32 level) {
  i32 hp = mv_class_hp(class_id, level), pm = mv_class_power_max(class_id, level);
  ecs_component_set(w, e, MvUnit, {.class_id = class_id, .level = level, .hp = hp, .hp_max = hp, .power = class_id == MV_MAGE ? pm : 0, .power_max = pm});
  ecs_component_set(w, e, MvCaster, {0});
  ecs_component_set(w, e, MvPurse, {0});
  ecs_component_set(w, e, MvFeed, {0});
}

hz_internal MvItemRow mv_item_row(u32 id) {
  if (id < MV_ITEM_COUNT)
    return mv_items[id];
  const FFItem *item = ff_item(id);
  if (item)
    return (MvItemRow){.name = item->name, .sell = (u32)m_imax(0, item->base_cost / 4)};
  const FFWeapon *weapon = ff_weapon(id);
  return (MvItemRow){.name = weapon ? weapon->name : "Unknown item"};
}

hz_internal u32 mv_ff_next_xp(u32 level) {
  const FFLevel *row = ff_level((i32)level);
  return row && row->xp_to_next > 0 ? (u32)row->xp_to_next : 0u;
}

hz_internal u32 mv_ff_skill_id(u32 job, u32 slot) {
  if (job == 3u)
    return slot == 1u ? 104u : slot == 3u ? 105u : 0u;
  return slot == 1u ? 1u : slot == 2u ? (job == 1u ? 4u : 2u) : 0u;
}

hz_internal FFPlayerStats mv_ff_stats(const MvUnit *u, const MvPurse *p) {
  return (FFPlayerStats){.level = (i32)u->level, .job_id = u->job, .weapon_id = u->weapon_id,
                         .strength = (i32)p->stats[0], .stamina = (i32)p->stats[1],
                         .dexterity = (i32)p->stats[2], .intelligence = (i32)p->stats[3]};
}

hz_internal void mv_ff_pools(MvUnit *u, const MvPurse *p, b32 refill) {
  FFPools pools = ff_pools(mv_ff_stats(u, p));
  u->hp_max = pools.hp;
  u->mp_max = pools.mp;
  u->fp_max = pools.fp;
  u->hp = refill ? pools.hp : m_imin(u->hp, pools.hp);
  u->mp = refill ? pools.mp : m_imin(u->mp, pools.mp);
  u->fp = refill ? pools.fp : m_imin(u->fp, pools.fp);
}

hz_internal void mv_ff_avatar_init(EcsWorld *w, EcsEntity e) {
  FFPlayerStart start = ff_catalog()->player_start;
  MvPurse p = {.stats = {(u32)start.strength, (u32)start.stamina, (u32)start.dexterity, (u32)start.intelligence}};
  MvUnit u = {.weapon_id = 21u, .level = (u32)start.level};
  mv_ff_pools(&u, &p, true);
  ecs_component_set(w, e, MvUnit, u);
  ecs_component_set(w, e, MvPurse, p);
  ecs_component_set(w, e, MvCaster, {0});
  ecs_component_set(w, e, MvFeed, {0});
}

// ---- time ----

#define MV_TICKS(seconds) ((u32)((seconds) * (f32)MV_TICK_HZ + 0.5f))

// ---- abilities ----

typedef enum MvAbility {
  MV_AB_NONE = 0,
  MV_AB_STRIKE, // Mighty Strike: the next swing hits harder
  MV_AB_RUSH,   // Rush: carries the warrior to its target
  MV_AB_GASH,   // Gash: bleeds
  MV_AB_FIREBALL,
  MV_AB_ICE_SHARD,
  MV_AB_FLAME_BURST,
  MV_AB_AUTO, // a white swing, for the feed
  MV_AB_COUNT,
} MvAbility;

typedef struct MvAbilityDef {
  const char *name;
  u32 class_id;
  u32 level;       // unlocked at
  i32 cost;        // rage or mana
  u32 cast_ticks;  // 0 instant
  u32 cd_ticks;
  u32 gcd;         // 1 for the global cooldown
  f32 range_yd;
  f32 min_range_yd;
  i32 dmg_min, dmg_max;
  b32 melee;
} MvAbilityDef;

hz_global const MvAbilityDef mv_abilities[MV_AB_COUNT] = {
    {0},
    {"Mighty Strike", MV_WARRIOR, 1, 15, 0, 0, 0, 0.0f, 0.0f, 11, 11, true},
    {"Rush", MV_WARRIOR, 4, 0, 0, 900, 1, 25.0f, 8.0f, 0, 0, false},
    {"Gash", MV_WARRIOR, 4, 10, 0, 0, 1, 0.0f, 0.0f, 15, 15, true},
    {"Fireball", MV_MAGE, 1, 30, 90, 0, 1, 35.0f, 0.0f, 14, 22, false},
    {"Ice Shard", MV_MAGE, 4, 25, 90, 0, 1, 30.0f, 0.0f, 18, 20, false},
    {"Flame Burst", MV_MAGE, 6, 40, 0, 480, 1, 20.0f, 0.0f, 27, 35, false},
    {"Attack", 0, 1, 0, 0, 0, 0, 0.0f, 0.0f, 0, 0, true},
};

// the ability on `slot` (1 to 3) of a class, or none
hz_internal u32 mv_ability_for_slot(u32 class_id, u32 slot) {
  if (slot < 1u || slot > 3u)
    return MV_AB_NONE;
  return (class_id == MV_WARRIOR ? MV_AB_STRIKE : MV_AB_FIREBALL) + (slot - 1u);
}

// the slot (0 to 2) an ability sits in, for its cooldown
force_inline u32 mv_ability_slot(u32 ability) { return (ability - MV_AB_STRIKE) % 3u; }

#define MV_GCD_TICKS 90u
#define MV_COMBAT_TICKS 300u // combat ends this long after the last hostile action
#define MV_MELEE_RANGE (5.0f * MV_YD)
#define MV_MELEE_LEEWAY (2.667f * MV_YD) // added when both sides are moving
#define MV_FACING_COS 0.5f               // 120 degrees in front: the half angle is 60
#define MV_TARGET_MAX (40.0f * MV_YD)    // Tab reaches this far
#define MV_LOOT_RANGE (5.0f * MV_YD)

typedef enum MvError {
  MV_ERR_NONE = 0,
  MV_ERR_NO_TARGET,
  MV_ERR_RANGE,
  MV_ERR_TOO_CLOSE,
  MV_ERR_FACING,
  MV_ERR_POWER,
  MV_ERR_NOT_READY,
  MV_ERR_INTERRUPTED,
  MV_ERR_LOS,
  MV_ERR_CASTING,
  MV_ERR_INVALID,
  MV_ERR_COMBAT,
  MV_ERR_DEAD,
  MV_ERR_MONEY,
  MV_ERR_BAG_FULL,
  MV_ERR_CHAT_BUSY,
  MV_ERR_NO_PLAYER,
  MV_ERR_NAME_SHARED,
  MV_ERR_TOO_FAR,
  MV_ERR_COUNT,
} MvError;

hz_internal const char *mv_error_text(u32 e) {
  switch (e) {
  case MV_ERR_NO_TARGET: return "You have no target";
  case MV_ERR_RANGE: return "Out of range";
  case MV_ERR_TOO_CLOSE: return "Target too close";
  case MV_ERR_FACING: return "You must be facing your target";
  case MV_ERR_POWER: return "Not enough power";
  case MV_ERR_NOT_READY: return "Spell is not ready yet";
  case MV_ERR_INTERRUPTED: return "Interrupted";
  case MV_ERR_LOS: return "Target not in line of sight";
  case MV_ERR_CASTING: return "Can't do that while casting";
  case MV_ERR_INVALID: return "Invalid target";
  case MV_ERR_COMBAT: return "Can't do that while in combat";
  case MV_ERR_DEAD: return "You are dead";
  case MV_ERR_MONEY: return "Not enough money";
  case MV_ERR_BAG_FULL: return "Inventory is full";
  case MV_ERR_CHAT_BUSY: return "Channel is busy";
  case MV_ERR_NO_PLAYER: return "No player by that name";
  case MV_ERR_NAME_SHARED: return "More than one player has that name";
  case MV_ERR_TOO_FAR: return "You are too far away.";
  default: return "";
  }
}

hz_internal void mv_error(MvCaster *cs, u32 code) {
  cs->error_code = code;
  cs->error_seq++;
}

// ---- progression ----

hz_global const u32 mv_xp_to_next[10] = {400, 900, 1400, 2100, 2800, 3600, 4500, 5400, 6500, 0};

// the class constant of the rage formulas: c(L)
force_inline f32 mv_rage_c(u32 level) {
  f32 l = (f32)level;
  return 0.0091107836f * l * l + 3.225598133f * l + 4.2652911f;
}

// melee attack power: the warrior values at level 1, 5 and 10; a mage has none
// the class's weapon: the sword swings every 1.9 s for 2-4, the staff every 2.9 s for 3-5, before attack power
hz_internal f32 mv_weapon_speed(u32 class_id) { return class_id == MV_WARRIOR ? 1.9f : 2.9f; }
hz_internal i32 mv_weapon_lo(u32 class_id) { return class_id == MV_WARRIOR ? 2 : 3; }
hz_internal i32 mv_weapon_hi(u32 class_id) { return class_id == MV_WARRIOR ? 4 : 5; }

hz_internal f32 mv_attack_power(u32 class_id, u32 level) {
  if (class_id != MV_WARRIOR)
    return 0.0f;
  f32 l = (f32)(level < 1u ? 1u : level > 10u ? 10u : level);
  return l <= 5.0f ? m_lerpf(29.0f, 51.0f, (l - 1.0f) / 4.0f) : m_lerpf(51.0f, 76.0f, (l - 5.0f) / 5.0f);
}

// kill experience: base 5 L + 45 scaled by the level difference, zero past the grey level
hz_internal u32 mv_kill_xp(u32 player_level, u32 mob_level) {
  i32 gray = player_level <= 5u ? 0 : (i32)player_level - 5 - (i32)player_level / 10;
  if ((i32)mob_level <= gray)
    return 0;
  f32 base = (f32)(5u * player_level + 45u);
  if (mob_level >= player_level)
    return (u32)(base * (1.0f + 0.05f * (f32)m_imin((int)(mob_level - player_level), 4)));
  f32 zd = player_level < 8u ? 5.0f : player_level < 10u ? 6.0f : 7.0f;
  return (u32)(base * (zd + (f32)mob_level - (f32)player_level) / zd);
}

// ---- items: the generated table (mv_data.h): loot and vendor stock, prices in copper ----

#define MV_STACK_MAX 20u

// ---- hit rolls: from the actor's ghost, its own action number and the target's ghost: the same actions give the same numbers at any latency ----

force_inline u32 mv_roll(u32 seq, u32 src, u32 dst, u32 salt) {
  return mv_hash(((u64)seq << 40) ^ ((u64)src << 20) ^ ((u64)dst << 4) ^ (u64)salt * 0x9e3779b97f4a7c15ull) % 10000u;
}

// an integer in [lo, hi] from a roll
force_inline i32 mv_roll_range(u32 roll, i32 lo, i32 hi) { return hi <= lo ? lo : lo + (i32)(roll % (u32)(hi - lo + 1)); }

// the fraction of physical damage that gets through armour
force_inline f32 mv_armor_factor(f32 armor, u32 attacker_level) {
  f32 x = 0.1f * armor / (8.5f * (f32)attacker_level + 40.0f);
  return 1.0f - m_minf(x / (1.0f + x), 0.75f);
}
