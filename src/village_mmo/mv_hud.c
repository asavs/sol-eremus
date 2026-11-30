// The game's screen: unit frames, cast bar, action bar, experience, combat text, name plates and loot

typedef struct MvHudView {
  b32 has_own;
  MvUnit unit;
  MvCaster caster;
  MvPurse purse;
  v3 pos;
  u32 tick;
} MvHudView;

// a filled bar: `frac` of `w` in `fill` over a dark track, with the label centred
// one line of a name plate: an outline and a soft drop shadow carry it over any scenery
hz_internal void mv_plate_line(String s, u16 size, HzUIColor color) {
  ui_text(mv_text(s), ui_text_config({.fontSize = size, .textColor = color, .wrapMode = UI_TEXT_WRAP_NONE, .weight = UI_FONT_SEMIBOLD,
                                      .outlineColor = {10, 8, 6, 235}, .outlineWidth = 1,
                                      .shadows = {{.color = {0, 0, 0, 170}, .offset_x = 0.0f, .offset_y = 1.5f, .blur = 3.0f}}}));
}

hz_internal void mv_bar(Allocator *ta, u32 id, f32 w, f32 h, f32 frac, HzUIColor fill, String label) {
  ui_element({.id = ui_idi("MvBar", id),
              .layout = {.sizing = {.width = ui_sizing_fixed(w), .height = ui_sizing_fixed(h)},
                         .child_alignment = {.x = UI_ALIGN_X_LEFT, .y = UI_ALIGN_Y_CENTER}},
              .background_color = {12, 11, 10, 235},
              .corner_radius = ui_corner_radius(h * 0.5f),
              .border = {.color = {122, 96, 48, 255}, .width = ui_border_all(1)}}) {
    // the fill is lit from above: a bright top, the colour, a dark foot
    HzUIColor top = {(u8)m_minf((f32)fill.r * 1.35f + 30.0f, 255.0f), (u8)m_minf((f32)fill.g * 1.35f + 30.0f, 255.0f), (u8)m_minf((f32)fill.b * 1.35f + 30.0f, 255.0f), fill.a};
    HzUIColor foot = {(u8)((f32)fill.r * 0.55f), (u8)((f32)fill.g * 0.55f), (u8)((f32)fill.b * 0.55f), fill.a};
    ui_element({.id = ui_idi("MvBarFill", id),
                .layout = {.sizing = {.width = ui_sizing_fixed(w * m_saturatef(frac)), .height = ui_sizing_fixed(h)}},
                .gradient = ui_gradient(.kind = UI_GRADIENT_LINEAR, .angle = 180.0f, ui_stops({0.0f, top}, {0.45f, fill}, {1.0f, foot})),
                .corner_radius = ui_corner_radius(h * 0.5f)}) {}
    if (label.len)
      ui_element({.id = ui_idi("MvBarText", id),
                  .floating = {.attach_to = UI_ATTACH_TO_PARENT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_CENTER_CENTER}}}) {
        mv_line(label, 12, (HzUIColor){245, 245, 245, 255});
      }
  }
  UNUSED(ta);
}

hz_internal HzUIColor mv_power_color(u32 class_id) {
  return class_id == MV_WARRIOR ? (HzUIColor){38, 62, 196, 255} : (HzUIColor){40, 80, 210, 255}; // the targets paint both the warrior's and the mage's bar blue
}

hz_internal void mv_unit_frame(MvApp *a, Allocator *ta, u32 id, f32 x, f32 y, String name, u32 level, i32 hp, i32 hp_max, i32 power, i32 power_max,
                               u32 class_id, b32 show_power, GpuTexture portrait, HzUIColor name_color, f32 cw) {
  f32 ring = 0.047f * cw, bw = 0.087f * cw;
  HzUIColor disc = {30, 34, 44, 255};
  ui_element({.id = ui_idi("MvFrame", id),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x, y}},
              .layout = {.layout_direction = UI_LEFT_TO_RIGHT, .child_gap = 2, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
    ui_element({.id = ui_idi("MvPortrait", id),
                .layout = {.sizing = {.width = ui_sizing_fixed(ring), .height = ui_sizing_fixed(ring)}}}) {
      ui_element({.id = ui_idi("MvPortraitDisc", id),
                  .floating = {.attach_to = UI_ATTACH_TO_PARENT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_CENTER_CENTER}},
                  .layout = {.sizing = {.width = ui_sizing_fixed(ring * 0.78f), .height = ui_sizing_fixed(ring * 0.78f)}},
                  .background_color = disc,
                  .corner_radius = ui_corner_radius(ring * 0.39f)}) {
        if (handle_is_valid(HANDLE_CAST(HzHandle, portrait)))
          ui_element({.id = ui_idi("MvPortraitFace", id),
                      .layout = {.sizing = {.width = ui_sizing_grow(0), .height = ui_sizing_grow(0)}},
                      .background_color = {255, 255, 255, 255}, // an image's tint
                      .image = {.texture = portrait}, // the body's own head, drawn from it (mv_portrait.c)
                      .corner_radius = ui_corner_radius(ring * 0.39f)}) {}
      }
      ui_element({.id = ui_idi("MvPortraitRing", id),
                  .floating = {.attach_to = UI_ATTACH_TO_PARENT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_CENTER_CENTER}},
                  .layout = {.sizing = {.width = ui_sizing_fixed(ring), .height = ui_sizing_fixed(ring)}},
                  .image = {.texture = mv_hud_tex(a->hud_art, MVH_RING_PORTRAIT, a->ui_tex.ring)}}) {}
      ui_element({.id = ui_idi("MvLevel", id),
                  .floating = {.attach_to = UI_ATTACH_TO_PARENT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_LEFT_TOP},
                               .offset = {ring * 0.135f, ring * 0.835f}}}) { // in the ring's painted badge socket
        mv_plate_line(str_format(ta, "%", fmt_u32(level)), 14, (HzUIColor){255, 214, 70, 255});
      }
    }
    ui_element({.id = ui_idi("MvFrameCol", id), .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .child_gap = 2}}) {
      mv_line(str_format(ta, "%", fmt_str(name)), 14, name_color);
      mv_bar(ta, id * 4u, bw, 14.0f, hp_max > 0 ? (f32)hp / (f32)hp_max : 1.0f, (HzUIColor){30, 190, 50, 255},
             hp_max > 0 ? str_format(ta, "% / %", fmt_i32(hp), fmt_i32(hp_max)) : (String){0}); // a friendly NPC's bar is full and unnumbered
      if (show_power)
        mv_bar(ta, id * 4u + 1u, bw, 12.0f, power_max > 0 ? (f32)power / (f32)power_max : 0.0f, mv_power_color(class_id),
               str_format(ta, "% / %", fmt_i32(power), fmt_i32(power_max)));
    }
  }
}

// the painted action bar's geometry, measured off bar_frame.png's twelve recesses: its left end through recess 3 (the abilities) joins its right end from
// recess 12 (the backpack), so every recess shown holds a working button
#define MV_BAR_W 0.46f              // of the screen width
#define MV_BAR_ASPECT (466.0f / 4000.0f)
#define MV_BAR_SLOT_Y0 0.155f       // the recesses' top and bottom, of the frame height
#define MV_BAR_SLOT_Y1 0.642f
#define MV_BAR_SLOT_W 0.0527f       // a recess, of the frame width
#define MV_BAR_GROOVE_Y0 0.775f
#define MV_BAR_GROOVE_Y1 0.891f
#define MV_BAR_ABILITY_X0 0.067f // recesses 1 to 3, of the frame width
#define MV_BAR_ABILITY_DX 0.07462f
#define MV_BAR_BAG_X 0.878f       // recess 12
#define MV_BAR_CUT_L 0.279f       // the left piece ends between recesses 3 and 4
#define MV_BAR_CUT_R 0.8686f      // the right piece starts between recesses 11 and 12

typedef struct MvBarGeom {
  f32 x, y, w, h; // the bar as drawn
  f32 fw;         // the whole painted frame's width at this scale
} MvBarGeom;

hz_internal MvBarGeom mv_bar_geom(f32 cw, f32 ch) {
  f32 fw = MV_BAR_W * cw, h = fw * MV_BAR_ASPECT, w = fw * (MV_BAR_CUT_L + 1.0f - MV_BAR_CUT_R);
  return (MvBarGeom){.x = (cw - w) * 0.5f, .y = ch - h - 0.006f * ch, .w = w, .h = h, .fw = fw};
}

// a point of the painted frame (0..1 of its width) on screen
hz_internal f32 mv_bar_x(const MvBarGeom *g, f32 u) { return g->x + (u <= MV_BAR_CUT_L ? u : u - MV_BAR_CUT_R + MV_BAR_CUT_L) * g->fw; }

hz_internal void mv_bar_piece(Clay_ElementId id, f32 x, f32 y, f32 w, f32 h, GpuTexture tex) {
  ui_element({.id = id,
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x, y}},
              .layout = {.sizing = {.width = ui_sizing_fixed(w), .height = ui_sizing_fixed(h)}},
              .image = {.texture = tex}}) {}
}

// the frame's span [u0, u1] drawn at screen x: the whole frame clipped to the span
hz_internal void mv_bar_span(Clay_ElementId id, const MvBarGeom *g, f32 x, f32 u0, f32 u1, GpuTexture tex) {
  ui_element({.id = id,
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x, g->y}},
              .layout = {.sizing = {.width = ui_sizing_fixed((u1 - u0) * g->fw), .height = ui_sizing_fixed(g->h)}},
              .clip = {.horizontal = true, .vertical = true, .child_offset = {-u0 * g->fw, 0.0f}}}) {
    ui_element({.layout = {.sizing = {.width = ui_sizing_fixed(g->fw), .height = ui_sizing_fixed(g->h)}}, .image = {.texture = tex}}) {}
  }
}

hz_internal void mv_action_bar(MvApp *a, Allocator *ta, const MvHudView *v, f32 cw, f32 ch) {
  const MvHudArt *h = a->hud_art;
  MvBarGeom g = mv_bar_geom(cw, ch);
  f32 cap = g.h * 1.55f;
  mv_bar_span(ui_idi("MvBarArt", 0), &g, g.x, 0.0f, MV_BAR_CUT_L, h->tex[MVH_BAR_FRAME]);
  mv_bar_span(ui_idi("MvBarArt", 1), &g, mv_bar_x(&g, MV_BAR_CUT_R), MV_BAR_CUT_R, 1.0f, h->tex[MVH_BAR_FRAME]);
  // the dragons face outward: the painted right-facing cap guards the right end, its mirror the left
  mv_bar_piece(ui_idi("MvBarCap", 0), g.x - cap * 0.72f, g.y + g.h - cap * 0.98f, cap, cap, h->tex[MVH_CAP_R]);
  mv_bar_piece(ui_idi("MvBarCap", 1), g.x + g.w - cap * 0.28f, g.y + g.h - cap * 0.98f, cap, cap, h->tex[MVH_CAP_L]);
  f32 sw = MV_BAR_SLOT_W * g.fw, sh = (MV_BAR_SLOT_Y1 - MV_BAR_SLOT_Y0) * g.h, sy = g.y + MV_BAR_SLOT_Y0 * g.h;
  f32 bx = mv_bar_x(&g, MV_BAR_BAG_X);
  b32 bag_hot = ui_pointer_over(ui_idi("MvBag", 0));
  ui_element({.id = ui_idi("MvBag", 0),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {bx + sw * 0.08f, sy + sh * 0.08f}},
              .layout = {.sizing = {.width = ui_sizing_fixed(sw * 0.84f), .height = ui_sizing_fixed(sh * 0.84f)}},
              .image = {.texture = h->tex[MVH_ICON_BAG]},
              .background_color = bag_hot ? (HzUIColor){255, 240, 200, 255} : (HzUIColor){255, 255, 255, 255}}) {
    if (bag_hot && a->clicked) // the backpack: a click opens it
      a->bags_open = !a->bags_open;
  }
  for (u32 s = 1; s <= 3u; s++) {
    u32 ab = mv_ability_for_slot(v->unit.class_id, s);
    const MvAbilityDef *def = &mv_abilities[ab];
    b32 locked = def->level > v->unit.level;
    u32 slot_i = mv_ability_slot(ab);
    i32 cd = net_tick_since(v->caster.cd_end[slot_i], v->tick);
    i32 gcd = def->gcd ? net_tick_since(v->caster.gcd_end, v->tick) : 0;
    f32 shade = m_saturatef((f32)m_imax(cd, gcd) / (cd > gcd ? (f32)m_imax(def->cd_ticks, 1) : (f32)MV_GCD_TICKS));
    b32 poor = v->unit.power < def->cost;
    u32 icon = v->unit.class_id == MV_MAGE ? (s == 1u ? MVH_ICON_ARCANE : s == 2u ? MVH_ICON_FIRE : MVH_ICON_SHIELD)
                                           : (s == 1u ? MVH_ICON_SWORD : s == 2u ? MVH_ICON_SHIELD : MVH_ICON_FIRE);
    ui_element({.id = ui_idi("MvSlot", s),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {mv_bar_x(&g, MV_BAR_ABILITY_X0 + (f32)(s - 1u) * MV_BAR_ABILITY_DX), sy}},
                .layout = {.sizing = {.width = ui_sizing_fixed(sw), .height = ui_sizing_fixed(sh)},
                           .child_alignment = {.x = UI_ALIGN_X_RIGHT, .y = UI_ALIGN_Y_BOTTOM}, .padding = {.right = 4, .bottom = 2}},
                .image = {.texture = h->tex[icon]},
                .background_color = locked ? (HzUIColor){90, 90, 96, 255} : poor ? (HzUIColor){150, 110, 120, 255} : (HzUIColor){255, 255, 255, 255}}) {
      mv_plate_line(locked ? str_format(ta, "L%", fmt_u32(def->level)) : str_format(ta, "%", fmt_u32(s)), 12, (HzUIColor){245, 240, 225, 255});
      if (ui_hovered() && a->clicked && !locked) // a click on the button casts it, as its key does
        a->cmd.ability = s;
      if (shade > 0.0f)
        ui_element({.id = ui_idi("MvSlotCd", s),
                    .floating = {.attach_to = UI_ATTACH_TO_PARENT,
                                 .attach_points = {.element = UI_ATTACH_POINT_LEFT_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_BOTTOM}},
                    .layout = {.sizing = {.width = ui_sizing_fixed(sw), .height = ui_sizing_fixed(sh * shade)}},
                    .background_color = {0, 0, 0, 150}}) {}
    }
  }
}

hz_internal void mv_cast_bar(Allocator *ta, const MvHudView *v, f32 cw, f32 ch) {
  if (!v->unit.cast_ability)
    return;
  const MvAbilityDef *def = &mv_abilities[v->unit.cast_ability];
  f32 total = (f32)(def->cast_ticks ? def->cast_ticks : 1u);
  f32 done = total - (f32)m_imax(net_tick_since(v->unit.cast_end, v->tick), 0);
  ui_element({.id = ui_id("MvCast"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {(cw - 0.2f * cw) * 0.5f, ch - 0.072f * ch - 0.03f * ch - 0.012f * ch}}}) {
    mv_bar(ta, 900, 0.2f * cw, 0.02f * ch,  done / total, (HzUIColor){255, 200, 30, 255}, str_format(ta, "%", fmt_cstr(def->name)));
  }
}

hz_internal void mv_xp_bar(Allocator *ta, const MvHudView *v, f32 cw, f32 ch) {
  u32 need = v->unit.level < 10u ? mv_xp_to_next[v->unit.level - 1u] : 0u;
  f32 frac = need ? (f32)v->purse.xp / (f32)need : 1.0f;
  MvBarGeom g = mv_bar_geom(cw, ch);
  f32 x0 = mv_bar_x(&g, MV_BAR_ABILITY_X0), x1 = mv_bar_x(&g, MV_BAR_BAG_X + MV_BAR_SLOT_W), gh = (MV_BAR_GROOVE_Y1 - MV_BAR_GROOVE_Y0) * g.h;
  ui_element({.id = ui_id("MvXpTrack"), // the groove's dark track and its twenty segment ticks, empty or not
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x0, g.y + MV_BAR_GROOVE_Y0 * g.h + gh * 0.15f}},
              .layout = {.sizing = {.width = ui_sizing_fixed(x1 - x0), .height = ui_sizing_fixed(gh * 0.7f)}},
              .background_color = {34, 18, 52, 235},
              .corner_radius = ui_corner_radius(gh * 0.35f)}) {}
  for (u32 k = 1; k < 20u; k++)
    ui_element({.id = ui_idi("MvXpTick", k),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT, .z_index = 2,
                             .attach_points = {.element = UI_ATTACH_POINT_CENTER_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {x0 + (x1 - x0) * (f32)k / 20.0f, g.y + MV_BAR_GROOVE_Y0 * g.h + gh * 0.15f}},
                .layout = {.sizing = {.width = ui_sizing_fixed(1.0f), .height = ui_sizing_fixed(gh * 0.7f)}},
                .background_color = {120, 96, 60, 200}}) {}
  ui_element({.id = ui_id("MvXp"), // the purple experience in the frame's groove
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x0, g.y + MV_BAR_GROOVE_Y0 * g.h + gh * 0.15f}},
              .layout = {.sizing = {.width = ui_sizing_fixed((x1 - x0) * m_saturatef(frac)), .height = ui_sizing_fixed(gh * 0.7f)}},
              .gradient = ui_gradient(.kind = UI_GRADIENT_LINEAR, .angle = 180.0f, ui_stops({0.0f, {196, 140, 255, 255}}, {0.5f, {126, 60, 210, 255}}, {1.0f, {70, 30, 130, 255}})),
              .corner_radius = ui_corner_radius(gh * 0.35f)}) {}
  UNUSED(ta);
}

// the chat panel's left column of painted buttons: the bubble opens the chat line, the menu the chat commands and emotes
typedef struct MvHudButton {
  u32 icon, window;
  const char *tip;
} MvHudButton;
hz_global const MvHudButton mv_chat_btns[2] = {{MVH_CHAT_BUBBLE, MV_WIN_NONE, "Chat (Enter)"}, {MVH_CHAT_MENU, MV_WIN_HELP, "Chat commands and emotes (H)"}};

hz_internal void mv_chat_buttons(MvApp *a, Allocator *ta, f32 cw, f32 ch) {
  const MvHudArt *h = a->hud_art;
  f32 sz = m_maxf(0.0125f * cw, 22.0f);
  for (u32 i = 0; i < ARRAY_SIZE(mv_chat_btns); i++) {
    b32 hot = ui_pointer_over(ui_idi("MvChatBtn", i));
    ui_element({.id = ui_idi("MvChatBtn", i),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {0.003f * cw, ch - 0.205f * ch - 20.0f + (f32)(i + 2u) * (sz + 5.0f)}},
                .layout = {.sizing = {.width = ui_sizing_fixed(sz), .height = ui_sizing_fixed(sz)}},
                .image = {.texture = h->tex[mv_chat_btns[i].icon]},
                .background_color = hot ? (HzUIColor){255, 240, 200, 255} : (HzUIColor){255, 255, 255, 255}}) {
      if (hot) {
        mv_button_tip(ta, ui_idi("MvChatBtnTip", i), cstr_to_str(mv_chat_btns[i].tip), true);
        if (a->clicked && mv_chat_btns[i].window)
          mv_window_toggle(a, mv_chat_btns[i].window);
        else if (a->clicked)
          mv_chat_open(a);
      }
    }
  }
}

// the micro-menu row at the bottom right: character, help, spellbook and quest log open their windows, the larger backpack the bags
hz_global const MvHudButton mv_micro_btns[5] = {{MVH_MM_CHARACTER, MV_WIN_CHARACTER, "Character (C)"}, {MVH_MM_HELP, MV_WIN_HELP, "Help (H)"},
                                                {MVH_MM_SPELLBOOK, MV_WIN_SPELLBOOK, "Spellbook (P)"}, {MVH_MM_QUEST, MV_WIN_QUESTS, "Quest Log (L)"},
                                                {MVH_MM_BAG, MV_WIN_NONE, "Backpack (B)"}};

hz_internal void mv_micro_menu(MvApp *a, Allocator *ta, f32 cw, f32 ch) {
  const MvHudArt *h = a->hud_art;
  const u32 n = ARRAY_SIZE(mv_micro_btns);
  f32 sz = m_maxf(0.0195f * cw, 30.0f), big = sz * 1.45f, gap = sz * 0.14f;
  f32 x = cw - 0.006f * cw - big - (f32)(n - 1u) * (sz + gap), y = ch - 0.012f * ch;
  for (u32 i = 0; i < n; i++) {
    const MvHudButton *m = &mv_micro_btns[i];
    b32 bag = m->window == MV_WIN_NONE, lit = bag ? a->bags_open : a->window == m->window;
    f32 s = bag ? big : sz;
    b32 hot = ui_pointer_over(ui_idi("MvMicro", i));
    ui_element({.id = ui_idi("MvMicro", i),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_LEFT_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {x, y - (bag ? 0.0f : (big - sz) * 0.3f)}},
                .layout = {.sizing = {.width = ui_sizing_fixed(s), .height = ui_sizing_fixed(s)}},
                .image = {.texture = h->tex[m->icon]},
                .background_color = hot || lit ? (HzUIColor){255, 236, 180, 255} : (HzUIColor){235, 235, 235, 255}}) {
      if (hot) {
        mv_button_tip(ta, ui_idi("MvMicroTip", i), cstr_to_str(m->tip), false);
        if (a->clicked && bag)
          a->bags_open = !a->bags_open;
        else if (a->clicked)
          mv_window_toggle(a, m->window);
      }
    }
    x += s + gap;
  }
}

// combat text rising from where it happened
hz_internal void mv_floaters(MvApp *a, const Camera *cam, f32 now, f32 cw, f32 ch, Allocator *ta) {
  for (u32 i = 0; i < MV_FLOATERS; i++) {
    const MvFloater *f = &a->floaters[i];
    f32 age = now - f->born;
    if (f->born == 0.0f || age > MV_FLOAT_LIFE)
      continue;
    v3 p = v3_add(f->pos, (v3){0.0f, 1.1f + age * 1.0f, 0.0f});
    v2 s;
    if (!mv_project(cam, p, cw, ch, &s))
      continue;
    String t = {0};
    HzUIColor c = {255, 255, 255, 255};
    u16 size = 22;
    switch (f->result) {
    case MV_RES_HIT: t = str_format(ta, "%", fmt_i32(f->amount)); break;
    case MV_RES_CRIT: t = str_format(ta, "%!", fmt_i32(f->amount)); c = (HzUIColor){255, 220, 60, 255}; size = 30; break;
    case MV_RES_MISS: t = STR_FROM_CSTR("Miss"); break;
    case MV_RES_DODGE: t = STR_FROM_CSTR("Dodge"); break;
    case MV_RES_PARRY: t = STR_FROM_CSTR("Parry"); break;
    case MV_RES_RESIST: t = STR_FROM_CSTR("Resist"); break;
    case MV_RES_XP: t = str_format(ta, "+% XP", fmt_i32(f->amount)); c = (HzUIColor){170, 130, 255, 255}; break;
    case MV_RES_LEVEL: t = str_format(ta, "Level %!", fmt_i32(f->amount)); c = (HzUIColor){255, 215, 0, 255}; size = 32; break;
    case MV_RES_LOOT:
      if (f->amount <= 0)
        continue;
      t = str_format(ta, "+% copper", fmt_i32(f->amount)); c = (HzUIColor){120, 230, 120, 255}; break;
    default: continue;
    }
    if ((f->flags & 2u) && f->result <= MV_RES_CRIT)
      c = (HzUIColor){255, 70, 60, 255};
    c.a = (u8)(255.0f * m_saturatef(2.0f * (1.0f - age / MV_FLOAT_LIFE)));
    ui_element({.id = ui_idi("MvFloat", i),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {s.x, s.y}}}) {
      mv_line(t, size, c);
    }
  }
}

// name plates over living mobs in range: red when hostile, yellow when a critter that only fights back, with a life bar, brighter when targeted
#define MV_PLATES_MAX 96u

// where a plate of this size goes: the anchor, lifted in plate heights until it clears the plates already placed; the rectangle is kept for plate clicks
hz_internal v2 mv_plate_place(MvApp *a, EcsEntity e, v2 s, f32 w, f32 h) {
  for (u32 tries = 0; tries < 8u; tries++) {
    b32 hit = false;
    for (u32 i = 0; i < a->plate_n && !hit; i++) {
      const v4 *r = &a->plate_rect[i];
      hit = s.x - 0.5f * w < r->z && s.x + 0.5f * w > r->x && s.y - h < r->w && s.y > r->y;
    }
    if (!hit)
      break;
    s.y -= h + 1.0f;
  }
  if (a->plate_n < MV_PLATES_MAX) {
    a->plate_rect[a->plate_n] = (v4){s.x - 0.5f * w, s.y - h, s.x + 0.5f * w, s.y};
    a->plate_ent[a->plate_n++] = e;
  }
  return s;
}

#define MV_PLATE_BG {0, 0, 0, 0} // the targets' plates are bare text over the world, outlined


hz_internal void mv_plates(MvApp *a, const Camera *cam, f32 cw, f32 ch, Allocator *ta, v3 me) {
  u32 n = 0;
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvMobPath), EcsIn(MvMobUnit)), it) {
    const MvMobPath *paths = ecs_iter_get_component(&it, MvMobPath, 0);
    const MvMobUnit *units = ecs_iter_get_component(&it, MvMobUnit, 1);
    for (i32 k = 0; k < it.count && n < 48u; k++) {
      const MvMobUnit *u = &units[k];
      b32 corpse = u->state >= MV_MOB_DEAD;
      if (corpse && it.entities[k] != a->target)
        continue;
      v3 p = mv_path_pos_f(a->terrain, &paths[k], a->draw_tick, a->draw_frac);
      if (mv_flat_dist(p, me) > 40.0f * MV_YD)
        continue;
      v2 s;
      v3 anchor = v3_add(p, (v3){0.0f, 1.25f * mv_families[u->family].size, 0.0f});
      if (!mv_project(cam, anchor, cw, ch, &s) || !mv_world_seen(a, cam, anchor))
        continue;
      b32 sel = it.entities[k] == a->target;
      n++;
      const char *mname = mv_families[u->family].name;
      b32 bar = !corpse && (sel || u->hp < u->hp_max);
      s = mv_plate_place(a, it.entities[k], s, 8.0f * (f32)cstr_len(mname) + 14.0f, 20.0f + (bar ? 9.0f : 0.0f));
      ui_element({.id = ui_idi("MvPlate", n),
                  .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP},
                               .offset = {s.x, s.y}},
                  .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .child_gap = 2, .child_alignment = {.x = UI_ALIGN_X_CENTER}, .padding = {.left = 5, .right = 5, .top = 1, .bottom = 2}},
                  .background_color = MV_PLATE_BG,
                  .corner_radius = ui_corner_radius(3)}) {
        b32 critter = mv_families[u->family].detect_yd <= 0.0f;
        HzUIColor ink = corpse ? (HzUIColor){160, 160, 160, 255}
                      : critter ? (sel ? (HzUIColor){255, 240, 110, 255} : (HzUIColor){235, 210, 80, 255})
                      : sel ? (HzUIColor){255, 120, 105, 255} : (HzUIColor){255, 100, 88, 255};
        mv_plate_line(str_format(ta, "%", fmt_cstr(mv_families[u->family].name)), sel ? 18 : 16, ink);
        if (!corpse && (sel || u->hp < u->hp_max))
          mv_bar(ta, 1000u + n, 54.0f, 6.0f, (f32)u->hp / (f32)u->hp_max, (HzUIColor){210, 40, 40, 255}, (String){0});
      }
    }
  }
}

// the targeted corpse's loot while it is in reach of F, over the screen centre-right; "F" takes it all
hz_internal void mv_loot_window(MvApp *a, Allocator *ta, f32 cw) {
  if (!mv_target_ok(a))
    return;
  const MvMobUnit *u = ecs_component_get(a->world, a->target, MvMobUnit);
  v3 cp;
  if (!u || !mv_mob_lootable(u) || !mv_unit_pos(a, a->target, &cp) || mv_flat_dist(cp, a->own_last) > MV_LOOT_RANGE + 1.0f)
    return;
  ui_element({.id = ui_id("MvLoot"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {cw * 0.5f + 160.0f, 220.0f}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .padding = {.left = 10, .right = 10, .top = 8, .bottom = 8}, .child_gap = 4},
              .background_color = {14, 16, 24, 235},
              .corner_radius = ui_corner_radius(4),
              .border = {.color = {200, 180, 110, 255}, .width = ui_border_all(1)}}) {
    mv_line(str_format(ta, "% - loot", fmt_cstr(mv_families[u->family].name)), 14, (HzUIColor){240, 220, 150, 255});
    for (u32 s = 0; s < MV_LOOT_SLOTS; s++)
      if (u->loot_item[s])
        mv_line(str_format(ta, "% x%", fmt_cstr(mv_items[u->loot_item[s]].name), fmt_u32(u->loot_count[s])), 13, (HzUIColor){190, 190, 190, 255});
    if (u->loot_copper)
      mv_line(str_format(ta, "% copper", fmt_u32(u->loot_copper)), 13, (HzUIColor){230, 190, 90, 255});
    mv_line(STR_FROM_CSTR("press F to take all"), 11, (HzUIColor){150, 160, 180, 255});
  }
}

// the chart in the top right corner: a bronze ring under a zone plate, the zoom buttons at its lower right
hz_internal void mv_minimap(MvApp *a, const MvHudView *v, f32 cw, f32 ch) {
  f32 size = 0.2f * ch, disc = size * 0.87f;
  f32 x0 = cw - size - 0.012f * cw, y0 = 0.025f * ch, plate_w = 0.09f * cw, plate_h = plate_w * 48.0f / 256.0f;
  ui_element({.id = ui_id("MvMiniPlate"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x0 + (size - plate_w) * 0.5f, 0.002f * ch}},
              .layout = {.sizing = {.width = ui_sizing_fixed(plate_w), .height = ui_sizing_fixed(plate_h)},
                         .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
              .image = {.texture = mv_hud_tex(a->hud_art, MVH_PLATE, a->ui_tex.plate)}}) {
    mv_line(STR_FROM_CSTR("Hearthvale"), 14, (HzUIColor){255, 209, 0, 255});
  }
  f32 zoom = (f32)(1u << (a->mini_zoom < 3u ? a->mini_zoom : 2u)), map = disc * zoom; // x1 the whole map, else the hero's surroundings (x4 is the chart's resolution)
  f32 ux = (v->pos.x + MV_PLAY_HALF) / (2.0f * MV_PLAY_HALF), uz = (v->pos.z + MV_PLAY_HALF) / (2.0f * MV_PLAY_HALF);
  f32 mx = zoom > 1.0f ? disc * 0.5f - ux * map : 0.0f, mz = zoom > 1.0f ? disc * 0.5f - uz * map : 0.0f; // the map's corner in the disc
  HzUIClipPath octagon = {.count = 8}; // edges touching the disc, corners under the ring
  for (u32 k = 0; k < 8u; k++) {
    f32 ang = M_PI * (0.125f + 0.25f * (f32)k), r = 0.5f / m_cosf(M_PI * 0.125f);
    octagon.points[k] = (HzUIClipPoint){.fraction = {0.5f + r * m_cosf(ang), 0.5f + r * m_sinf(ang)}};
  }
  ui_element({.id = ui_id("MvMini"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x0 + (size - disc) * 0.5f, y0 + (size - disc) * 0.5f}},
              .layout = {.sizing = {.width = ui_sizing_fixed(disc), .height = ui_sizing_fixed(disc)}},
              .clip_path = octagon}) {
    ui_element({.id = ui_id("MvMiniMap"),
                .floating = {.attach_to = UI_ATTACH_TO_PARENT, .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP}, .offset = {mx, mz}},
                .layout = {.sizing = {.width = ui_sizing_fixed(map), .height = ui_sizing_fixed(map)}},
                .image = {.texture = a->art->minimap}}) {}
    f32 px = mx + ux * map, pz = mz + uz * map;
    ui_element({.id = ui_id("MvMiniDot"),
                .floating = {.attach_to = UI_ATTACH_TO_PARENT,
                             .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {px, pz}},
                .layout = {.sizing = {.width = ui_sizing_fixed(9.0f), .height = ui_sizing_fixed(9.0f)}},
                .background_color = {255, 255, 255, 255},
                .corner_radius = ui_corner_radius(4.5f),
                .border = {.color = {20, 20, 20, 255}, .width = ui_border_all(1)}}) {}
  }
  ui_element({.id = ui_id("MvMiniRing"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x0, y0}},
              .layout = {.sizing = {.width = ui_sizing_fixed(size), .height = ui_sizing_fixed(size)}},
              .image = {.texture = mv_hud_tex(a->hud_art, MVH_RING_MINIMAP, a->ui_tex.mini)}}) {}
  ui_element({.id = ui_id("MvMiniNorth"), // the north letter in the ring's top notch
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {x0 + size * 0.5f, y0 + size * 0.045f}}}) {
    mv_plate_line(STR_FROM_CSTR("N"), 13, (HzUIColor){255, 214, 90, 255});
  }
  const DayNightCycle *dn = ecs_component_get(a->world, a->sun, DayNightCycle);
  if (dn) { // the world clock every player shares, under the map
    u32 mins = (u32)(dn->time_of_day * 60.0f) % (24u * 60u);
    Allocator ta = tctx_temp_allocator(NULL);
    f32 cw_plate = 0.042f * cw, ch_plate = cw_plate * 0.36f;
    ui_element({.id = ui_id("MvMiniClock"),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_CENTER_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {x0 + size * 0.5f, y0 + size * 0.97f}},
                .layout = {.sizing = {.width = ui_sizing_fixed(cw_plate), .height = ui_sizing_fixed(ch_plate)},
                           .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
                .image = {.texture = mv_hud_tex(a->hud_art, MVH_PLATE, a->ui_tex.plate)}}) {
      mv_line(str_format(&ta, "%:%%", fmt_u32(mins / 60u), fmt_u32((mins % 60u) / 10u), fmt_u32(mins % 10u)), 15, (HzUIColor){240, 232, 210, 255});
    }
  }
  for (u32 i = 0; i < 2u; i++)
    ui_element({.id = ui_idi("MvMiniZoom", i),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {x0 + size * (i ? 0.78f : 0.90f), y0 + size * (i ? 0.90f : 0.78f)}},
                .layout = {.sizing = {.width = ui_sizing_fixed(20.0f), .height = ui_sizing_fixed(20.0f)},
                           .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
                .background_color = {30, 24, 16, 240},
                .corner_radius = ui_corner_radius(10.0f),
                .border = {.color = {206, 160, 60, 255}, .width = ui_border_all(2)}}) {
      mv_line(i ? STR_FROM_CSTR("-") : STR_FROM_CSTR("+"), 14, (HzUIColor){255, 209, 0, 255});
      if (ui_hovered() && a->clicked) // + closer, - farther: x1, x2, x4
        a->mini_zoom = i ? (a->mini_zoom ? a->mini_zoom - 1u : 0u) : (a->mini_zoom < 2u ? a->mini_zoom + 1u : 2u);
    }
}

// copper as "1g 25s 3c"
hz_internal String mv_money(Allocator *ta, u32 copper) {
  u32 g = copper / 10000u, s = copper / 100u % 100u, c = copper % 100u;
  if (g)
    return str_format(ta, "%g %s %c", fmt_u32(g), fmt_u32(s), fmt_u32(c));
  if (s)
    return str_format(ta, "%s %c", fmt_u32(s), fmt_u32(c));
  return str_format(ta, "%c", fmt_u32(c));
}

#define MV_CHAT_LINE_SECONDS 60.0f // a line fades out this long after it arrived, unless the pointer is over the frame or the player types
#define MV_CHAT_BOX_SECONDS 12.0f  // the frame's backing shows this long after the last line

// the chat frame, bottom left: typed chat, emotes and the combat lines in one list, newest last, with the line being typed under them.
// Its backing shows only while typing, under the pointer or for a while after a line arrives, easing in and out
hz_internal void mv_chat_log(MvApp *a, f32 cw, f32 ch, Allocator *ta, f32 now, f32 dt) {
  f32 last = a->chat_head ? a->chat[(a->chat_head - 1u) % MV_CHAT_LINES].born : -1.0e9f;
  b32 hover = ui_pointer_over(ui_id("MvChatLog"));
  f32 want = (a->typing || hover) ? 1.0f : now - last < MV_CHAT_BOX_SECONDS ? 0.6f : 0.0f;
  a->chat_fade = m_damp(a->chat_fade, want, 6.0f, dt);
  f32 cx = 0.023f * cw, cy = ch - 0.205f * ch, tab_h = 22.0f;
  for (u32 t = 0; t < 2u; t++) { // the channel tabs over the panel: the shown one lit, the other lit brighter while it holds unread lines
    b32 on = a->chat_tab == t, unread = !on && (a->chat_unread & (1u << t));
    ui_element({.id = ui_idi("MvChatTab", t),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {cx + 8.0f + (f32)t * 84.0f, cy - tab_h}},
                .layout = {.sizing = {.width = ui_sizing_fixed(80.0f), .height = ui_sizing_fixed(tab_h)},
                           .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
                .background_color = on ? (HzUIColor){40, 30, 18, 220} : (HzUIColor){18, 15, 12, 150},
                .corner_radius = {.top_left = 4, .top_right = 4},
                .border = {.color = on ? (HzUIColor){196, 150, 64, 255} : unread ? (HzUIColor){150, 120, 60, 230} : (HzUIColor){70, 58, 40, 200}, .width = {.left = 1, .right = 1, .top = 1}}}) {
      b32 hot = ui_hovered();
      if (hot && a->clicked && !on) {
        a->chat_tab = t;
        a->chat_unread &= ~(1u << t);
        a->chat_scroll = 0;
      }
      HzUIColor col = on ? (HzUIColor){255, 209, 80, 255} : unread ? (HzUIColor){255, 236, 190, 255} : hot ? (HzUIColor){210, 200, 180, 255} : (HzUIColor){150, 140, 120, 255};
      mv_line(t ? STR_FROM_CSTR("Trade") : STR_FROM_CSTR("General"), 13, col);
    }
  }
  u32 rows = (u32)m_maxf(3.0f, m_floorf((0.15f * ch - 36.0f) / 16.0f));
  u32 avail = a->chat_head < MV_CHAT_LINES ? a->chat_head : MV_CHAT_LINES, matching = 0;
  u32 *pick = ALLOC_ARRAY_NO_ZERO(ta, u32, rows);
  for (u32 back = 0; back < avail; back++)
    matching += (mv_chat_tabs_of(a->chat[(a->chat_head - 1u - back) % MV_CHAT_LINES].kind) >> a->chat_tab) & 1u;
  a->chat_scroll = matching > rows ? (a->chat_scroll < matching - rows ? a->chat_scroll : matching - rows) : 0u;
  u32 n = 0, skip = a->chat_scroll;
  for (u32 back = 0; back < avail && n < rows; back++) { // newest first, the shown tab's lines past the scroll
    u32 at = (a->chat_head - 1u - back) % MV_CHAT_LINES;
    if (!((mv_chat_tabs_of(a->chat[at].kind) >> a->chat_tab) & 1u))
      continue;
    if (skip) {
      skip--;
      continue;
    }
    pick[n++] = at;
  }
  ui_element({.id = ui_id("MvChatLog"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {cx, cy}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM,
                         .sizing = {.width = ui_sizing_fixed(0.2f * cw), .height = ui_sizing_fixed(0.15f * ch)},
                         .child_alignment = {.y = UI_ALIGN_Y_BOTTOM},
                         .child_gap = 1,
                         .padding = {.left = 8, .right = 6, .top = 4, .bottom = 32}},
              .background_color = {14, 11, 9, (u8)(150.0f + 60.0f * a->chat_fade)},
              .corner_radius = ui_corner_radius(3),
              .clip = {.vertical = true},
              .border = {.color = {96, 78, 50, 220}, .width = ui_border_all(1)}}) {
    for (u32 k = n; k-- > 0;) {
      const MvChatEntry *e = &a->chat[pick[k]];
      f32 shown = (a->typing || hover || a->chat_scroll) ? 1.0f : m_clampf(1.0f - (now - e->born - MV_CHAT_LINE_SECONDS) / 4.0f, 0.0f, 1.0f);
      if (shown <= 0.0f)
        continue;
      HzUIColor c = {255, 255, 255, 255};
      if (e->kind >= MV_CHAT_COMBAT_BASE) {
        u32 r = e->kind - MV_CHAT_COMBAT_BASE;
        c = r == MV_RES_XP || r == MV_RES_LEVEL ? (HzUIColor){190, 150, 255, 255}
            : r == MV_RES_LOOT                  ? (HzUIColor){130, 235, 130, 255}
            : r == MV_RES_CRIT                  ? (HzUIColor){255, 225, 90, 255}
                                                : (HzUIColor){235, 235, 235, 255};
      } else if (e->kind == MV_CHAT_YELL) c = (HzUIColor){255, 80, 80, 255};
      else if (e->kind == MV_CHAT_WHISPER) c = (HzUIColor){255, 128, 255, 255};
      else if (e->kind == MV_CHAT_EMOTE) c = (HzUIColor){255, 150, 80, 255};
      else if (e->kind == MV_CHAT_GENERAL) c = (HzUIColor){255, 192, 192, 255};
      else if (e->kind == MV_CHAT_TRADE) c = (HzUIColor){255, 192, 140, 255};
      else if (e->kind == 0u) c = (HzUIColor){255, 255, 0, 255};
      c.a = (u8)(255.0f * shown);
      mv_line((String){.value = (char *)e->text, .len = e->len}, 13, c);
    }
    if (a->chat_scroll)
      mv_line(str_format(ta, "-- % newer below (wheel down) --", fmt_u32(a->chat_scroll)), 12, (HzUIColor){170, 160, 130, 255});
  }
  ui_element({.id = ui_id("MvChatInput"), // drawn after the log it sits inside, so the pointer over it is the input's
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {cx + 6.0f, cy + 0.15f * ch - 28.0f}},
              .layout = {.sizing = {.width = ui_sizing_fixed(0.2f * cw - 12.0f), .height = ui_sizing_fixed(24.0f)},
                         .child_alignment = {.y = UI_ALIGN_Y_CENTER},
                         .padding = {.left = 8, .right = 4}},
              .background_color = {6, 6, 6, 190},
              .corner_radius = ui_corner_radius(3),
              .border = {.color = a->typing ? (HzUIColor){196, 150, 64, 255} : (HzUIColor){80, 66, 44, 220}, .width = ui_border_all(1)}}) {
    if (!a->typing && ui_hovered() && a->clicked)
      mv_chat_open(a); // a click on the line focuses it, as Enter does
    HzUIString held = ui_text_editor_get_text(&a->chat_edit);
    String typed = {.value = (char *)held.chars, .len = (u32)held.length};
    b32 command = typed.len && typed.value[0] == '/';
    String channel = command ? STR_FROM_CSTR("") : a->chat_tab == 1u ? STR_FROM_CSTR("[2. Trade]: ") : STR_FROM_CSTR("Say: ");
    HzUIColor ink = a->chat_tab == 1u && !command ? (HzUIColor){255, 192, 140, 255} : (HzUIColor){255, 255, 255, 255};
    if (a->typing) {
      if (channel.len)
        mv_line(channel, 13, ink);
      const InputSystem *in = ecs_resource_get(a->world, InputSystem);
      b32 opening = a->chat_focus && !in->buttons[KEY_ENTER].pressed_this_frame; // the Enter that opened the line would submit the field it focuses: focus next frame
      if (opening)
        a->chat_focus = false;
      u32 edit_id = ui_id("MvChatEdit").id;
      ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0), .height = ui_sizing_fixed(22.0f)}}}) {
        WUITextFieldResult r = wui_text_field_body(a->ui, in, dt, &a->chat_edit, edit_id,
                                                   &(WUITextFieldDesc){.font_size = 13.0f,
                                                                       .height = 22.0f,
                                                                       .pad = 0.0f,
                                                                       .bg = {0, 0, 0, 0},
                                                                       .border = {0, 0, 0, 0},
                                                                       .text_color = ink,
                                                                       .caret_color = ink,
                                                                       .selection_color = {196, 150, 64, 120},
                                                                       .return_key = OS_RETURN_SEND,
                                                                       .autocorrect = true,
                                                                       .request_focus = opening});
        // an empty send just closes the line
        if (r.submitted && !opening) {
          HzUIString t = ui_text_editor_get_text(&a->chat_edit);
          if (t.length > 0)
            mv_chat_line(a, now, (String){.value = (char *)t.chars, .len = (u32)t.length});
          ui_text_editor_set_text(&a->chat_edit, "", 0);
          a->typing = false;
        } else if (!opening && !a->chat_focus && !ui_text_editor_is_active(&a->chat_edit, edit_id)) {
          // the field let go: Escape drops the line; a click on the chat frame (a tab) keeps it; elsewhere, or the phone's keyboard closing, leaves it for the next Enter
          if (in->buttons[KEY_ESCAPE].pressed_this_frame) {
            ui_text_editor_set_text(&a->chat_edit, "", 0);
            a->typing = false;
          } else if (mv_pointer_on_chat()) {
            a->chat_focus = true;
          } else {
            a->typing = false;
          }
        }
      }
    } else if (typed.len)
      mv_line(str_format(ta, "%%", fmt_str(channel), fmt_str(typed)), 13, (HzUIColor){160, 154, 140, 255});
    else
      mv_line(a->chat_tab == 1u ? STR_FROM_CSTR("Press Enter to trade...") : STR_FROM_CSTR("Type a message..."), 13, (HzUIColor){140, 134, 120, 255});
  }
}

#define MV_VENDOR_PAGE MV_BUYBACK_SLOTS // stock lines a merchant page holds, as many as the buy back list

// how many of an item the purse holds across its bag slots
hz_internal i32 mv_purse_count(const MvPurse *p, u32 item) {
  i32 n = 0;
  for (u32 k = 0; k < MV_BAG_SLOTS; k++)
    n += p->item[k] == item ? (i32)p->count[k] : 0;
  return n;
}

// each item the purse gained or lost since the last frame of trading, as a chat line
hz_internal void mv_vendor_feedback(MvApp *a, Allocator *ta, const MvPurse *cur, f32 now) {
  const MvPurse *was = &a->vendor_seen;
  for (u32 s = 0; s < MV_BAG_SLOTS * 2u; s++) {
    u32 item = s < MV_BAG_SLOTS ? cur->item[s] : was->item[s - MV_BAG_SLOTS];
    b32 first = item != 0u; // an item stacked in several slots, or in both purses, is counted once
    for (u32 k = 0; k < s && first; k++)
      first = (k < MV_BAG_SLOTS ? cur->item[k] : was->item[k - MV_BAG_SLOTS]) != item;
    if (!first)
      continue;
    i32 had = mv_purse_count(was, item), has = mv_purse_count(cur, item);
    String many = has - had > 1 || had - has > 1 ? str_format(ta, " x%", fmt_i32(has > had ? has - had : had - has)) : STR_FROM_CSTR("");
    if (has > had)
      mv_chat_add(a, now, 0, str_format(ta, "You receive item: %%.", fmt_cstr(mv_items[item].name), fmt_str(many)));
    else if (has < had)
      mv_chat_add(a, now, 0, str_format(ta, "You sold %% for %.", fmt_cstr(mv_items[item].name), fmt_str(many), fmt_str(mv_money(ta, mv_items[item].sell * (u32)(had - has)))));
  }
  a->vendor_seen = *cur;
}

// the vendor's rows: a page of its stock or the buy-back slots; the hovered row's item and price come back for the tooltip
hz_internal void mv_vendor_list(MvApp *a, Allocator *ta, const MvVendorRow *vr, const MvPurse *purse, u32 *hot_item, u32 *hot_price) {
  ui_element({.layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_grow(0), .height = ui_sizing_fixed(21.0f * (f32)MV_VENDOR_PAGE)}, .child_gap = 2}}) { // a fixed list keeps the pager in place
    if (a->vendor_tab == 0u) {
      u32 from = a->vendor_page * MV_VENDOR_PAGE, to = from + MV_VENDOR_PAGE < vr->count ? from + MV_VENDOR_PAGE : vr->count;
      for (u32 i = from; i < to; i++) {
        u32 item = mv_vendor_items[vr->first + i];
        b32 can = purse->copper >= mv_items[item].buy;
        ui_element({.id = ui_idi("MvBuy", i), .layout = {.sizing = {.width = ui_sizing_grow(0)}, .padding = {.left = 4, .right = 4, .top = 1, .bottom = 1}, .child_alignment = {.y = UI_ALIGN_Y_CENTER}, .child_gap = 8},
                    .background_color = ui_hovered() ? (HzUIColor){46, 40, 30, 255} : (HzUIColor){0, 0, 0, 0}}) {
          b32 hot = ui_hovered();
          mv_line(str_format(ta, "%", fmt_cstr(mv_items[item].name)), 13, hot ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){200, 205, 215, 255});
          ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
          mv_line(mv_money(ta, mv_items[item].buy), 13, can ? (HzUIColor){255, 215, 120, 255} : (HzUIColor){255, 90, 80, 255});
          if (hot) {
            *hot_item = item, *hot_price = mv_items[item].buy;
            if (a->clicked || a->rclicked) { // either button buys one
              a->cmd.trade_op = MV_TRADE_BUY;
              a->cmd.trade_arg = i;
            }
          }
        }
      }
    } else {
      b32 any_bb = false;
      for (u32 k = 0; k < MV_BUYBACK_SLOTS; k++) {
        u32 item = purse->bb_item[k];
        if (!item)
          continue;
        any_bb = true;
        ui_element({.id = ui_idi("MvBack", k), .layout = {.sizing = {.width = ui_sizing_grow(0)}, .padding = {.left = 4, .right = 4, .top = 1, .bottom = 1}, .child_gap = 8},
                    .background_color = ui_hovered() ? (HzUIColor){46, 40, 30, 255} : (HzUIColor){0, 0, 0, 0}}) {
          b32 hot = ui_hovered();
          mv_line(str_format(ta, "%", fmt_cstr(mv_items[item].name)), 13, hot ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){190, 190, 190, 255});
          ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
          mv_line(mv_money(ta, mv_items[item].sell), 13, purse->copper >= mv_items[item].sell ? (HzUIColor){255, 215, 120, 255} : (HzUIColor){255, 90, 80, 255});
          if (hot) {
            *hot_item = item, *hot_price = mv_items[item].sell;
            if (a->clicked || a->rclicked) {
              a->cmd.trade_op = MV_TRADE_BUYBACK;
              a->cmd.trade_arg = k;
            }
          }
        }
      }
      if (!any_bb)
        mv_line(STR_FROM_CSTR("Nothing sold yet."), 12, (HzUIColor){150, 150, 160, 255});
    }
  }
}

// the hovered item's tooltip, floating beside the vendor window
hz_internal void mv_vendor_tip(Allocator *ta, u32 hot_item, u32 hot_price) {
  ui_element({.id = ui_id("MvVendorTip"),
              .floating = {.attach_to = UI_ATTACH_TO_PARENT, .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_RIGHT_TOP}, .offset = {6.0f, 0.0f}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(260.0f)}, .padding = {.left = 8, .right = 8, .top = 6, .bottom = 6}, .child_gap = 2},
              .background_color = {10, 12, 20, 245},
              .corner_radius = ui_corner_radius(4),
              .border = {.color = {120, 120, 140, 255}, .width = ui_border_all(1)}}) {
    mv_line(str_format(ta, "%", fmt_cstr(mv_items[hot_item].name)), 13, (HzUIColor){255, 255, 255, 255});
    if (mv_items[hot_item].kind)
      ui_text(mv_text(mv_item_use_text(ta, hot_item)), ui_text_config({.fontSize = 12, .textColor = (HzUIColor){30, 255, 0, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
    mv_line(str_format(ta, "Price: %", fmt_str(mv_money(ta, hot_price))), 12, (HzUIColor){255, 215, 120, 255});
    mv_line(str_format(ta, "Sells for: %", fmt_str(mv_money(ta, mv_items[hot_item].sell))), 12, (HzUIColor){200, 200, 200, 255});
  }
}

// the merchant window of the target NPC, where the gossip stood: its stock a page at a time, or what was sold to buy back; the bags open beside it to sell from
hz_internal void mv_vendor_window(MvApp *a, Allocator *ta, f32 cw, f32 ch, f32 now) {
  const MvPurse *purse = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvPurse) : NULL;
  if (a->vendor_open != a->vendor_was_open) { // opening shows the first page and the bags; closing shuts the bags it opened
    a->vendor_was_open = a->vendor_open;
    if (a->vendor_open) {
      a->vendor_page = a->vendor_tab = 0;
      a->bags_auto = !a->bags_open;
      a->bags_open = true;
      if (purse)
        a->vendor_seen = *purse;
    } else {
      a->bags_open = a->bags_auto ? false : a->bags_open;
      a->bags_auto = false;
    }
  }
  if (!a->vendor_open || !a->target || !purse)
    return;
  const MvNpcUnit *nu = ecs_component_get(a->world, a->target, MvNpcUnit);
  if (!nu)
    return;
  const MvNpcRow *npc = &mv_npcs[nu->id % MV_NPC_COUNT];
  if (npc->vendor == 255u)
    return;
  mv_vendor_feedback(a, ta, purse, now);
  const MvVendorRow *vr = &mv_vendors[npc->vendor];
  u32 pages = vr->count ? (vr->count + MV_VENDOR_PAGE - 1u) / MV_VENDOR_PAGE : 1u;
  a->vendor_page = a->vendor_page < pages ? a->vendor_page : pages - 1u;
  u32 hot_item = 0, hot_price = 0;
  ui_element({.id = ui_id("MvVendor"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {0.05f * cw, 0.14f * ch}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(340.0f)}, .padding = {.left = 10, .right = 10, .top = 8, .bottom = 8}, .child_gap = 2},
              .background_color = {14, 16, 24, 240},
              .corner_radius = ui_corner_radius(4),
              .border = {.color = {200, 180, 110, 255}, .width = ui_border_all(1)}}) {
    ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
      mv_line(str_format(ta, "% - %", fmt_cstr(npc->name), fmt_cstr(npc->title)), 15, (HzUIColor){240, 220, 150, 255});
      ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
      ui_element({.id = ui_id("MvVendorClose"), .layout = {.padding = {.left = 6, .right = 6}}}) {
        b32 hot = ui_hovered();
        mv_line(STR_FROM_CSTR("X"), 14, hot ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){200, 170, 120, 255});
        if (hot && a->clicked)
          mv_gossip_close(a);
      }
    }
    mv_line(str_format(ta, "You have %", fmt_str(mv_money(ta, purse->copper))), 13, (HzUIColor){255, 215, 120, 255});
    ui_element({.layout = {.child_gap = 4, .padding = {.top = 4, .bottom = 4}}}) {
      for (u32 t = 0; t < 2u; t++)
        ui_element({.id = ui_idi("MvVendorTab", t), .layout = {.padding = {.left = 10, .right = 10, .top = 3, .bottom = 3}},
                    .background_color = a->vendor_tab == t ? (HzUIColor){60, 46, 24, 255} : (HzUIColor){24, 22, 20, 230},
                    .border = {.color = a->vendor_tab == t ? (HzUIColor){196, 150, 64, 255} : (HzUIColor){80, 66, 44, 220}, .width = ui_border_all(1)}}) {
          b32 hot = ui_hovered();
          mv_line(t ? STR_FROM_CSTR("Buy back") : STR_FROM_CSTR("Merchant"), 13, a->vendor_tab == t ? (HzUIColor){255, 209, 80, 255} : hot ? (HzUIColor){230, 220, 200, 255} : (HzUIColor){160, 150, 130, 255});
          if (hot && a->clicked)
            a->vendor_tab = t;
        }
    }
    mv_vendor_list(a, ta, vr, purse, &hot_item, &hot_price);
    if (a->vendor_tab == 0u && pages > 1u)
      ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_alignment = {.y = UI_ALIGN_Y_CENTER}, .padding = {.top = 4}}}) {
        for (u32 d = 0; d < 2u; d++) {
          b32 live = d ? a->vendor_page + 1u < pages : a->vendor_page > 0u;
          if (d)
            mv_line(str_format(ta, "  Page % of %  ", fmt_u32(a->vendor_page + 1u), fmt_u32(pages)), 12, (HzUIColor){180, 170, 150, 255});
          ui_element({.id = ui_idi("MvVendorPage", d), .layout = {.padding = {.left = 8, .right = 8, .top = 2, .bottom = 2}},
                      .background_color = live ? (HzUIColor){40, 32, 20, 255} : (HzUIColor){20, 18, 16, 200},
                      .border = {.color = {120, 100, 62, 255}, .width = ui_border_all(1)}}) {
            b32 hot = live && ui_hovered();
            mv_line(d ? STR_FROM_CSTR("Next >") : STR_FROM_CSTR("< Prev"), 12, !live ? (HzUIColor){90, 84, 74, 255} : hot ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){230, 200, 140, 255});
            if (hot && a->clicked)
              a->vendor_page = d ? a->vendor_page + 1u : a->vendor_page - 1u;
          }
        }
      }
    mv_line(STR_FROM_CSTR("Right-click an item in your bags to sell it."), 12, (HzUIColor){150, 160, 180, 255});
    if (hot_item)
      mv_vendor_tip(ta, hot_item, hot_price);
  }
}

// the mark over a quest giver: 1 a quest to take (!), 2 one to hand in (?), 0 none
hz_internal u32 mv_quest_mark(MvApp *a, u32 npc) {
  const MvPurse *purse = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvPurse) : NULL;
  const MvUnit *own = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvUnit) : NULL;
  u32 mark = 0;
  for (u32 q = 0; q < MV_QUEST_COUNT && purse && own; q++) {
    if (mv_quests[q].giver != npc)
      continue;
    if (purse->quest_state[q] == MV_QUEST_MET)
      return 2u;
    if (purse->quest_state[q] == MV_QUEST_NONE && own->level >= mv_quests[q].min_level)
      mark = 1u;
  }
  return mark;
}

// the quests taken, under the minimap, and a chat line for each step: taken, a kill, its goal met, handed in
hz_internal void mv_quest_tracker(MvApp *a, Allocator *ta, f32 cw, f32 ch, f32 now) {
  const MvPurse *purse = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvPurse) : NULL;
  if (!purse)
    return;
  for (u32 q = 0; q < MV_QUEST_COUNT; q++) {
    const MvQuestRow *qr = &mv_quests[q];
    u8 st = purse->quest_state[q], k = purse->quest_kills[q];
    if (st != a->quest_seen_state[q] || k != a->quest_seen_kills[q]) {
      if (st == MV_QUEST_TAKEN && a->quest_seen_state[q] == MV_QUEST_NONE)
        mv_chat_add(a, now, 0, str_format(ta, "Quest accepted: %", fmt_cstr(qr->title)));
      if ((st == MV_QUEST_TAKEN || st == MV_QUEST_MET) && k != a->quest_seen_kills[q] && k)
        mv_chat_add(a, now, 0, str_format(ta, "%: %/%", fmt_cstr(qr->goal), fmt_u32(k), fmt_u32(qr->need)));
      if (st == MV_QUEST_MET && a->quest_seen_state[q] != MV_QUEST_MET)
        mv_chat_add(a, now, 0, str_format(ta, "% (Complete)", fmt_cstr(qr->title)));
      if (st == MV_QUEST_DONE && a->quest_seen_state[q] != MV_QUEST_DONE)
        mv_chat_add(a, now, 0, str_format(ta, "% completed. Experience gained: %. Received %.", fmt_cstr(qr->title), fmt_u32(qr->xp), fmt_str(mv_money(ta, qr->copper))));
      a->quest_seen_state[q] = st;
      a->quest_seen_kills[q] = k;
    }
  }
  u32 shown = 0, first = MV_QUEST_COUNT; // nothing taken: the first quest open to the player's level is the campaign's breadcrumb
  const MvUnit *me = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvUnit) : NULL;
  for (u32 q = 0; q < MV_QUEST_COUNT; q++) {
    u8 st = purse->quest_state[q];
    shown += st == MV_QUEST_TAKEN || st == MV_QUEST_MET;
    if (first == MV_QUEST_COUNT && st == MV_QUEST_NONE && (!me || me->level >= mv_quests[q].min_level))
      first = q;
  }
  f32 w = m_maxf(0.135f * cw, 210.0f), bar_h = 22.0f;
  ui_element({.id = ui_id("MvQuests"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_RIGHT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {cw - 0.012f * cw, ch * 0.275f}},
              .layout = {.sizing = {.width = ui_sizing_fixed(w)}, .layout_direction = UI_TOP_TO_BOTTOM, .child_gap = 6}}) {
    for (u32 hb = 0; hb < 2u; hb++) // the tracker's two header bars: the objectives filter and the campaign
      ui_element({.id = ui_idi("MvQuestBar", hb),
                  .layout = {.sizing = {.width = ui_sizing_grow(0), .height = ui_sizing_fixed(bar_h)}, .padding = {.left = 8, .right = 4},
                             .child_alignment = {.y = UI_ALIGN_Y_CENTER}},
                  .background_color = {22, 17, 12, 215},
                  .border = {.color = {150, 116, 52, 255}, .width = ui_border_all(1)},
                  .corner_radius = ui_corner_radius(3.0f)}) {
        mv_plate_line(hb ? STR_FROM_CSTR("Campaign") : STR_FROM_CSTR("All Objectives"), 14, (HzUIColor){255, 209, 0, 255});
        ui_element({.id = ui_idi("MvQuestBarGap", hb), .layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
        ui_element({.id = ui_idi("MvQuestBarBtn", hb),
                    .layout = {.sizing = {.width = ui_sizing_fixed(16.0f), .height = ui_sizing_fixed(16.0f)},
                               .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
                    .background_color = hb ? (HzUIColor){40, 30, 18, 255} : (HzUIColor){150, 28, 20, 255},
                    .border = {.color = {196, 150, 60, 255}, .width = ui_border_all(1)},
                    .corner_radius = ui_corner_radius(2.0f)}) {
          mv_plate_line(hb ? STR_FROM_CSTR("v") : a->tracker_folded ? STR_FROM_CSTR("+") : STR_FROM_CSTR("-"), 11, (HzUIColor){255, 220, 150, 255});
          if (ui_hovered()) { // - folds the objectives away, v opens the quest log
            mv_button_tip(ta, ui_idi("MvQuestBarTip", hb), hb ? STR_FROM_CSTR("Quest Log (L)") : a->tracker_folded ? STR_FROM_CSTR("Show objectives") : STR_FROM_CSTR("Hide objectives"), false);
            if (a->clicked && hb)
              mv_window_toggle(a, MV_WIN_QUESTS);
            else if (a->clicked)
              a->tracker_folded = !a->tracker_folded;
          }
        }
      }
    for (u32 q = 0; q < MV_QUEST_COUNT; q++) {
      u8 st = purse->quest_state[q];
      b32 crumb = !shown && q == first;
      if (a->tracker_folded)
        break;
      if (st != MV_QUEST_TAKEN && st != MV_QUEST_MET && !crumb)
        continue;
      const MvQuestRow *qr = &mv_quests[q];
      String goal = crumb ? str_format(ta, "Speak with %.", fmt_cstr(mv_npcs[qr->giver % MV_NPC_COUNT].name))
                    : st == MV_QUEST_MET ? STR_FROM_CSTR("Complete: return to the giver.")
                                         : str_format(ta, "%: %/%", fmt_cstr(qr->goal), fmt_u32(purse->quest_kills[q]), fmt_u32(qr->need));
      ui_element({.id = ui_idi("MvQuestRow", q), .layout = {.child_gap = 6, .padding = {.left = 2, .top = 2}}}) {
        ui_element({.id = ui_idi("MvQuestMark", q),
                    .layout = {.sizing = {.width = ui_sizing_fixed(20.0f), .height = ui_sizing_fixed(20.0f)},
                               .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
                    .background_color = {232, 176, 20, 255},
                    .border = {.color = {90, 60, 10, 255}, .width = ui_border_all(2)},
                    .corner_radius = ui_corner_radius(10.0f)}) {
          ui_text(mv_text(STR_FROM_CSTR("!")), ui_text_config({.fontSize = 14, .textColor = {40, 24, 4, 255}, .weight = UI_FONT_BOLD}));
        }
        ui_element({.id = ui_idi("MvQuestText", q), .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .child_gap = 1}}) {
          mv_plate_line(str_format(ta, "%", fmt_cstr(qr->title)), 14, (HzUIColor){255, 209, 0, 255});
          mv_plate_line(str_format(ta, "- %", fmt_str(goal)), 13, st == MV_QUEST_MET ? (HzUIColor){120, 230, 120, 255} : (HzUIColor){236, 230, 214, 255});
        }
      }
    }
  }
}

// every NPC's name and title over its head within 20 yd: green for the friendly
hz_internal void mv_npc_plates(MvApp *a, const Camera *cam, f32 cw, f32 ch, Allocator *ta, v3 me) {
  u32 n = 0;
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvMobPath), EcsIn(MvNpcUnit)), it) {
    const MvMobPath *paths = ecs_iter_get_component(&it, MvMobPath, 0);
    const MvNpcUnit *units = ecs_iter_get_component(&it, MvNpcUnit, 1);
    for (i32 k = 0; k < it.count && n < 24u; k++) {
      v3 p = mv_path_pos_f(a->terrain, &paths[k], a->draw_tick, a->draw_frac);
      if (mv_flat_dist(p, me) > 20.0f * MV_YD)
        continue;
      const MvNpcRow *row = &mv_npcs[units[k].id % MV_NPC_COUNT];
      if (!row->name[0]) // an unnamed villager is scenery, as in the targets
        continue;
      v2 s;
      v3 anchor = v3_add(p, (v3){0.0f, row->kind == MV_NPC_CHILD ? 1.35f : row->kind == MV_NPC_HORSE ? 2.0f : 2.15f, 0.0f});
      if (!mv_project(cam, anchor, cw, ch, &s) || !mv_world_seen(a, cam, anchor))
        continue;
      b32 sel = it.entities[k] == a->target;
      n++;
      s = mv_plate_place(a, it.entities[k], s, 8.0f * (f32)m_imax((i32)cstr_len(row->name), (i32)cstr_len(row->title) + 2) + 14.0f, row->title[0] ? 34.0f : 20.0f);
      ui_element({.id = ui_idi("MvNpcPlate", n),
                  .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP},
                               .offset = {s.x, s.y}},
                  .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .child_alignment = {.x = UI_ALIGN_X_CENTER}, .padding = {.left = 5, .right = 5, .top = 1, .bottom = 2}},
                  .background_color = MV_PLATE_BG,
                  .corner_radius = ui_corner_radius(3)}) {
        u32 mark = mv_quest_mark(a, (u32)(row - mv_npcs));
        if (mark)
          mv_plate_line(mark == 1u ? STR_FROM_CSTR("!") : STR_FROM_CSTR("?"), 26, (HzUIColor){255, 209, 0, 255});
        mv_plate_line(str_format(ta, "%", fmt_cstr(row->name)), sel ? 19 : 17, (HzUIColor){74, 232, 58, 255});
        if (row->title[0])
          mv_plate_line(str_format(ta, "<%>", fmt_cstr(row->title)), 13, (HzUIColor){226, 226, 220, 255});
      }
    }
  }
}

#define MV_PLAYER_PLATES 40u // the nearest 40 players carry a name plate

// the names over the nearest near-tier players, the walkers of the crowd among them
hz_internal void mv_player_plates(MvApp *a, const Camera *cam, f32 cw, f32 ch, Allocator *ta, v3 me) {
  f32 *best_d = ALLOC_ARRAY_NO_ZERO(ta, f32, MV_PLAYER_PLATES);
  u32 *best_look = ALLOC_ARRAY_NO_ZERO(ta, u32, MV_PLAYER_PLATES);
  v3 *best_p = ALLOC_ARRAY_NO_ZERO(ta, v3, MV_PLAYER_PLATES);
  EcsEntity *best_e = ALLOC_ARRAY_NO_ZERO(ta, EcsEntity, MV_PLAYER_PLATES);
  u32 n = 0;
  const MvCrowdDraw *cd = a->crowd; // the near list the tracking system filled: a few hundred entries, not the whole crowd
  for (u32 k = 0; k < cd->near_n && k < MV_NEAR_MAX; k++) {
    const MvNearEntry *ne = &cd->listed[k];
    if (ne->owner == 1u)
      continue;
    f32 d = mv_flat_dist(ne->pos, me);
    if (d > 40.0f * MV_YD || (n == MV_PLAYER_PLATES && d >= best_d[n - 1u]))
      continue;
    u32 at = n < MV_PLAYER_PLATES ? n++ : n - 1u;
    while (at > 0u && best_d[at - 1u] > d) {
      best_d[at] = best_d[at - 1u];
      best_look[at] = best_look[at - 1u];
      best_p[at] = best_p[at - 1u];
      best_e[at] = best_e[at - 1u];
      at--;
    }
    best_d[at] = d;
    best_look[at] = ne->look;
    best_p[at] = ne->pos;
    best_e[at] = ne->entity && ecs_entity_is_alive(a->world, ne->entity) && ecs_component_get(a->world, ne->entity, MvUnit) ? ne->entity : 0; // a player's plate targets it; a walker's does nothing
  }
  for (u32 i = 0; i < n; i++) {
    v2 s;
    v3 anchor = v3_add(best_p[i], (v3){0.0f, 2.15f, 0.0f});
    if (!mv_project(cam, anchor, cw, ch, &s) || !mv_world_seen(a, cam, anchor))
      continue;
    MvLook look = {.v = best_look[i]};
    String name = mv_who(a->world, best_e[i], &look);
    s = mv_plate_place(a, best_e[i], s, 8.0f * (f32)name.len + 14.0f, 20.0f);
    ui_element({.id = ui_idi("MvPlayerPlate", i + 1u),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_CENTER_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {s.x, s.y}},
                .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .child_alignment = {.x = UI_ALIGN_X_CENTER}, .padding = {.left = 5, .right = 5, .top = 1, .bottom = 2}},
                .background_color = MV_PLATE_BG,
                .corner_radius = ui_corner_radius(3)}) {
      mv_line(str_format(ta, "%", fmt_str(name)), 13, (HzUIColor){110, 190, 255, 255});
    }
  }
}

hz_internal void mv_hud(MvApp *a, Allocator *ta, const MvHudView *v, const Camera *cam, f32 cw, f32 ch, f32 now, const AppMemory *memory) {
  a->plate_n = 0;
  if (cam && !a->plates_off)
    mv_plates(a, cam, cw, ch, ta, v->pos);
  if (cam && !a->plates_off)
    mv_npc_plates(a, cam, cw, ch, ta, v->pos);
  if (cam && !a->plates_off)
    mv_player_plates(a, cam, cw, ch, ta, v->pos);
  if (cam)
    mv_bubbles(a, cam, cw, ch, now);
  if (cam)
    mv_floaters(a, cam, now, cw, ch, ta);
  mv_online_panel(a, ta, cw);
  if (!v->has_own)
    return;
  mv_chat_collect(a, now);
  const MvLook *look = ecs_component_get(a->world, a->own_entity, MvLook);
  String name = look ? mv_who(a->world, a->own_entity, look) : STR_FROM_CSTR("You");
  b32 female = look && ((look->v >> 2) & 1u); // either class wears the hero body of its sex
  mv_unit_frame(a, ta, 1, 0.017f * cw, 0.0208f * ch, name, v->unit.level, v->unit.hp, v->unit.hp_max, v->unit.power, v->unit.power_max, v->unit.class_id, true,
                mv_portrait_player(a->portraits, female), (HzUIColor){255, 209, 0, 255}, cw);
  const MvNpcUnit *tn = mv_target_ok(a) ? ecs_component_get(a->world, a->target, MvNpcUnit) : NULL;
  if (tn) {
    const MvNpcRow *row = &mv_npcs[tn->id % MV_NPC_COUNT];
    mv_unit_frame(a, ta, 2, 0.183f * cw, 0.0208f * ch, str_format(ta, "%", fmt_cstr(row->name)), row->level, 1, 0, 0, 0, 0, false, mv_portrait_npc(a->portraits, tn->id), (HzUIColor){80, 255, 100, 255}, cw);
  } else if (mv_target_ok(a) && ecs_component_get(a->world, a->target, MvUnit)) {
    const MvUnit *pu = ecs_component_get(a->world, a->target, MvUnit);
    const MvLook *pl = ecs_component_get(a->world, a->target, MvLook);
    MvLook none = {0};
    pl = pl ? pl : &none;
    mv_unit_frame(a, ta, 2, 0.183f * cw, 0.0208f * ch, str_format(ta, "%", fmt_str(mv_who(a->world, a->target, pl))), pu->level, pu->hp, pu->hp_max, pu->power, pu->power_max, pu->class_id, true,
                  mv_portrait_player(a->portraits, (pl->v >> 2) & 1u), (HzUIColor){110, 190, 255, 255}, cw);
  } else if (mv_target_ok(a)) {
    const MvMobUnit *u = ecs_component_get(a->world, a->target, MvMobUnit);
    mv_unit_frame(a, ta, 2, 0.183f * cw, 0.0208f * ch, str_format(ta, "%", fmt_cstr(mv_families[u->family].name)), u->level, u->hp, u->hp_max, 0, 0, 0, false, mv_portrait_mob(a->portraits, u->family),
                  u->state == MV_MOB_DEAD ? (HzUIColor){150, 150, 150, 255} : (HzUIColor){255, 90, 80, 255}, cw);
  }
  mv_minimap(a, v, cw, ch);
  mv_action_bar(a, ta, v, cw, ch);
  mv_cast_bar(ta, v, cw, ch);
  mv_xp_bar(ta, v, cw, ch);
  mv_chat_buttons(a, ta, cw, ch);
  mv_micro_menu(a, ta, cw, ch);
  mv_chat_log(a, cw, ch, ta, now, memory->dt);
  mv_gossip_window(a, ta, cw, ch);
  mv_vendor_window(a, ta, cw, ch, now);
  mv_bags_window(a, ta, cw, ch);
  mv_window(a, ta, cw, ch);
  mv_quest_tracker(a, ta, cw, ch, now);
  mv_game_menu(a, ta, cw, ch);
  mv_loot_window(a, ta, cw);
  f32 err_age = now - a->err_time;
  if (a->err_time > 0.0f && err_age < 2.2f) { // the red error: top centre, held, then fading out, over a shadow so it reads on any scenery
    u8 al = (u8)(255.0f * m_saturatef((2.2f - err_age) / 0.7f));
    String msg = str_format(ta, "%", fmt_cstr(mv_error_text(a->err_code)));
    for (u32 pass = 0; pass < 2u; pass++)
      ui_element({.id = ui_idi("MvErr", pass),
                  .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                               .offset = {cw * 0.5f + (pass ? 0.0f : 2.0f), ch * 0.16f + (pass ? 0.0f : 2.0f)}}}) {
        mv_line(msg, 22, pass ? (HzUIColor){255, 40, 30, al} : (HzUIColor){0, 0, 0, al});
      }
  }
  if (v->unit.flags & MV_UNIT_DEAD)
    ui_element({.id = ui_id("MvDead"),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_CENTER_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {cw * 0.5f, ch * 0.4f}}}) {
      mv_line(STR_FROM_CSTR("You are dead - press F to release"), 26, (HzUIColor){240, 90, 80, 255});
    }
}
