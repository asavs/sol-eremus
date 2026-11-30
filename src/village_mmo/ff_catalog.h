#pragma once
#include "lib/typedefs.h"

#define FF_DATA_SCHEMA_VERSION 1u
#define FF_UNSET (-1)

typedef struct {
  i32 strength, stamina, dexterity, intelligence, level;
  i64 xp;
} FFPlayerStart;

typedef struct {
  i32 level;
  u32 line;
  i64 cost_to_enter, pxp;
  i32 gp_on_entry;
  i64 kill_xp_limit, lifetime_xp, xp_to_next;
} FFLevel;

typedef struct {
  const char *key;
  u32 id, line;
  f32 attack_speed, max_hp, max_mp, max_fp, defense;
  f32 hp_recovery, mp_recovery, fp_recovery;
  f32 melee_sword, melee_axe, melee_staff, melee_stick, melee_knuckle;
  f32 magic_wand, blocking, melee_yoyo, critical;
} FFJob;

typedef struct {
  const char *key;
  f32 base_reach_wu;
  u32 line;
} FFRange;

typedef struct {
  const char *key, *name;
  u32 id, line, name_line, extra_line;
  i32 level, strength, stamina, dexterity, intelligence, hit, evade;
  i32 min_attack, max_attack, base_hp, armor;
  i64 base_xp;
  i32 reattack_ms, element_id;
  const char *rank, *behavior;
  f32 move_factor, attack_first_wu;
  i32 max_items, gold_min, gold_max;
  const char *ai_key, *ai_script_summary;
  i32 magic_resist, element_strength;
  i32 resist_electric_pct, resist_fire_pct, resist_wind_pct, resist_water_pct, resist_earth_pct;
  u32 attack1_id, attack2_id, attack3_id;
} FFMonster;

typedef struct {
  const char *key, *weapon_type, *range_key;
  u32 id, line;
  i32 min_add, max_add;
} FFMonsterAttack;

typedef struct {
  u32 monster_id, item_id, line, numerator;
  i32 upgrade, count_arg;
} FFDrop;

typedef struct {
  const char *key, *name, *kind;
  u32 id, line, name_line;
  i32 stack_limit, base_cost;
} FFItem;

typedef struct {
  const char *key, *name, *kind;
  u32 id, line, name_line;
  i32 stack_limit, base_cost;
  const char *job, *hands, *weapon_type, *range_key;
  i32 equip_level, min_power, max_power;
  f32 atk_speed_factor;
  const char *element_key;
  i32 element_strength, add_skill_min, add_skill_max, req_mp_raw;
} FFWeapon;

typedef struct {
  const char *key, *name;
  u32 id, line, name_line;
  i32 ver;
  const char *job, *hands, *requires_kind, *ammo_kind;
  i32 requires_level;
  const char *requires_skill;
  i32 requires_rank, max_rank;
  const char *family, *target, *activation, *region, *range_key, *ready_type;
  i32 ready_ms, continuous_pain_raw;
  const char *stat, *refer_target;
  i32 refer_value;
  const char *combo_style;
} FFSkill;

typedef struct {
  const char *key;
  u32 id, skill_id, line;
  i32 rank, power_min, power_max, attack_speed_raw, chance_pct;
  const char *effect_stat;
  i32 amount;
  const char *proc_key;
  i32 mp, fp, cooldown_raw_ms, cast_raw_ms, loaded_cooldown_ms, loaded_cast_ms;
  i32 radius_wu, tick_ms, duration_ms, combo_ms;
  i32 projectile_count_raw;
} FFSkillRank;

typedef struct {
  const char *key;
  u32 id, line;
  const char *effect_stat, *effect_value;
  i32 duration_ms;
} FFProcEffect;

typedef struct {
  u32 schema_version, level_cap, drop_roll_scale;
  FFPlayerStart player_start;
  const FFLevel *levels;
  u32 level_count;
  const FFJob *jobs;
  u32 job_count;
  const FFRange *ranges;
  u32 range_count;
  const FFMonster *monsters;
  u32 monster_count;
  const FFMonsterAttack *monster_attacks;
  u32 monster_attack_count;
  const FFDrop *drops;
  u32 drop_count;
  const FFItem *items;
  u32 item_count;
  const FFWeapon *weapons;
  u32 weapon_count;
  const FFSkill *skills;
  u32 skill_count;
  const FFSkillRank *skill_ranks;
  u32 skill_rank_count;
  const FFProcEffect *proc_effects;
  u32 proc_effect_count;
} FFData;

const FFData *ff_catalog(void);
const FFJob *ff_job(u32 id);
const FFMonster *ff_monster(u32 id);
const FFMonsterAttack *ff_virtual_attack(u32 id);
const FFSkill *ff_skill(u32 id);
const FFItem *ff_item(u32 id);
const FFWeapon *ff_weapon(u32 id);
const FFLevel *ff_level(i32 level);
const FFSkillRank *ff_rank(u32 skill_id, i32 rank);
const char *ff_item_name(u32 id);
