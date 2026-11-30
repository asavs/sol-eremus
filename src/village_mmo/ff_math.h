#pragma once
#include "ff_catalog.h"

typedef struct {
  i32 level, strength, stamina, dexterity, intelligence;
  u32 job_id, weapon_id;
} FFPlayerStats;

typedef struct {
  i32 hp, mp, fp;
} FFPools;
typedef struct {
  i32 damage;
  b32 hit, critical;
  i32 chance, low, high, power, defense;
} FFHit;
typedef struct {
  i32 level;
  i64 xp;
  i32 stat_points, skill_points;
} FFProgress;

typedef enum {
  FF_ROLL_HIT,
  FF_ROLL_CRIT,
  FF_ROLL_KNOCKBACK,
  FF_ROLL_POWER,
  FF_ROLL_BLOCK,
  FF_ROLL_PROC,
  FF_ROLL_LOOT_GATE,
  FF_ROLL_GOLD,
  FF_ROLL_DROP,
  FF_ROLL_COUNT
} FFRollKind;

typedef struct {
  u32 state;
  u32 (*draw)(void *context, FFRollKind kind, u32 exclusive_bound);
  void *context;
} FFRolls;

typedef struct {
  u32 item_id;
  i32 quantity, upgrade;
} FFAward;
typedef void (*FFEmitAward)(void *context, FFAward award);

FFPools ff_pools(FFPlayerStats p);
f32 ff_motion_speed(FFPlayerStats p);
FFHit ff_player_attack(FFPlayerStats p, const FFMonster *m, u32 skill_id, i32 rank, FFRolls *rng);
FFHit ff_monster_attack(const FFMonster *m, i32 slot, FFPlayerStats p, FFRolls *rng);
i32 ff_magic_damage(i32 attack, i32 resist_rate_pct, i32 flat_def, i32 typed_resist_pct, f32 affinity);
i32 ff_element_factor(i32 attack_type, i32 attack_level, i32 defense_type, i32 defense_level);
i32 ff_final_damage(i32 damage, i32 level_delta, f32 multiplier);
i64 ff_kill_xp(i32 player_level, i32 mob_level, i64 base_xp, i64 credit, i64 total, f32 distance_sq);
FFProgress ff_gain_xp(FFProgress p, i64 amount, u32 job_id);
b32 ff_in_reach(f32 distance_sq, f32 range, f32 anchor_radius, f32 victim_radius);
b32 ff_can_aggro(b32 active, f32 range, f32 distance_sq);
b32 ff_should_return(f32 home_horizontal_sq, f32 last_hit_horizontal_sq, b32 flying);
b32 ff_can_pickup(b32 owner_or_party, u32 elapsed_ms);
void ff_roll_loot(const FFMonster *m, i32 player_level, FFRolls *rng, FFEmitAward emit, void *context);
void ff_roll_loot_table(const FFMonster *m, i32 player_level, const FFDrop *rows, u32 count, u32 gold_index, FFRolls *rng, FFEmitAward emit,
                        void *context);
