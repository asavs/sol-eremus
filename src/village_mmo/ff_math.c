#include "ff_math.h"
#include "lib/hzmath.h"
#include "lib/string.h"

hz_internal u32 ff_draw(FFRolls *r, FFRollKind kind, u32 n) {
  if (r->draw)
    return r->draw(r->context, kind, n) % n;
  r->state = 1103515245u * r->state + 12345u;
  return r->state % n;
}

hz_internal i32 ff_interval(FFRolls *r, FFRollKind kind, i32 lo, i32 end) {
  return lo + (end > lo ? (i32)ff_draw(r, kind, (u32)(end - lo)) : 0);
}

hz_internal FFPlayerStats ff_effective_stats(FFPlayerStats p) {
  p.strength = m_imax(1, p.strength);
  p.stamina = m_imax(1, p.stamina);
  p.dexterity = m_imax(1, p.dexterity);
  p.intelligence = m_imax(1, p.intelligence);
  return p;
}

FFPools ff_pools(FFPlayerStats p) {
  const FFJob *j = ff_job(p.job_id);
  if (!j || !ff_level(p.level))
    return (FFPools){0};
  p = ff_effective_stats(p);
  f32 l = (f32)p.level, s = (f32)p.stamina, i = (f32)p.intelligence;
  return (FFPools){(i32)(j->max_hp * l / 2 * ((l + 1) / 4) * (1 + s / 50) + s * 10 + 80),
                   (i32)((2 * l + 8 * i) * j->max_mp + 22 + i * j->max_mp), (i32)((2 * l + 6 * s) * j->max_fp + s * j->max_fp)};
}

f32 ff_motion_speed(FFPlayerStats p) {
  const FFJob *j = ff_job(p.job_id);
  const FFWeapon *w = ff_weapon(p.weapon_id);
  if (!j || !w)
    return 1;
  p = ff_effective_stats(p);
  static const f32 steps[] = {.08f, .16f, .24f, .32f,  .40f,  .48f,  .56f,  .64f,  .72f,
                              .80f, .88f, .96f, 1.04f, 1.12f, 1.20f, 1.30f, 1.38f, 1.50f};
  i32 a = (i32)(j->attack_speed + w->atk_speed_factor * (4 * p.dexterity + p.level / 8.f) - 3);
  a = MIN(a, 187);
  return m_clampf(25.f / (200 - a) + steps[MAX(0, MIN(17, a / 10))], .1f, 2);
}

hz_internal i32 ff_stat_power(FFPlayerStats p, const FFWeapon *w, const FFJob *j) {
  if (cstr_equal(w->kind, "IK3_SWD"))
    return (i32)((p.strength - 12) * j->melee_sword + 1.1f * p.level);
  if (cstr_equal(w->kind, "IK3_AXE"))
    return (i32)((p.strength - 12) * j->melee_axe + 1.2f * p.level);
  if (cstr_equal(w->kind, "IK3_STAFF"))
    return (i32)((p.strength - 10) * j->melee_staff + 1.1f * p.level);
  if (cstr_equal(w->kind, "IK3_CHEERSTICK"))
    return (i32)((p.strength - 10) * j->melee_stick + 1.3f * p.level);
  if (cstr_equal(w->kind, "IK3_KNUCKLEHAMMER"))
    return (i32)((p.strength - 10) * j->melee_knuckle + 1.2f * p.level);
  if (cstr_equal(w->kind, "IK3_WAND"))
    return (i32)((p.intelligence - 10) * j->magic_wand + 1.2f * p.level);
  if (cstr_equal(w->kind, "IK3_YOYO"))
    return (i32)((p.strength - 12) * j->melee_yoyo + 1.1f * p.level);
  if (cstr_equal(w->kind, "IK3_BOW"))
    return (i32)(((p.dexterity - 14) * 4 + 1.3f * p.level + .2f * p.strength) * .7f);
  return 0;
}

i32 ff_element_factor(i32 at, i32 a, i32 dt, i32 d) {
  static const i32 stronger_than[] = {0, 4, 1, 2, 5, 3};
  static const i32 factor[] = {0,    200,  221,  256,  305,  368,  446,  537,  642,  761, 895,
                               1042, 1203, 1379, 1568, 1772, 1989, 2221, 2467, 2726, 3000};
  static const i32 bonus[] = {0,    500,  522,  560,  612,  680,  763,  860,  973,  1101, 1244,
                              1402, 1575, 1763, 1966, 2184, 2417, 2665, 2998, 3207, 3500};
  if (at < 0 || at > 5 || dt < 0 || dt > 5 || (!at && !dt))
    return 10000;
  a = MAX(0, MIN(20, a));
  d = MAX(0, MIN(20, d));
  i32 k = a - d, extra = 0;
  if (at && dt && stronger_than[at] == dt) {
    k = a - MAX(d - 5, 0);
    extra = bonus[MAX(k, 0)];
  } else if (at && dt && stronger_than[dt] == at) {
    k -= 5;
  } else if (!a) {
    k = -MAX(d - 3, 0);
  }
  return 10000 + extra + (k >= 0 ? factor[k] : -factor[MIN(-k, 20)]);
}

hz_internal i32 ff_scale_bp(i32 value, i32 basis_points) {
  i64 prod = (i64)value * basis_points;
  return (i32)((prod + (prod < 0 ? -5000 : 5000)) / 10000);
}

hz_internal i32 ff_core_def(i32 lv, i32 sta, i32 armor, f32 job) {
  i32 core = (i32)((2 * lv + sta / 2) / 2.8f - 4 + (sta - 14) * job) + armor / 4;
  return MAX(0, core);
}

i32 ff_final_damage(i32 d, i32 level_delta, f32 multiplier) {
  if (level_delta > 0)
    multiplier *= m_cosf(3.1415926535f * MIN(15, level_delta) / 32);
  return MAX(1, (i32)(d * multiplier));
}

hz_internal FFHit ff_generic(FFPlayerStats p, const FFMonster *m, const FFJob *j, b32 npc, i32 lo, i32 hi, b32 wand, FFRolls *r) {
  i32 al = npc ? m->level : p.level, dl = npc ? p.level : m->level;
  i32 hr = npc ? m->hit : p.dexterity, er = npc ? p.dexterity / 2 : m->evade;
  f32 accuracy = npc ? (1.5f * hr / (hr + er)) * 2 * (.5f * al / (al + .3f * dl)) * 100
                     : (1.6f * hr / (hr + er)) * 1.5f * (1.2f * al / (al + dl)) * 100;
  FFHit hit = {.chance = (i32)m_clampf(accuracy, 20, 96)};
  if (ff_draw(r, FF_ROLL_HIT, 100) >= (u32)hit.chance)
    return hit;
  hit.hit = true;
  i32 crit = npc ? m->dexterity / 10 : (i32)((p.dexterity / 10) * j->critical);
  hit.critical = (i32)ff_draw(r, FF_ROLL_CRIT, 100) < crit;
  if (hit.critical && !wand) {
    lo = (i32)(lo * (al <= dl ? 1.1f : npc ? 1.4f : 1.2f));
    hi = (i32)(hi * (al <= dl ? 1.4f : npc ? 1.8f : 2.f));
    ff_draw(r, FF_ROLL_KNOCKBACK, 100);
  }
  hit.low = lo;
  hit.high = hi;
  i32 power = ff_interval(r, FF_ROLL_POWER, lo, hi);
  if (wand) {
    hit.power = (i32)(power * .6f);
    hit.defense = (i32)(m->magic_resist / 7.f + 1);
    i32 d = MAX(0, hit.power - hit.defense);
    hit.damage = ff_final_damage(hit.critical ? (i32)(d * 2.3f) : d, dl - al, 1);
    return hit;
  }
  i32 bp = npc ? ff_element_factor(m->element_id, m->element_strength, 0, 0) : ff_element_factor(0, 0, m->element_id, m->element_strength);
  power = ff_scale_bp(power, bp);
  hit.power = npc && al > dl ? (i32)(power * (1 + .05f * (al - dl))) : power;
  i32 defense = npc ? ff_core_def(p.level, p.stamina, 0, j->defense) : ff_core_def(m->level, m->stamina, m->armor, 1);
  hit.defense = ff_scale_bp(defense, bp);
  i32 d = MAX(0, hit.power - hit.defense);
  if (d > 0) {
    i32 roll = (i32)ff_draw(r, FF_ROLL_BLOCK, npc ? 80 : 100);
    if (roll >= (npc ? 75 : 95))
      d /= 10;
    else if (roll > 5 && npc) {
      f32 b = dl / ((dl + al) * 15.f) + m_minf(10, (p.dexterity + m->dexterity + 2) * (p.dexterity - m->dexterity) / 800.f);
      i32 block = (i32)(p.dexterity / 8.f * j->blocking + m_maxf(0, b));
      if (roll < block)
        d = 0;
    } else if (roll > 5 && (m->evade - dl) / 2 > roll)
      d /= 5;
  }
  if (npc)
    d = MAX(d, hit.power / 10);
  if (!d)
    hit.critical = false;
  hit.damage = ff_final_damage(d, dl - al, 1);
  return hit;
}

i32 ff_magic_damage(i32 attack, i32 resist_rate_pct, i32 flat_def, i32 typed_resist_pct, f32 affinity) {
  i32 net = attack - (i32)((i64)attack * resist_rate_pct / 100) - flat_def;
  net = (i32)(MAX(0, net) * (1 - typed_resist_pct / 100.f));
  return (i32)(net * affinity);
}

FFHit ff_player_attack(FFPlayerStats p, const FFMonster *m, u32 skill_id, i32 rank, FFRolls *rng) {
  const FFJob *j = ff_job(p.job_id);
  const FFWeapon *w = ff_weapon(p.weapon_id);
  if (!rng || !j || !w || !m || !ff_level(p.level))
    return (FFHit){0};
  p = ff_effective_stats(p);
  if (!skill_id) {
    i32 stat = ff_stat_power(p, w, j);
    b32 wand = cstr_equal(w->kind, "IK3_WAND");
    return ff_generic(p, m, j, false, (wand ? 1 : 2) * w->min_power + stat, (wand ? 1 : 2) * w->max_power + stat, wand, rng);
  }
  const FFSkill *s = ff_skill(skill_id);
  const FFSkillRank *k = ff_rank(skill_id, rank);
  if (!s || !k || !s->refer_target || !cstr_equal(s->refer_target, "RT_ATTACK") || k->power_min < 0)
    return (FFHit){0};
  i32 stat = cstr_equal(s->stat, "DST_INT") ? p.intelligence : cstr_equal(s->stat, "DST_DEX") ? p.dexterity : p.strength;
  i32 ref = (i32)((s->refer_value / 10.f) * stat + rank * (stat / 50.f));
  FFHit h = {.hit = true, .chance = 100};
  h.low = ((w->min_power + 5 * (k->power_min + w->add_skill_min) + ref - 20) * (16 + rank)) / 13;
  h.high = ((w->max_power + 5 * (k->power_max + w->add_skill_max) + ref - 20) * (16 + rank)) / 13;
  h.power = h.low + (i32)ff_draw(rng, FF_ROLL_POWER, (u32)MAX(1, h.high - h.low + 1));
  b32 magic = cstr_equal(s->family, "KT_MAGIC");
  h.defense = magic ? 0 : (i32)(m->armor / 7.f + 1);
  i32 net = magic ? ff_magic_damage(h.power, 0, 0, 0, 1.1f) : MAX(0, h.power - h.defense);
  f32 factor = k->projectile_count_raw > 0 ? 1.f / k->projectile_count_raw : 1;
  if (skill_id == 196 && (i32)ff_draw(rng, FF_ROLL_PROC, 100) < k->chance_pct)
    factor = 4;
  if (skill_id == 194 && (i32)ff_draw(rng, FF_ROLL_PROC, 100) > k->chance_pct)
    factor = 0;
  h.damage = ff_final_damage(net, m->level - p.level, factor);
  return h;
}

FFHit ff_monster_attack(const FFMonster *m, i32 slot, FFPlayerStats p, FFRolls *rng) {
  const FFJob *j = ff_job(p.job_id);
  if (!rng || !j || !m || slot < 0 || slot > 2 || !ff_level(p.level))
    return (FFHit){0};
  const FFMonsterAttack *a = ff_virtual_attack(slot == 0 ? m->attack1_id : slot == 1 ? m->attack2_id : m->attack3_id);
  if (!a)
    return (FFHit){0};
  return ff_generic(ff_effective_stats(p), m, j, true, m->min_attack + a->min_add, m->max_attack + a->max_add, false, rng);
}

i64 ff_kill_xp(i32 player_level, i32 mob_level, i64 base_xp, i64 credit, i64 total, f32 distance_sq) {
  const FFLevel *l = ff_level(player_level);
  if (!l || base_xp <= 0 || total <= 0 || credit <= 0 || credit > total || !(distance_sq >= 0 && distance_sq < 64 * 64))
    return 0;
  i32 d = player_level - mob_level;
  i32 pct = d <= 0 ? 100 : d <= 2 ? 70 : d <= 4 ? 40 : 10;
  f64 share = (f64)base_xp * (f64)credit / (f64)total * pct / 100;
  return share >= (f64)l->kill_xp_limit ? l->kill_xp_limit : (i64)share;
}

FFProgress ff_gain_xp(FFProgress p, i64 amount, u32 job_id) {
  if (!ff_job(job_id) || !ff_level(p.level) || amount < 0)
    return p;
  i32 cap = job_id == 0 ? 15 : (i32)ff_catalog()->level_cap;
  while (p.level < cap) {
    const FFLevel *next = ff_level(p.level + 1);
    i64 needed = next->cost_to_enter - p.xp;
    if (amount < needed) {
      p.xp += amount;
      return p;
    }
    amount -= needed;
    p.xp = 0;
    p.level++;
    p.stat_points += next->gp_on_entry;
    p.skill_points += 2 + (p.level - 1) / 20;
  }
  p.xp = 0;
  return p;
}

b32 ff_in_reach(f32 distance_sq, f32 range, f32 anchor_radius, f32 victim_radius) {
  if (range < 0 || anchor_radius < 0 || victim_radius < 0)
    return false;
  f32 r = (range == 0 ? 1 : range) + .8f * (anchor_radius + victim_radius);
  return distance_sq >= 0 && distance_sq < r * r;
}

b32 ff_can_aggro(b32 active, f32 range, f32 distance_sq) {
  return active && range >= 1 && range <= 10 && distance_sq >= 0 && distance_sq < range * range;
}

b32 ff_should_return(f32 home_horizontal_sq, f32 last_hit_horizontal_sq, b32 flying) {
  return home_horizontal_sq > (flying ? 210 * 210 : 150 * 150) || last_hit_horizontal_sq > 120 * 120;
}

b32 ff_can_pickup(b32 owner_or_party, u32 elapsed_ms) {
  return owner_or_party || elapsed_ms >= 7000;
}

void ff_roll_loot_table(const FFMonster *m, i32 player_level, const FFDrop *rows, u32 count, u32 gold_index, FFRolls *rng, FFEmitAward emit,
                        void *context) {
  if (!m || !rng || !emit || !ff_level(player_level))
    return;
  i32 d = player_level - m->level;
  i32 gate = d <= 1 ? 100 : d == 2 ? 80 : d <= 4 ? 60 : d <= 7 ? 30 : 10;
  if ((i32)ff_draw(rng, FF_ROLL_LOOT_GATE, 100) >= gate)
    return;
  i32 counted = 0;
  for (u32 i = 0; i <= count; i++) {
    if (m->max_items > 0 && counted >= m->max_items)
      break;
    if (i == gold_index) {
      ff_draw(rng, FF_ROLL_DROP, ff_catalog()->drop_roll_scale);
      i32 gold = ff_interval(rng, FF_ROLL_GOLD, m->gold_min, m->gold_max);
      gold = gold * (d <= 2 ? 100 : d <= 4 ? 80 : d <= 7 ? 65 : 50) / 100;
      if (gold > 0)
        emit(context, (FFAward){.quantity = gold});
    }
    if (i == count)
      break;
    const FFDrop *row = &rows[i];
    if (row->monster_id != m->id)
      continue;
    if ((u32)(f32)ff_draw(rng, FF_ROLL_DROP, ff_catalog()->drop_roll_scale) >= row->numerator)
      continue;
    i32 quantity = 1 + (i32)ff_draw(rng, FF_ROLL_COUNT, (u32)MAX(1, row->count_arg));
    if (row->count_arg != -1)
      counted++;
    emit(context, (FFAward){row->item_id, quantity, row->upgrade});
  }
}

void ff_roll_loot(const FFMonster *m, i32 player_level, FFRolls *rng, FFEmitAward emit, void *context) {
  const FFData *c = ff_catalog();
  ff_roll_loot_table(m, player_level, c->drops, c->drop_count, 0, rng, emit, context);
}
