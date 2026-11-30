// Vendors, the bag, food and drink, emotes and the inn's rest: every one a counted press the shared tick applies, on both worlds

#define MV_VENDOR_RANGE (5.0f * MV_YD)
// the quests: a giver, the families that count, how many, and the reward
typedef struct MvQuestRow {
  u8 giver, fam_a, fam_b, need, min_level;
  u32 xp, copper;
  const char *title, *text, *goal, *thanks;
} MvQuestRow;
hz_global const MvQuestRow mv_quests[MV_QUEST_COUNT] = {
    {1, MV_FAM_PUP, MV_FAM_MANGY, 8, 1, 250, 35, "Wolves Across the Border",
     "The wolves of the north wood grow bold. They take sheep from the fold and they have started to watch the road. Thin their numbers, and Hearthvale will remember it.",
     "Wolves slain", "Well done. The road is safer tonight for what you did out there."},
    {12, MV_FAM_TUSKER, MV_FAM_TUSKER, 5, 2, 320, 60, "The Tusker Menace",
     "Hear this! The tuskers of the north fields have torn up three gardens this week alone! The farmers will pay good coin to whoever drives them off!",
     "Tuskers slain", "Hah! The farmers will sing your name tonight. Here, they sent this along."},
};

// experience into the purse; the bar fills levels up to 10: the levels gained
hz_internal u32 mv_xp_add(MvUnit *u, MvPurse *purse, u32 gain) {
  u32 n = 0;
  purse->xp += gain;
  while (u->level < 10u && purse->xp >= mv_xp_to_next[u->level - 1u]) {
    purse->xp -= mv_xp_to_next[u->level - 1u];
    u->level++;
    u->hp_max = mv_class_hp(u->class_id, u->level);
    u->hp = u->hp_max;
    u->power_max = mv_class_power_max(u->class_id, u->level);
    if (u->class_id == MV_MAGE)
      u->power = u->power_max;
    n++;
  }
  if (u->level >= 10u)
    purse->xp = 0;
  return n;
}

// a kill of a family counts toward every taken quest that wants it
hz_internal void mv_quest_credit(MvPurse *purse, u32 family) {
  for (u32 q = 0; q < MV_QUEST_COUNT; q++) {
    const MvQuestRow *r = &mv_quests[q];
    if (purse->quest_state[q] == MV_QUEST_TAKEN && (family == r->fam_a || family == r->fam_b) && purse->quest_kills[q] < r->need)
      if (++purse->quest_kills[q] >= r->need)
        purse->quest_state[q] = MV_QUEST_MET;
  }
}

// taking or handing in quest `q` at NPC `npc`
hz_internal u32 mv_quest_apply(MvPurse *purse, MvUnit *u, u32 npc, u32 op, u32 q) {
  if (q >= MV_QUEST_COUNT || mv_quests[q].giver != npc)
    return MV_ERR_INVALID;
  const MvQuestRow *r = &mv_quests[q];
  if (op == MV_TRADE_QUEST_ACCEPT) {
    if (purse->quest_state[q] != MV_QUEST_NONE || u->level < r->min_level)
      return MV_ERR_INVALID;
    purse->quest_state[q] = MV_QUEST_TAKEN;
    purse->quest_kills[q] = 0;
    return 0;
  }
  if (purse->quest_state[q] != MV_QUEST_MET)
    return MV_ERR_INVALID;
  purse->quest_state[q] = MV_QUEST_DONE;
  purse->copper += r->copper;
  mv_xp_add(u, purse, r->xp);
  return 0;
}

#define MV_RANGE_GRACE_TICKS 45u // a walking NPC is in range when it was within the last 0.75 s: the client saw it an interpolation delay and a round trip ago

// the closest a walking NPC came to `at` over the grace window up to `tick`
hz_internal f32 mv_npc_reach_dist(const MvTerrain *t, const MvMobPath *np, u32 tick, v3 at) {
  f32 best = 1.0e9f;
  for (u32 k = 0; k <= MV_RANGE_GRACE_TICKS && k <= tick; k += 3u)
    best = m_minf(best, mv_flat_dist(at, mv_path_pos(t, np, tick - k)));
  return best;
}
#define MV_EAT_SECONDS 18u
#define MV_FOOD_HP 61
#define MV_DRINK_MANA 151
#define MV_REST_TICKS 600u // rested experience accrues every 10 s inside the inn


hz_global const char *const mv_emote_names[MV_EMOTE_COUNT] = {"wave", "bow", "cheer", "clap", "laugh", "cry", "kiss", "flex", "salute", "point",
                                                             "rude", "roar", "chicken", "yes", "no", "talk", "dance", "sit", "sleep", "kneel"};

// "You wave." forms: what the player sees of their own emote
hz_global const char *const mv_emote_you[MV_EMOTE_COUNT] = {"wave", "bow", "cheer", "clap", "laugh", "cry", "blow a kiss", "flex", "salute", "point",
                                                           "make a rude gesture", "roar", "cluck like a chicken", "nod yes", "shake your head", "talk",
                                                           "dance", "sit down", "fall asleep", "kneel"};

// 0 when the bag took the stack, else false
hz_internal b32 mv_bag_add_ok(MvPurse *bag, u32 item, u32 n) {
  u32 limit = MV_STACK_MAX;
  if (item >= MV_ITEM_COUNT) {
    const FFItem *row = ff_item(item);
    const FFWeapon *weapon = ff_weapon(item);
    if (!row && !weapon)
      return false;
    limit = (u32)m_imin(255, row ? row->stack_limit : weapon->stack_limit);
  }
  if (!n || n > limit)
    return false;
  for (u32 s = 0; s < MV_BAG_SLOTS; s++)
    if (bag->item[s] == item && bag->count[s] + n <= limit) {
      bag->count[s] = (u8)(bag->count[s] + n);
      return true;
    }
  for (u32 s = 0; s < MV_BAG_SLOTS; s++)
    if (!bag->item[s]) {
      bag->item[s] = (u16)item;
      bag->count[s] = (u8)n;
      return true;
    }
  return false;
}

hz_internal void mv_bag_take_one(MvPurse *bag, u32 slot) {
  if (--bag->count[slot] == 0u)
    bag->item[slot] = 0;
}

hz_internal void mv_buyback_push(MvPurse *p, u32 item) {
  for (u32 k = MV_BUYBACK_SLOTS - 1u; k > 0u; k--) {
    p->bb_item[k] = p->bb_item[k - 1u];
    p->bb_count[k] = p->bb_count[k - 1u];
  }
  p->bb_item[0] = (u16)item;
  p->bb_count[0] = 1;
}

// one transaction after the checks of 4.8; the MvError, or 0 when it happened
hz_internal u32 mv_trade_apply(MvPurse *p, u32 vendor, u32 op, u32 arg) {
  if (op == MV_TRADE_BUY) {
    if (vendor == 255u || arg >= mv_vendors[vendor].count)
      return MV_ERR_INVALID;
    u32 item = mv_vendor_items[mv_vendors[vendor].first + arg];
    if (p->copper < mv_items[item].buy)
      return MV_ERR_MONEY;
    if (!mv_bag_add_ok(p, item, 1u))
      return MV_ERR_BAG_FULL;
    p->copper -= mv_items[item].buy;
    return MV_ERR_NONE;
  }
  if (op == MV_TRADE_SELL) {
    if (arg >= MV_BAG_SLOTS || !p->item[arg])
      return MV_ERR_INVALID;
    u32 item = p->item[arg];
    p->copper += mv_items[item].sell;
    mv_bag_take_one(p, arg);
    mv_buyback_push(p, item);
    return MV_ERR_NONE;
  }
  if (op == MV_TRADE_BUYBACK) {
    if (arg >= MV_BUYBACK_SLOTS || !p->bb_item[arg])
      return MV_ERR_INVALID;
    u32 item = p->bb_item[arg];
    if (p->copper < mv_items[item].sell)
      return MV_ERR_MONEY;
    if (!mv_bag_add_ok(p, item, 1u))
      return MV_ERR_BAG_FULL;
    p->copper -= mv_items[item].sell;
    for (u32 k = arg; k + 1u < MV_BUYBACK_SLOTS; k++) {
      p->bb_item[k] = p->bb_item[k + 1u];
      p->bb_count[k] = p->bb_count[k + 1u];
    }
    p->bb_item[MV_BUYBACK_SLOTS - 1u] = 0;
    p->bb_count[MV_BUYBACK_SLOTS - 1u] = 0;
    return MV_ERR_NONE;
  }
  return MV_ERR_INVALID;
}

force_inline u32 mv_state_of(const MvBody *b) { return (b->flags >> MV_BODY_STATE_SHIFT) & 7u; }

force_inline void mv_state_set(MvBody *b, u32 state) {
  b->flags = (b->flags & ~(7u << MV_BODY_STATE_SHIFT)) | (state << MV_BODY_STATE_SHIFT);
}

// the inn's box (centre 36.12 7.41 2.74, size 33.8 x 27.4): the rest area
force_inline b32 mv_in_inn(v3 p) { return p.x > 19.22f && p.x < 53.02f && p.z > -10.96f && p.z < 16.44f && p.y < 12.0f; }

// one avatar's tick of the social rules, from the same input on both worlds
hz_internal void mv_avatar_social(EcsWorld *w, const MvSide *side, u32 tick, const MvInput *in, MvUnit *u, MvCaster *cs, MvBody *b, MvPurse *purse) {
  b32 moving = (b->flags & MV_BODY_MOVING) != 0u || !(b->flags & MV_BODY_GROUNDED);
  if (moving) {
    mv_state_set(b, MV_STATE_NONE);
    cs->eat_kind = 0;
  }
  if ((u->flags & MV_UNIT_COMBAT) || (u->flags & MV_UNIT_DEAD)) {
    cs->eat_kind = 0;
    if (mv_state_of(b) != MV_STATE_NONE)
      mv_state_set(b, MV_STATE_NONE);
  }
  if (in->emote.count && !(u->flags & MV_UNIT_DEAD) && in->emote_id < MV_EMOTE_COUNT) {
    if (in->emote_id >= MV_EMOTE_DANCE) {
      u32 st = in->emote_id - MV_EMOTE_DANCE + 1u;
      if (!moving && !(u->flags & MV_UNIT_COMBAT))
        mv_state_set(b, mv_state_of(b) == st ? MV_STATE_NONE : st);    } else {
      u32 seq = ((b->flags >> MV_BODY_EMOTE_SEQ_SHIFT) + 1u) & 0xffu;
      b->flags = (b->flags & ~(0xffu << MV_BODY_EMOTE_SEQ_SHIFT) & ~(0x3fu << MV_BODY_EMOTE_ID_SHIFT)) | (seq << MV_BODY_EMOTE_SEQ_SHIFT) |
                 (in->emote_id << MV_BODY_EMOTE_ID_SHIFT);
    }
  }
  if (side->flyff)
    return;
  if (in->use.count) {
    u32 slot = in->use_slot;
    u32 item = slot < MV_BAG_SLOTS ? purse->item[slot] : 0u;
    u32 kind = item ? mv_items[item].kind : 0u;
    if (kind == 0u || cs->eat_kind || moving)
      mv_error(cs, kind == 0u ? MV_ERR_INVALID : MV_ERR_INTERRUPTED);
    else if (u->flags & MV_UNIT_COMBAT)
      mv_error(cs, MV_ERR_COMBAT);
    else {
      mv_bag_take_one(purse, slot);
      cs->eat_kind = kind;
      cs->eat_start = tick;
      mv_state_set(b, MV_STATE_SIT);
    }
  }
  if (cs->eat_kind) {
    u32 since = (u32)net_tick_since(tick, cs->eat_start);
    if (since % MV_TICK_HZ == 0u && since > 0u && since <= MV_EAT_SECONDS * MV_TICK_HZ) {
      u32 i = since / MV_TICK_HZ;
      i32 total = cs->eat_kind == 1u ? MV_FOOD_HP : MV_DRINK_MANA;
      i32 give = total * (i32)i / (i32)MV_EAT_SECONDS - total * (i32)(i - 1u) / (i32)MV_EAT_SECONDS;
      if (cs->eat_kind == 1u)
        u->hp = m_imin(u->hp_max, u->hp + give);
      else
        u->power = m_imin(u->power_max, u->power + give);
      if (i == MV_EAT_SECONDS)
        cs->eat_kind = 0;
    }
  }
  if (mv_in_inn(b->pos) && tick % MV_REST_TICKS == 0u && u->level < 10u) {
    u32 need = mv_xp_to_next[u->level - 1u];
    purse->rested = m_imin((i32)(need * 3u / 2u), (i32)(purse->rested + need * 5u / 600u));
  }
  if (in->trade.count) {
    const MvNpcUnit *nu = in->target ? ecs_component_get(w, in->target, MvNpcUnit) : NULL;
    const MvMobPath *np = nu ? ecs_component_get(w, in->target, MvMobPath) : NULL;
    for (u32 n = 0; n < in->trade.count; n++) {
      u32 err;
      if (!nu || !np)
        err = MV_ERR_INVALID;
      else if (mv_npc_reach_dist(side->terrain, np, tick, b->pos) > MV_VENDOR_RANGE)
        err = MV_ERR_RANGE;
      else if (u->flags & MV_UNIT_DEAD)
        err = MV_ERR_DEAD;
      else if (in->trade_op == MV_TRADE_QUEST_ACCEPT || in->trade_op == MV_TRADE_QUEST_DONE)
        err = mv_quest_apply(purse, u, nu->id % MV_NPC_COUNT, in->trade_op, in->trade_arg);
      else
        err = mv_trade_apply(purse, mv_npcs[nu->id % MV_NPC_COUNT].vendor, in->trade_op, in->trade_arg);
      if (err)
        mv_error(cs, err);
    }
  }
}

// both worlds; a client only for the avatar it predicts, from the tick its prediction starts
ecs_system(mv_social, EcsIn(MvInput), EcsInOut(MvUnit), EcsInOut(MvCaster), EcsInOut(MvBody), EcsInOut(MvPurse), EcsResIn(NetSimTime), EcsResIn(MvSide),
           EcsExternIn(MvMobPath), EcsExternIn(MvNpcUnit)) {
  const MvSide *side = ecs_sys_get_resource(MvSide);
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  for (i32 i = 0; i < it->count; i++) {
    if (!mv_runs_avatar(side, it->world, it->entities[i], tick))
      continue;
    mv_avatar_social(it->world, side, tick, ecs_sys_get_component(MvInput, i), ecs_sys_get_component_mut(MvUnit, i), ecs_sys_get_component_mut(MvCaster, i),
                     ecs_sys_get_component_mut(MvBody, i), ecs_sys_get_component_mut(MvPurse, i));
  }
}
