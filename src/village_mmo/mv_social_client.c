// The client's side of chat, emotes and trading: typing, sending lines and GM commands as RPCs, the log, the bubbles, the vendor window's clicks

#define MV_BUBBLE_SECONDS 5.0f

// the tabs a chat entry shows on: bit 0 General, bit 1 Trade; the client's own notes show on both
hz_internal u32 mv_chat_tabs_of(u32 kind) { return kind == MV_CHAT_TRADE ? 2u : kind == 0u ? 3u : 1u; }

hz_internal void mv_chat_add(MvApp *a, f32 now, u32 kind, String text) {
  u32 tabs = mv_chat_tabs_of(kind);
  a->chat_unread |= tabs & ~(1u << a->chat_tab);
  if (a->chat_scroll && (tabs & (1u << a->chat_tab)))
    a->chat_scroll++; // a reader scrolled back keeps the lines they are reading
  MvChatEntry *e = &a->chat[a->chat_head++ % MV_CHAT_LINES];
  e->born = now;
  e->kind = kind;
  e->len = text.len > 119u ? 119u : text.len;
  mem_cpy(e->text, text.value, e->len);
}

hz_internal void mv_chat_send(MvApp *a, u32 kind, String bytes) {
  if (!a->net)
    return;
  MvChatSend m = {.kind = kind, .len = MIN(bytes.len, MV_LINE_WORDS * 4u - 1u)};
  mem_cpy(m.text, bytes.value, m.len);
  netcode_rpc(a->net, NETCODE_TO_SERVER, MvChatSend, &m);
}

// the first word of a line and the rest, split at the first space
hz_internal b32 mv_split_word(String s, String *first, String *rest) {
  u32 i = 0;
  while (i < s.len && s.value[i] != ' ')
    i++;
  *first = (String){.value = s.value, .len = i};
  while (i < s.len && s.value[i] == ' ')
    i++;
  *rest = (String){.value = s.value + i, .len = s.len - i};
  return first->len > 0u;
}

// a whole word as a number; false when it is not one
hz_internal b32 mv_word_number(String w, f64 *out) {
  if (w.len == 0u)
    return false;
  for (u32 i = 0; i < w.len; i++) {
    char ch = w.value[i];
    if (!((ch >= '0' && ch <= '9') || ch == '.' || (ch == '-' && i == 0u)))
      return false;
  }
  return str_to_f64(w, out);
}

// a `.` command: its verb and arguments become one MvGmCommand to the server, which runs it only for a GM and answers in the log
hz_internal void mv_gm_line(MvApp *a, f32 now, String line) {
  String verb, rest, w;
  mv_split_word((String){.value = line.value + 1, .len = line.len - 1u}, &verb, &rest);
  MvGmCommand c = {0};
  for (u32 k = 1; k < MV_GM_COUNT; k++)
    if (str_equal(verb, cstr_to_str(mv_gm_verbs[k])))
      c.verb = k;
  b32 ok = c.verb != 0u;
  u32 n = 0;
  f64 arg0 = 0.0, arg1 = 0.0, arg2 = 0.0;
  if (c.verb == MV_GM_CLASS) {
    mv_split_word(rest, &w, &rest);
    ok = str_equal(w, STR_FROM_CSTR("warrior")) || str_equal(w, STR_FROM_CSTR("mage"));
    c.value = str_equal(w, STR_FROM_CSTR("mage")) ? MV_MAGE : MV_WARRIOR;
  } else {
    while (ok && n < 3u && mv_split_word(rest, &w, &rest))
      ok = mv_word_number(w, n == 0u ? &arg0 : n == 1u ? &arg1 : &arg2), n++;
  }
  ok = ok && rest.len == 0u;
  if (c.verb == MV_GM_TP) {
    ok = ok && (n == 2u || n == 3u);
    c.x = (f32)arg0, c.z = (f32)arg1, c.y = (f32)arg2;
  } else if (c.verb == MV_GM_HELP) {
    ok = ok && n == 0u;
  } else if (c.verb != MV_GM_CLASS) {
    ok = ok && n == 1u && arg0 >= 0.0 && arg0 <= (f64)UINT32_MAX && arg0 == (f64)(u64)arg0;
    c.value = ok ? (u32)arg0 : 0u;
  }
  if (!ok) {
    mv_chat_add(a, now, 0, STR_FROM_CSTR(".level 1-10, .class warrior|mage, .tp x z [floor], .money copper, .xp amount, .power amount, .help"));
    return;
  }
  if (a->net)
    netcode_rpc(a->net, NETCODE_TO_SERVER, MvGmCommand, &c);
}

// a typed line: plain text is /say on the General tab and /2 on the Trade tab; /s /y /w /1 /2 /trade /e and the emote names are commands, `.` lines GM commands
hz_internal void mv_chat_line(MvApp *a, f32 now, String line) {
  if (line.len == 0u)
    return;
  if (line.value[0] == '.') {
    mv_gm_line(a, now, line);
    return;
  }
  if (line.value[0] != '/') {
    mv_chat_send(a, a->chat_tab == 1u ? MV_CHAT_TRADE : MV_CHAT_SAY, line);
    return;
  }
  String cmd, rest;
  mv_split_word((String){.value = line.value + 1, .len = line.len - 1u}, &cmd, &rest);
  Allocator ta = tctx_temp_allocator(NULL);
  if (str_equal(cmd, STR_FROM_CSTR("s")) || str_equal(cmd, STR_FROM_CSTR("say")))
    mv_chat_send(a, MV_CHAT_SAY, rest);
  else if (str_equal(cmd, STR_FROM_CSTR("y")) || str_equal(cmd, STR_FROM_CSTR("yell")))
    mv_chat_send(a, MV_CHAT_YELL, rest);
  else if (str_equal(cmd, STR_FROM_CSTR("1")) || str_equal(cmd, STR_FROM_CSTR("general")))
    mv_chat_send(a, MV_CHAT_GENERAL, rest);
  else if (str_equal(cmd, STR_FROM_CSTR("2")) || str_equal(cmd, STR_FROM_CSTR("trade")))
    mv_chat_send(a, MV_CHAT_TRADE, rest);
  else if (str_equal(cmd, STR_FROM_CSTR("e")) || str_equal(cmd, STR_FROM_CSTR("emote")))
    mv_chat_send(a, MV_CHAT_EMOTE, rest);
  else if (str_equal(cmd, STR_FROM_CSTR("help")))
    a->window = MV_WIN_HELP;
  else if (str_equal(cmd, STR_FROM_CSTR("w")) || str_equal(cmd, STR_FROM_CSTR("whisper"))) {
    String name, text;
    mv_split_word(rest, &name, &text);
    if (name.len == 0u || text.len == 0u) {
      mv_chat_add(a, now, 0, STR_FROM_CSTR("Usage: /w name message"));
      return;
    }
    mv_chat_send(a, MV_CHAT_WHISPER, rest); // the server finds the name: it may hold spaces
  } else {
    for (u32 k = 0; k < MV_EMOTE_COUNT; k++)
      if (str_equal(cmd, cstr_to_str(mv_emote_names[k]))) {
        a->cmd.emote = 1u + k;
        mv_chat_add(a, now, MV_CHAT_EMOTE, str_format(&ta, "You %.", fmt_cstr(mv_emote_you[k])));
        return;
      }
    mv_chat_add(a, now, 0, str_format(&ta, "Unknown command: /%", fmt_str(cmd)));
  }
}

// the chat line takes the keys: the text field focuses next frame (and raises a phone's keyboard)
hz_internal void mv_chat_open(MvApp *a) {
  a->typing = true;
  a->chat_focus = true;
  a->chat_scroll = 0;
}

// Enter opens the line; the line's text field owns it from there: edits, sends on Enter, Escape drops it, raises a phone's keyboard (mv_hud)
hz_internal void mv_chat_typing(MvApp *a, const InputSystem *in) {
  if (!a->typing && in->buttons[KEY_ENTER].pressed_this_frame)
    mv_chat_open(a);
}

// main lane: the lines the server sent this frame become log entries; a say or yell also a bubble over its speaker
hz_internal void mv_chat_collect(MvApp *a, f32 now) {
  Allocator ta = tctx_temp_allocator(NULL);
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvChatHeard), EcsWith(NetRpcReceived)), it) {
    const MvChatHeard *lines = ecs_iter_get_component(&it, MvChatHeard, 0);
    for (i32 k = 0; k < it.count; k++) {
      const MvChatHeard *l = &lines[k];
      String nm = mv_name_str((const MvName *)l->name), tx = mv_words_str(l->text, 0u);
      if (l->kind == MV_CHAT_SAY)
        mv_chat_add(a, now, l->kind, str_format(&ta, "[%] says: %", fmt_str(nm), fmt_str(tx)));
      else if (l->kind == MV_CHAT_EMOTE)
        mv_chat_add(a, now, l->kind, str_format(&ta, "% %", fmt_str(nm), fmt_str(tx)));
      else if (l->kind == MV_CHAT_YELL)
        mv_chat_add(a, now, l->kind, str_format(&ta, "[%] yells: %", fmt_str(nm), fmt_str(tx)));
      else if (l->kind == MV_CHAT_GENERAL)
        mv_chat_add(a, now, l->kind, str_format(&ta, "[1. General] [%]: %", fmt_str(nm), fmt_str(tx)));
      else if (l->kind == MV_CHAT_TRADE)
        mv_chat_add(a, now, l->kind, str_format(&ta, "[2. Trade] [%]: %", fmt_str(nm), fmt_str(tx)));
      else if (l->kind == MV_CHAT_WHISPER)
        mv_chat_add(a, now, l->kind, str_format(&ta, "[%] whispers: %", fmt_str(nm), fmt_str(tx)));
      else if (l->kind == MV_CHAT_SYSTEM)
        mv_chat_add(a, now, 0, tx);
      const MvChatEntry *e = &a->chat[(a->chat_head - 1u) % MV_CHAT_LINES];
      if ((l->kind == MV_CHAT_SAY || l->kind == MV_CHAT_YELL) && l->speaker && tx.len)
        a->bubbles[a->bubble_head++ % MV_BUBBLES] = (MvBubble){.speaker = l->speaker, .born = now, .yell = l->kind == MV_CHAT_YELL, .entry = a->chat_head - 1u,
                                                               .text_at = MIN(nm.len + (l->kind == MV_CHAT_YELL ? 10u : 9u), e->len)}; // after "[name] says: " or "[name] yells: "
    }
  }
}

// main lane: the speech bubble over a speaker while its say or yell is fresh
hz_internal void mv_bubbles(MvApp *a, const Camera *cam, f32 cw, f32 ch, f32 now) {
  u32 n = 0;
  for (u32 k = 0; k < MV_BUBBLES; k++) {
    const MvBubble *l = &a->bubbles[k];
    {
      f32 age = now - l->born;
      if (!l->speaker || age > MV_BUBBLE_SECONDS || age < 0.0f || a->chat_head - l->entry > MV_CHAT_LINES || !ecs_entity_is_alive(a->world, l->speaker))
        continue;
      v3 p;
      if (!mv_unit_pos(a, l->speaker, &p))
        continue;
      v2 s;
      v3 anchor = v3_add(p, (v3){0.0f, 2.35f, 0.0f});
      if (!mv_project(cam, anchor, cw, ch, &s) || !mv_world_seen(a, cam, anchor))
        continue;
      n++;
      ui_element({.id = ui_idi("MvBubble", n),
                  .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP},
                               .offset = {s.x, s.y}},
                  .layout = {.sizing = {.width = ui_sizing_fit(0, 220)}, .padding = {.left = 8, .right = 8, .top = 5, .bottom = 5}},
                  .background_color = {250, 246, 232, 235},
                  .corner_radius = ui_corner_radius(7),
                  .border = {.color = {60, 50, 30, 255}, .width = ui_border_all(1)}}) {
        const MvChatEntry *e = &a->chat[l->entry % MV_CHAT_LINES];
        ui_text(mv_text((String){.value = (char *)e->text + l->text_at, .len = e->len - l->text_at}),
                ui_text_config({.fontSize = 14, .textColor = l->yell ? (HzUIColor){170, 30, 20, 255} : (HzUIColor){30, 26, 20, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
      }
    }
  }
}

