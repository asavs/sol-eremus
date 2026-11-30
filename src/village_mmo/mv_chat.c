// Chat and GM commands: each a rate-limited reliable RPC to the server, which checks it and answers with RPCs to the players it reaches

#define MV_SAY_RANGE (40.0f * MV_YD)
#define MV_YELL_RANGE (300.0f * MV_YD)
#define MV_GENERAL_GAP (2u * MV_TICK_HZ)
#define MV_GM_COPPER_MAX 100000000u // the most copper one .money adds
#define MV_GM_FLOOR_MAX 40.0f       // the highest floor .tp stands on, metres over the ground

// the server's chat and GM state: each connection's next General and Trade tick, the GMs' verified player ids, the counters
typedef struct MvChat {
  u32 general_next[MV_MAX_CONNECTIONS];
  u32 trade_next[MV_MAX_CONNECTIONS];
  String *gms;
  u32 gm_count;
  u32 yelled, refused, gm_denied; // lines sent to everyone or a yell's range, lines refused for their channel gap, GM commands dropped
} MvChat;
ECS_COMPONENT_TYPEDEF(MvChat);

hz_global const char *const mv_gm_verbs[MV_GM_COUNT] = {"", "help", "level", "class", "tp", "money", "xp", "power"};

// main lane, server init: the GMs from `--gm <player_id>[,...]`; none without it
hz_internal void mv_chat_gms_parse(MvChat *c, const char *list, Allocator *a) {
  if (!list || !list[0])
    return;
  String all = cstr_to_str(list);
  u32 n = 1;
  for (u32 i = 0; i < all.len; i++)
    n += all.value[i] == ',';
  c->gms = ALLOC_ARRAY(a, String, n);
  for (u32 i = 0, start = 0; i <= all.len; i++) {
    if (i < all.len && all.value[i] != ',')
      continue;
    if (i > start)
      c->gms[c->gm_count++] = str_from_cstr_with_len_alloc(all.value + start, i - start, a);
    start = i + 1u;
  }
  log_info("gm: % player ids hold GM commands", fmt_u32(c->gm_count));
}

// the line's text bytes, up to the first zero
hz_internal String mv_words_str(const u32 *words, u32 first) {
  const char *s = (const char *)words + first;
  u32 len = 0;
  while (first + len < MV_LINE_WORDS * 4u && s[len])
    len++;
  return (String){.value = (char *)s, .len = len};
}

hz_internal void mv_heard_set(MvChatHeard *h, String name, String text) {
  mem_cpy(h->name, name.value, MIN(name.len, sizeof(h->name) - 1u));
  mem_cpy(h->text, text.value, MIN(text.len, sizeof(h->text) - 1u));
}

// a GM command as typed, for the log
hz_internal String mv_gm_text(Allocator *a, const MvGmCommand *c) {
  const char *verb = c->verb && c->verb < MV_GM_COUNT ? mv_gm_verbs[c->verb] : "?";
  if (c->verb == MV_GM_TP)
    return str_format(a, ".% % % %", fmt_cstr(verb), fmt_f32_p(c->x, 2), fmt_f32_p(c->z, 2), fmt_f32_p(c->y, 2));
  if (c->verb == MV_GM_HELP)
    return str_format(a, ".%", fmt_cstr(verb));
  return str_format(a, ".% %", fmt_cstr(verb), fmt_u32(c->value));
}

hz_internal void mv_unit_restat(MvUnit *u) {
  u->hp_max = mv_class_hp(u->class_id, u->level);
  u->hp = u->hp_max;
  u->power_max = mv_class_power_max(u->class_id, u->level);
  u->power = u->class_id == MV_MAGE ? u->power_max : 0;
}

// server: one GM command on `avatar`; false (with the reason in *reply) when its arguments are out of range
hz_internal b32 mv_gm_run(EcsWorld *w, EcsEntity avatar, const MvGmCommand *c, const MvTerrain *terrain, Allocator *a, String *reply) {
  MvUnit *u = ecs_component_get_mut(w, avatar, MvUnit);
  MvBody *b = ecs_component_get_mut(w, avatar, MvBody);
  CharacterNet *m = ecs_component_get_mut(w, avatar, CharacterNet);
  MvPurse *p = ecs_component_get_mut(w, avatar, MvPurse);
  if (u && u->weapon_id && c->verb != MV_GM_TP && c->verb != MV_GM_HELP) {
    *reply = STR_FROM_CSTR("Template stat commands are disabled in Flaris.");
    return false;
  }
  if (!u || !b || !m || !p) {
    *reply = STR_FROM_CSTR("No avatar.");
    return false;
  }
  switch (c->verb) {
  case MV_GM_HELP:
    *reply = STR_FROM_CSTR("GM commands: .level 1-10, .class warrior|mage, .tp x z [floor], .money copper, .xp amount, .power amount, .help");
    return true;
  case MV_GM_LEVEL:
    if (c->value < 1u || c->value > 10u)
      break;
    u->level = c->value;
    mv_unit_restat(u);
    *reply = str_format(a, "Level set to %.", fmt_u32(u->level));
    return true;
  case MV_GM_CLASS:
    if (c->value >= MV_CLASS_COUNT)
      break;
    u->class_id = c->value;
    mv_unit_restat(u);
    *reply = str_format(a, "Class set to %.", fmt_cstr(u->class_id == MV_MAGE ? "mage" : "warrior"));
    return true;
  case MV_GM_TP: {
    if (m_absf(c->x) > MV_PLAY_HALF || m_absf(c->z) > MV_PLAY_HALF || c->y < 0.0f || c->y > MV_GM_FLOOR_MAX)
      break;
    f32 ground = mv_terrain_y(terrain, c->x, c->z);
    mv_body_place(b, m, (v3){c->x, m_maxf(ground, c->y > 0.0f ? c->y : ground) + 0.05f, c->z}, m->yaw);
    *reply = str_format(a, "Teleported to % %.", fmt_f32_p(b->pos.x, 1), fmt_f32_p(b->pos.z, 1));
    return true;
  }
  case MV_GM_MONEY:
    if (c->value == 0u || c->value > MV_GM_COPPER_MAX || p->copper > UINT32_MAX - c->value)
      break;
    p->copper += c->value;
    *reply = str_format(a, "Added % copper.", fmt_u32(c->value));
    return true;
  case MV_GM_XP:
    if (u->level >= 10u)
      break;
    p->xp = m_imin((i32)MIN(c->value, (u32)INT32_MAX), (i32)mv_xp_to_next[u->level - 1u] - 1);
    *reply = str_format(a, "Experience set to %.", fmt_u32(p->xp));
    return true;
  case MV_GM_POWER:
    u->power = m_imin((i32)MIN(c->value, (u32)INT32_MAX), u->power_max);
    *reply = str_format(a, "Power set to %.", fmt_i32(u->power));
    return true;
  default:
    break;
  }
  *reply = STR_FROM_CSTR("Out of range. Type .help for the commands.");
  return false;
}

// whether a connection may run GM commands: its verified player is on the list; in development an offline host's own player too
hz_internal b32 mv_gm_allowed(const MvChat *c, const Netcode *net, u32 conn, String *player) {
  NetcodeIdentity id = {0};
  b32 verified = net && netcode_connection_identity(net, conn, &id);
  *player = verified ? id.player : STR_FROM_CSTR("no identity");
  for (u32 k = 0; verified && k < c->gm_count; k++)
    if (str_equal(c->gms[k], id.player))
      return true;
#ifdef HZ_DEVELOPMENT
  if (!verified && net && conn == netcode_host_connection(net))
    return true;
#endif
  return false;
}

// server: each GM command received; an unauthorized one is dropped and logged, an authorized one runs, is logged and answered to its sender alone
ecs_system(mv_gm, EcsIn(MvGmCommand), EcsIn(NetRpcReceived), EcsResIn(NetSimTime), EcsResIn(MvPlayers), EcsResIn(MvSide), EcsResIn(MultiplayerNet),
           EcsResInOut(MvChat), EcsExternInOut(MvUnit), EcsExternInOut(MvBody), EcsExternInOut(CharacterNet), EcsExternInOut(MvPurse)) {
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  const MvPlayers *pl = ecs_sys_get_resource(MvPlayers);
  const MvSide *side = ecs_sys_get_resource(MvSide);
  const Netcode *net = ecs_sys_get_resource(MultiplayerNet)->net;
  MvChat *c = ecs_sys_get_resource_mut(MvChat);
  Allocator ta = tctx_temp_allocator(NULL);
  for (i32 i = 0; i < it->count; i++) {
    MvGmCommand run = *ecs_sys_get_component(MvGmCommand, i);
    u32 conn = ecs_sys_get_component(NetRpcReceived, i)->connection;
    String player, text = mv_gm_text(&ta, &run);
    if (!mv_gm_allowed(c, net, conn, &player)) {
      c->gm_denied++;
      log_warn("gm: connection % (%) is not a GM: % dropped at tick %", fmt_u32(conn), fmt_str(player), fmt_str(text), fmt_u32(tick));
      continue;
    }
    i32 who = mv_player_of_conn(pl, conn);
    String reply = STR_FROM_CSTR("No avatar.");
    if (who >= 0)
      mv_gm_run(it->world, pl->e[who], &run, side->terrain, &ta, &reply);
    log_info("gm: % (connection %) % at tick %: %", fmt_str(player), fmt_u32(conn), fmt_str(text), fmt_u32(tick), fmt_str(reply));
    MvChatHeard h = {.kind = MV_CHAT_SYSTEM};
    mv_heard_set(&h, (String){0}, reply);
    if (side->srv)
      netcode_server_rpc(side->srv, conn, &MvChatHeard_net_desc, &h);
  }
}

// a line's text as the server keeps it: at most the line's bytes, cut at a zero, control bytes made spaces
hz_internal String mv_chat_clean(MvChatSend *m) {
  u32 len = MIN(m->len, MV_LINE_WORDS * 4u - 1u);
  char *s = (char *)m->text;
  for (u32 i = 0; i < len; i++) {
    if (!s[i]) {
      len = i;
      break;
    }
    if ((u8)s[i] < 32u || (u8)s[i] == 127u)
      s[i] = ' ';
  }
  return (String){.value = s, .len = len};
}

// the whisper's receiver: the longest player name the line starts with, then a space; a name two players share reaches neither
hz_internal i32 mv_whisper_to(EcsWorld *w, const MvPlayers *pl, String all, u32 *name_len, u32 *err) {
  u32 best = 0;
  i32 to = -1;
  b32 shared = false;
  for (u32 k = 0; k < pl->count; k++) {
    String n = multiplayer_name(w, pl->e[k]);
    if (!n.len || n.len < best || n.len + 1u >= all.len || all.value[n.len] != ' ' || mem_cmp(all.value, n.value, n.len) != 0)
      continue;
    shared = n.len == best;
    best = n.len;
    to = (i32)k;
  }
  *name_len = best;
  *err = to < 0 ? MV_ERR_NO_PLAYER : shared ? MV_ERR_NAME_SHARED : MV_ERR_NONE;
  return *err ? -1 : to;
}

// server: each line received, checked (kind, length, channel gap) and sent to the players in its range
ecs_system(mv_chat, EcsIn(MvChatSend), EcsIn(NetRpcReceived), EcsResIn(NetSimTime), EcsResIn(MvPlayers), EcsResIn(MvSide), EcsResInOut(MvChat),
           EcsExternInOut(MvCaster), EcsExternIn(MultiplayerName)) {
  u32 tick = net_sim_tick(ecs_sys_get_resource(NetSimTime), it->step);
  const MvPlayers *pl = ecs_sys_get_resource(MvPlayers);
  NetcodeServer *srv = ecs_sys_get_resource(MvSide)->srv;
  MvChat *c = ecs_sys_get_resource_mut(MvChat);
  EcsWorld *w = it->world;
  for (i32 i = 0; i < it->count; i++) {
    MvChatSend m = *ecs_sys_get_component(MvChatSend, i);
    u32 kind = m.kind;
    u32 conn = ecs_sys_get_component(NetRpcReceived, i)->connection;
    i32 who = mv_player_of_conn(pl, conn);
    if (who < 0 || kind < MV_CHAT_SAY || kind > MV_CHAT_TRADE || !srv)
      continue;
    MvCaster *cs = ecs_component_get_mut(w, pl->e[who], MvCaster);
    String text = mv_chat_clean(&m);
    if (text.len == 0u && kind != MV_CHAT_EMOTE)
      continue;
    MvChatHeard h = {.speaker = pl->e[who], .kind = kind};
    if (kind == MV_CHAT_WHISPER) {
      u32 name_len, err;
      i32 to = mv_whisper_to(w, pl, text, &name_len, &err);
      if (to < 0) {
        mv_error(cs, err);
        continue;
      }
      mv_heard_set(&h, multiplayer_name(w, pl->e[who]), (String){.value = text.value + name_len + 1u, .len = text.len - name_len - 1u});
      netcode_server_rpc(srv, pl->conn[to], &MvChatHeard_net_desc, &h);
      continue;
    }
    mv_heard_set(&h, multiplayer_name(w, pl->e[who]), text);
    if (kind == MV_CHAT_GENERAL || kind == MV_CHAT_TRADE) {
      u32 *next = kind == MV_CHAT_GENERAL ? &c->general_next[conn] : &c->trade_next[conn];
      if (*next && net_tick_since(tick, *next) < 0) {
        c->refused++;
        mv_error(cs, MV_ERR_CHAT_BUSY);
        continue;
      }
      *next = tick + MV_GENERAL_GAP;
      netcode_server_rpc(srv, UINT32_MAX, &MvChatHeard_net_desc, &h);
      c->yelled++;
      continue;
    }
    f32 range = kind == MV_CHAT_YELL ? MV_YELL_RANGE : MV_SAY_RANGE;
    for (u32 k = 0; k < pl->count; k++)
      if (mv_flat_dist(pl->pos[k], pl->pos[who]) <= range)
        netcode_server_rpc(srv, pl->conn[k], &MvChatHeard_net_desc, &h);
    c->yelled += kind == MV_CHAT_YELL;
  }
}
