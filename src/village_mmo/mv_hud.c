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

hz_internal void mv_short_label(String s, HzUIColor color) {
  ui_text(mv_text(s), ui_text_config({.fontSize = 10, .textColor = color, .weight = UI_FONT_BOLD, .wrapMode = UI_TEXT_WRAP_NONE}));
}

#define MV_SKY_FRAME .background_color = {20, 41, 58, 240}, .corner_radius = ui_corner_radius(5), .border = {.color = {147, 187, 194, 245}, .width = ui_border_all(1)}
#define MV_SKY_HEADER .gradient = ui_gradient(.kind = UI_GRADIENT_LINEAR, .angle = 100.0f, ui_stops({0.0f, {58, 108, 132, 255}}, {0.72f, {38, 72, 98, 255}}, {1.0f, {34, 60, 83, 255}}))

hz_internal void mv_minibar(Allocator *ta, u32 id, f32 width, String label, HzUIColor color, i32 val, i32 max, b32 percent) {
  ui_element({.layout = {.child_gap = 5, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
    ui_element({.layout = {.sizing = {.width = ui_sizing_fixed(25)}}}) { mv_short_label(label, (HzUIColor){220, 235, 238, 255}); }
    f32 frac = max > 0 ? m_saturatef((f32)val / (f32)max) : percent ? 1.0f : 0.0f;
    mv_bar(ta, id, width, percent ? 6 : 9, frac, color, (String){0});
    ui_element({.layout = {.sizing = {.width = ui_sizing_fixed(62)}, .child_alignment = {.x = UI_ALIGN_X_RIGHT}}}) {
      mv_short_label(percent ? str_format(ta, "%%", fmt_f32_p(frac * 100.0f, 2), fmt_char('%')) : str_format(ta, "% / %", fmt_i32(val), fmt_i32(max)), (HzUIColor){237, 244, 241, 255});
    }
  }
}

hz_internal void mv_status_frame(MvApp *a, Allocator *ta, const MvHudView *v, f32 cw) {
  const MvLook *look = ecs_component_get(a->world, a->own_entity, MvLook);
  String name = look ? mv_who(a->world, a->own_entity, look) : STR_FROM_CSTR("Adventurer");
  const MvUnit *u = &v->unit;
  f32 width = m_clampf(cw * 0.18f, 198, 258);
  ui_element({.id = ui_id("MvStatus"), .floating = {.attach_to = UI_ATTACH_TO_ROOT, .offset = {12, 12}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(width)}}, MV_SKY_FRAME}) {
    ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_gap = 7, .padding = {.left=5,.right=8,.top=4,.bottom=4}, .child_alignment = {.y = UI_ALIGN_Y_CENTER}},
                .corner_radius = {.top_left=5,.top_right=5}, MV_SKY_HEADER}) {
      ui_element({.layout = {.sizing = {.width = ui_sizing_fixed(32), .height = ui_sizing_fixed(32)}}, .image = {.texture = a->hud_art->icons[0]}, .corner_radius = ui_corner_radius(4),
                  .border = {.color={189,220,220,255}, .width=ui_border_all(1)}}) {}
      ui_element({.layout = {.layout_direction = UI_TOP_TO_BOTTOM}}) {
        mv_line(name, 16, (HzUIColor){255, 249, 219, 255});
        mv_short_label(cstr_to_str(mv_job_name(u->job)), (HzUIColor){184, 223, 230, 255});
      }
      ui_element({.layout = {.sizing = {.width=ui_sizing_grow(0)}}}) {}
      mv_short_label(str_format(ta, "Lv. %", fmt_u32(u->level)), (HzUIColor){254, 225, 156, 255});
    }
    ui_element({.layout = {.layout_direction=UI_TOP_TO_BOTTOM, .padding={.left=8,.right=8,.top=4,.bottom=5}, .child_gap=2}}) {
      f32 w = width - 114;
      mv_minibar(ta, 4, w, STR_FROM_CSTR("HP"), (HzUIColor){216, 73, 89, 255}, u->hp, u->hp_max, false);
      mv_minibar(ta, 5, w, STR_FROM_CSTR("MP"), (HzUIColor){51, 148, 224, 255}, u->mp, u->mp_max, false);
      mv_minibar(ta, 6, w, STR_FROM_CSTR("FP"), (HzUIColor){62, 182, 120, 255}, u->fp, u->fp_max, false);
      mv_minibar(ta, 7, w, STR_FROM_CSTR("EXP"), (HzUIColor){223, 165, 69, 255}, (i32)v->purse.xp, (i32)mv_ff_next_xp(u->level), true);
    }
    if (ui_hovered() && a->clicked) mv_window_toggle(a, MV_WIN_CHARACTER);
  }
}

hz_internal const char *mv_element_name(i32 id) {
  switch (id) { case 1: return "FIRE"; case 2: return "WATER"; case 3: return "ELECTRIC"; case 4: return "WIND"; case 5: return "EARTH"; default: return "NEUTRAL"; }
}

hz_internal void mv_target_frame(MvApp *a, Allocator *ta, f32 cw) {
  if (!mv_target_ok(a)) return;
  const MvMobUnit *mob = ecs_component_get(a->world, a->target, MvMobUnit);
  const FFMonster *mon = mob ? ff_monster(mob->monster_id) : NULL;
  const MvNpcUnit *npc = ecs_component_get(a->world, a->target, MvNpcUnit);
  const MvUnit *unit = ecs_component_get(a->world, a->target, MvUnit);
  const MvLook *look = ecs_component_get(a->world, a->target, MvLook);
  if (!mob && !npc && !unit) return;
  const MvNpcRow *row = npc ? &mv_npcs[npc->id % MV_NPC_COUNT] : NULL;
  String name = mob ? cstr_to_str(mon ? mon->name : "Monster") : row ? cstr_to_str(row->name) : look ? mv_who(a->world, a->target, look) : STR_FROM_CSTR("Adventurer");
  u32 level = mob ? mob->level : row ? row->level : unit->level;
  f32 width = m_clampf(cw * 0.20f, 188, 288);
  ui_element({.id = ui_id("MvTargetFrame"), .floating = {.attach_to=UI_ATTACH_TO_ROOT,
              .attach_points={.element=UI_ATTACH_POINT_CENTER_TOP,.parent=UI_ATTACH_POINT_CENTER_TOP},.offset={0,12}},
              .layout = {.sizing={.width=ui_sizing_fixed(width)}, .layout_direction=UI_TOP_TO_BOTTOM, .padding={.left=9,.right=9,.top=6,.bottom=7}, .child_gap=3}, MV_SKY_FRAME}) {
    ui_element({.layout={.sizing={.width=ui_sizing_grow(0)},.child_alignment={.y=UI_ALIGN_Y_CENTER},.child_gap=5}}) {
      mv_short_label(str_format(ta,"Lv. %",fmt_u32(level)), (HzUIColor){247,207,129,255});
      mv_line(name, 16, (HzUIColor){245,249,241,255});
    }
    if (mob || unit) {
      i32 hp = mob ? mob->hp : unit->hp, cap = mob ? mob->hp_max : unit->hp_max;
      mv_bar(ta, 14, width - 18, 9, cap > 0 ? (f32)hp / (f32)cap : 0, (HzUIColor){218, 75, 79, 255}, (String){0});
    }
    if (mon) {
      ui_element({.layout={.sizing={.width=ui_sizing_grow(0)},.child_alignment={.y=UI_ALIGN_Y_CENTER},.child_gap=6}}) {
        mv_short_label(cstr_to_str(mv_element_name(mon->element_id)), (HzUIColor){158,225,221,255});
        ui_element({.layout={.sizing={.width=ui_sizing_grow(0)}}}) {}
        mv_short_label(mob->state >= MV_MOB_DEAD ? STR_FROM_CSTR("DEFEATED") : mob->aggressive ? STR_FROM_CSTR("AGGRESSIVE") : STR_FROM_CSTR("PASSIVE"),
                       (HzUIColor){246,206,148,255});
      }
    }
  }
}

hz_internal const char *mv_slot_name(const MvUnit *u, u32 slot) {
  const FFSkill *skill = mv_shortcut_skill(u->job, slot);
  if (skill) return skill->name;
  switch (slot) {
  case 1: return "Attack"; case 2: return "Clean Hit"; case 3: return "Flurry"; case 4: return "Burst Crack"; case 5: return "Pick up";
  case 6: return "Sit"; case 7: return "Wave"; case 8: return "Cheer"; default: return u->job == 3 ? "Leave practice" : "AoE practice";
  }
}

hz_internal void mv_action_bar(MvApp *a, Allocator *ta, const MvHudView *v, f32 cw, f32 ch) {
  f32 tile = m_clampf(cw * 0.030f, 27, 45);
  ui_element({.id=ui_id("MvBarDock"),.floating={.attach_to=UI_ATTACH_TO_ROOT,.attach_points={.element=UI_ATTACH_POINT_CENTER_BOTTOM,.parent=UI_ATTACH_POINT_CENTER_BOTTOM},.offset={0,-9}},
              .layout={.layout_direction=UI_TOP_TO_BOTTOM,.child_gap=3,.padding={.left=5,.right=5,.top=4,.bottom=5}}, MV_SKY_FRAME}) {
    ui_element({.layout={.sizing={.width=ui_sizing_grow(0)},.child_gap=6,.child_alignment={.y=UI_ALIGN_Y_CENTER}}}) {
      mv_short_label(STR_FROM_CSTR("SHORTCUTS"), (HzUIColor){181,221,228,255});
      ui_element({.layout={.sizing={.width=ui_sizing_grow(0),.height=ui_sizing_fixed(1)}},.background_color={83,125,142,255}}) {}
      mv_short_label(STR_FROM_CSTR("01"), (HzUIColor){249,212,147,255});
    }
    ui_element({.layout={.child_gap=3}}) {
      for (u32 i = 1; i <= 9; i++) {
        const FFSkill *skill = mv_shortcut_skill(v->unit.job, i);
        b32 combat = i >= 2 && i <= 4;
        b32 locked = combat && (!skill || (i32)v->unit.level < skill->requires_level);
        i32 cd = combat ? m_imax(net_tick_since(v->caster.cd_end[i-2], v->tick), net_tick_since(v->caster.gcd_end, v->tick)) : 0;
        b32 hot = ui_pointer_over(ui_idi("MvSlot", i));
        b32 active = i == 1u && (v->unit.flags & MV_UNIT_AUTOATTACK);
        ui_element({.id=ui_idi("MvSlot",i),.layout={.sizing={.width=ui_sizing_fixed(tile),.height=ui_sizing_fixed(tile)}, .padding={.left=2,.top=1}},
                    .image={.texture=a->hud_art->icons[i]},.background_color=locked ? (HzUIColor){132,143,157,255} : cd>0 ? (HzUIColor){167,177,188,255} : (HzUIColor){255,255,255,255},
                    .border={.color=hot || active ? (HzUIColor){251,217,139,255} : (HzUIColor){130,169,184,255},.width=ui_border_all(active ? 2 : 1)},.corner_radius=ui_corner_radius(3)}) {
          mv_plate_line(str_format(ta,"F%",fmt_u32(i)),10,(HzUIColor){255,254,232,255});
          if (hot) {
            String tip = str_format(ta, "F%   %", fmt_u32(i), fmt_cstr(mv_slot_name(&v->unit, i)));
            if (locked) tip = skill ? str_format(ta, "%   /   Lv. %", fmt_str(tip), fmt_i32(skill->requires_level)) : str_format(ta, "%   /   Other job", fmt_str(tip));
            else if (cd > 0) tip = str_format(ta, "%   /   %s", fmt_str(tip), fmt_f32_p((f32)cd / MV_TICK_HZ,1));
            mv_button_tip(ta,ui_idi("MvSlotTip",i),tip,true);
            if (a->clicked) a->cmd.quickslot=i;
          }
        }
      }
    }
  }
  u32 step1 = 2, step2 = v->unit.job == 3 ? 4 : 3;
  ui_element({.id=ui_id("MvActionChain"),.floating={.attach_to=UI_ATTACH_TO_ROOT,.attach_points={.element=UI_ATTACH_POINT_CENTER_BOTTOM,.parent=UI_ATTACH_POINT_CENTER_BOTTOM},.offset={0,-(tile+36)}},
              .layout={.child_gap=5,.padding={.left=6,.right=6,.top=3,.bottom=3},.child_alignment={.y=UI_ALIGN_Y_CENTER}}, MV_SKY_FRAME}) {
    mv_short_label(STR_FROM_CSTR("C   /   ACTION SLOT"),(HzUIColor){186,226,229,255});
    for (u32 j=0;j<2;j++) {
      u32 slot=j?step2:step1;
      if (j) mv_short_label(STR_FROM_CSTR(">"),(HzUIColor){161,184,191,255});
      const FFSkill *skill = mv_shortcut_skill(v->unit.job, slot);
      b32 ready = skill && (i32)v->unit.level >= skill->requires_level;
      b32 next = (!j && v->caster.chain_slot == 1u) || (j && v->caster.chain_slot >= 2u);
      ui_element({.layout={.sizing={.width=ui_sizing_fixed(20),.height=ui_sizing_fixed(20)}},.image={.texture=a->hud_art->icons[slot]},
                  .background_color=ready ? (HzUIColor){255,255,255,255} : (HzUIColor){135,147,156,255},
                  .border={.color=next ? (HzUIColor){255,208,111,255} : (HzUIColor){108,150,163,255},.width=ui_border_all(1)},.corner_radius=ui_corner_radius(2)}) {}
    }
    if (ui_hovered()) {
      mv_button_tip(ta,ui_id("MvChainTip"),str_format(ta,"%  >  %",fmt_cstr(mv_slot_name(&v->unit,step1)),fmt_cstr(mv_slot_name(&v->unit,step2))),true);
      if (a->clicked) a->cmd.action_slot=1;
    }
  }
  UNUSED(ch);
}

hz_global const char *const mv_menu_labels[] = {"H   Status", "I   Items", "K   Skills", "Q   Quests", "?   Help"};
hz_internal void mv_micro_menu(MvApp *a, f32 cw) {
  ui_element({.id=ui_id("MvFieldMenu"),.floating={.attach_to=UI_ATTACH_TO_ROOT,.attach_points={.element=UI_ATTACH_POINT_RIGHT_BOTTOM,.parent=UI_ATTACH_POINT_RIGHT_BOTTOM},.offset={-10,-9}},
              .layout={.layout_direction=UI_TOP_TO_BOTTOM,.child_gap=1,.padding={.left=3,.right=3,.top=3,.bottom=3}}, MV_SKY_FRAME}) {
    for (u32 i=0;i<ARRAY_SIZE(mv_menu_labels);i++) {
      b32 hot=ui_pointer_over(ui_idi("MvMicro",i));
      ui_element({.id=ui_idi("MvMicro",i),.layout={.sizing={.width=ui_sizing_fixed(cw>840?80:61)},.padding={.left=4,.top=1,.bottom=1}},
                  .background_color=hot?(HzUIColor){66,110,132,255}:(HzUIColor){36,64,83,238},.corner_radius=ui_corner_radius(2)}) {
        mv_short_label(cstr_to_str(mv_menu_labels[i]),(HzUIColor){222,237,235,255});
        if (hot && a->clicked) {
          if (i==1) a->bags_open=!a->bags_open;
          else mv_window_toggle(a,i==0 ? MV_WIN_CHARACTER : i==2 ? MV_WIN_SPELLBOOK : i==3 ? MV_WIN_QUESTS : MV_WIN_HELP);
        }
      }
    }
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
    case MV_RES_CRIT: t = str_format(ta, "CRITICAL  %", fmt_i32(f->amount)); c = (HzUIColor){255, 218, 92, 255}; size = 28; break;
    case MV_RES_MISS: t = STR_FROM_CSTR("Miss"); break;
    case MV_RES_DODGE: t = STR_FROM_CSTR("Dodge"); break;
    case MV_RES_PARRY: t = STR_FROM_CSTR("Parry"); break;
    case MV_RES_RESIST: t = STR_FROM_CSTR("Resist"); break;
    case MV_RES_XP: t = str_format(ta, "+% XP", fmt_i32(f->amount)); c = (HzUIColor){170, 130, 255, 255}; break;
    case MV_RES_LEVEL: t = str_format(ta, "Level %!", fmt_i32(f->amount)); c = (HzUIColor){255, 215, 0, 255}; size = 32; break;
    case MV_RES_LOOT:
      if (f->amount <= 0)
        continue;
      t = str_format(ta, "+% Penya", fmt_i32(f->amount)); c = (HzUIColor){255, 214, 133, 255}; break;
    default: continue;
    }
    if ((f->flags & 2u) && f->result <= MV_RES_CRIT)
      c = (HzUIColor){255, 70, 60, 255};
    c.a = (u8)(255.0f * m_saturatef(2.0f * (1.0f - age / MV_FLOAT_LIFE)));
    ui_element({.id = ui_idi("MvFloat", i),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_CENTER_CENTER, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {s.x + ((f32)(i % 3u) - 1.0f) * (6.0f + age * 8.0f), s.y - (f32)(i % 2u) * 7.0f}}}) {
      mv_plate_line(t, size, c);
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
    for (i32 k = 0; k < it.count; k++) {
      const MvMobUnit *u = &units[k];
      b32 corpse = u->state >= MV_MOB_DEAD;
      if (corpse && it.entities[k] != a->target)
        continue;
      v3 p = mv_path_pos_f(a->terrain, &paths[k], a->draw_tick, a->draw_frac);
      f32 dist = mv_flat_dist(p, me);
      if (!corpse && dist <= 100.0f && a->hud_art->contacts < ARRAY_SIZE(a->hud_art->contact))
        a->hud_art->contact[a->hud_art->contacts++] = (MvRadarContact){.entity=it.entities[k],.xz={p.x,p.z},.aggro=u->aggressive};
      if (a->plates_off || n >= 48 || dist > 40.0f * MV_YD)
        continue;
      v2 s;
      v3 anchor = v3_add(p, (v3){0.0f, ff_mob_top_y(u) + 0.18f, 0.0f});
      if (!mv_project(cam, anchor, cw, ch, &s) || !mv_world_seen(a, cam, anchor))
        continue;
      b32 sel = it.entities[k] == a->target;
      n++;
      const FFMonster *mon = ff_monster(u->monster_id);
      const char *mname = mon ? mon->name : "Monster";
      b32 bar = !corpse && (sel || u->hp < u->hp_max);
      f32 width = 6.5f * (f32)cstr_len(mname) + 47.0f;
      if (s.x < width * 0.5f || s.x > cw - width * 0.5f)
        continue;
      s = mv_plate_place(a, it.entities[k], s, width, 20.0f + (bar ? 9.0f : 0.0f));
      ui_element({.id = ui_idi("MvPlate", n),
                  .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP},
                               .offset = {s.x, s.y}},
                  .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .child_gap = 2, .child_alignment = {.x = UI_ALIGN_X_CENTER}, .padding = {.left = 5, .right = 5, .top = 1, .bottom = 2}},
                  .background_color = MV_PLATE_BG,
                  .corner_radius = ui_corner_radius(3)}) {
        b32 critter = !u->aggressive;
        HzUIColor ink = corpse ? (HzUIColor){160, 160, 160, 255}
                      : critter ? (sel ? (HzUIColor){255, 240, 110, 255} : (HzUIColor){235, 210, 80, 255})
                      : sel ? (HzUIColor){255, 120, 105, 255} : (HzUIColor){255, 100, 88, 255};
        mv_plate_line(str_format(ta, "Lv. %  %", fmt_u32(u->level), fmt_cstr(mname)), sel ? 15 : 13, ink);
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
    const FFMonster *mon = ff_monster(u->monster_id);
    mv_line(str_format(ta, "%  /  Loot", fmt_cstr(mon ? mon->name : "Monster")), 14, (HzUIColor){240, 220, 150, 255});
    for (u32 s = 0; s < MV_LOOT_SLOTS; s++)
      if (u->loot_item[s])
        mv_line(str_format(ta, "% x%", fmt_cstr(mv_item_row(u->loot_item[s]).name), fmt_u32(u->loot_count[s])), 13, (HzUIColor){190, 190, 190, 255});
    if (u->loot_copper)
      mv_line(str_format(ta, "% Penya", fmt_u32(u->loot_copper)), 13, (HzUIColor){230, 190, 90, 255});
    mv_line(STR_FROM_CSTR("press F to take all"), 11, (HzUIColor){150, 160, 180, 255});
  }
}

#include "gameplay/hud/hud_map.h"

hz_internal void mv_minimap(MvApp *a, Allocator *ta, const MvHudView *v, f32 ch) {
  f32 size = m_clampf(ch * 0.18f, 102.0f, 148.0f), half = size * 0.5f;
  f32 range = 100.0f / (f32)(1u << m_imin((i32)a->mini_zoom, 2));
  HudMap map = {.center = {v->pos.x, v->pos.z}, .px_per_m = half * 0.83f / range, .half_px = {half*0.83f, half*0.83f}, .clip = HUD_MAP_CLIP_CIRCLE, .edge_margin = 2};
  ui_element({.id=ui_id("MvNavigator"),.floating={.attach_to=UI_ATTACH_TO_ROOT,.attach_points={.element=UI_ATTACH_POINT_RIGHT_TOP,.parent=UI_ATTACH_POINT_RIGHT_TOP},.offset={-12,12}},
              .layout={.layout_direction=UI_TOP_TO_BOTTOM,.child_alignment={.x=UI_ALIGN_X_CENTER},.child_gap=2,.padding={.left=6,.right=6,.top=4,.bottom=4}}, MV_SKY_FRAME}) {
    ui_element({.layout={.sizing={.width=ui_sizing_grow(0)},.child_alignment={.y=UI_ALIGN_Y_CENTER},.padding={.left=1,.right=1}}}) {
      mv_line(STR_FROM_CSTR("Flaris"),15,(HzUIColor){255,241,201,255});
      ui_element({.layout={.sizing={.width=ui_sizing_grow(0)}}}) {}
      mv_short_label(STR_FROM_CSTR("NAV"), (HzUIColor){163,213,218,255});
    }
    ui_element({.id=ui_id("MvMini"),.layout={.sizing={.width=ui_sizing_fixed(size),.height=ui_sizing_fixed(size)}},.image={.texture=a->hud_art->compass}}) {
      ui_element({.id=ui_id("MvMiniNorth"),.floating={.attach_to=UI_ATTACH_TO_PARENT,.attach_points={.element=UI_ATTACH_POINT_CENTER_TOP,.parent=UI_ATTACH_POINT_CENTER_TOP},.offset={0,2}}}) {
        mv_short_label(STR_FROM_CSTR("N"),(HzUIColor){255,223,142,255});
      }
      for (u32 i=0;i<a->hud_art->contacts;i++) {
        const MvRadarContact *c = &a->hud_art->contact[i];
        HudMapPoint dot = hud_map_project(&map, c->xz, false);
        if (!dot.inside) continue;
        b32 target = c->entity == a->target;
        f32 d = target ? 8 : 5;
        ui_element({.id=ui_idi("MvMiniMob",i),.floating={.attach_to=UI_ATTACH_TO_PARENT,.attach_points={.element=UI_ATTACH_POINT_CENTER_CENTER,.parent=UI_ATTACH_POINT_CENTER_CENTER},.offset={dot.px.x,dot.px.y}},
                    .layout={.sizing={.width=ui_sizing_fixed(d),.height=ui_sizing_fixed(d)}},.background_color=c->aggro?(HzUIColor){251,125,101,255}:(HzUIColor){254,207,108,255},
                    .border={.color=target?(HzUIColor){255,255,249,255}:(HzUIColor){62,56,41,255},.width=ui_border_all(1)},.corner_radius=ui_corner_radius(d*0.5f)}) {}
      }
      ui_element({.id=ui_id("MvMiniDot"),.floating={.attach_to=UI_ATTACH_TO_PARENT,.attach_points={.element=UI_ATTACH_POINT_CENTER_CENTER,.parent=UI_ATTACH_POINT_CENTER_CENTER}},
                  .layout={.sizing={.width=ui_sizing_fixed(11),.height=ui_sizing_fixed(13)}},.background_color={228,255,255,255},
                  .clip_path={.count=4,.points={{.fraction={0.5f,0}},{.fraction={1,1}},{.fraction={0.5f,0.74f}},{.fraction={0,1}}}}, .transform={.has=true,.value={.rotation=180.0f-a->cam.char_yaw*180.0f/M_PI}}}) {}
    }
    ui_element({.layout={.sizing={.width=ui_sizing_grow(0)},.child_gap=3,.child_alignment={.y=UI_ALIGN_Y_CENTER}}}) {
      mv_short_label(str_format(ta,"% m",fmt_u32((u32)range)),(HzUIColor){180,211,218,255});
      ui_element({.layout={.sizing={.width=ui_sizing_grow(0)}}}) {}
      for (u32 i=0;i<2;i++) {
        b32 hot = ui_pointer_over(ui_idi("MvMiniZoom",i));
        ui_element({.id=ui_idi("MvMiniZoom",i),.layout={.sizing={.width=ui_sizing_fixed(19),.height=ui_sizing_fixed(16)},.child_alignment={.x=UI_ALIGN_X_CENTER,.y=UI_ALIGN_Y_CENTER}},
                    .background_color=hot?(HzUIColor){65,116,133,255}:(HzUIColor){46,78,96,255},.corner_radius=ui_corner_radius(3)}) {
          mv_short_label(i ? STR_FROM_CSTR("+") : STR_FROM_CSTR("-"),(HzUIColor){242,246,235,255});
          if (hot && a->clicked) a->mini_zoom = (u32)m_imax(0,m_imin(2,(i32)a->mini_zoom+(i?1:-1)));
        }
      }
    }
  }
}

hz_internal String mv_money(Allocator *ta, u32 copper) {
  return str_format(ta, "% Penya", fmt_u32(copper));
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
  f32 cx = 12, cy = ch - 0.15f * ch - 9, tab_h = 20.0f;
  f32 chat_w = m_clampf(0.24f * cw, 174, 360);
  for (u32 t = 0; t < 2u; t++) { // the channel tabs over the panel: the shown one lit, the other lit brighter while it holds unread lines
    b32 on = a->chat_tab == t, unread = !on && (a->chat_unread & (1u << t));
    ui_element({.id = ui_idi("MvChatTab", t),
                .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                             .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                             .offset = {cx + (f32)t * 83.0f, cy - tab_h}},
                .layout = {.sizing = {.width = ui_sizing_fixed(80.0f), .height = ui_sizing_fixed(tab_h)},
                           .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_CENTER}},
                .background_color = on ? (HzUIColor){45, 86, 106, 245} : (HzUIColor){20, 43, 59, 216},
                .corner_radius = {.top_left = 4, .top_right = 4},
                .border = {.color = on ? (HzUIColor){144, 189, 197, 255} : unread ? (HzUIColor){188, 165, 115, 230} : (HzUIColor){91, 128, 144, 220}, .width = {.left = 1, .right = 1, .top = 1}}}) {
      b32 hot = ui_hovered();
      if (hot && a->clicked && !on) {
        a->chat_tab = t;
        a->chat_unread &= ~(1u << t);
        a->chat_scroll = 0;
      }
      HzUIColor col = on || unread ? (HzUIColor){255, 235, 194, 255} : hot ? (HzUIColor){236, 244, 243, 255} : (HzUIColor){188, 210, 219, 255};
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
                         .sizing = {.width = ui_sizing_fixed(chat_w), .height = ui_sizing_fixed(0.15f * ch)},
                         .child_alignment = {.y = UI_ALIGN_Y_BOTTOM},
                         .child_gap = 1,
                         .padding = {.left = 8, .right = 6, .top = 4, .bottom = 32}},
              .background_color = {16, 38, 54, (u8)(177.0f + 50.0f * a->chat_fade)},
              .corner_radius = ui_corner_radius(3),
              .clip = {.vertical = true, .horizontal = true},
              .border = {.color = {117, 158, 174, 235}, .width = ui_border_all(1)}}) {
    if (!n && a->chat_tab == 0 && !a->typing) {
      mv_short_label(STR_FROM_CSTR("FIELD NOTES"), (HzUIColor){155, 225, 220, 255});
      mv_win_text(STR_FROM_CSTR("Double-click to attack. F5 collects loot."), 12, (HzUIColor){232, 241, 234, 255});
    }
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
              .layout = {.sizing = {.width = ui_sizing_fixed(chat_w - 12.0f), .height = ui_sizing_fixed(24.0f)},
                         .child_alignment = {.y = UI_ALIGN_Y_CENTER},
                         .padding = {.left = 8, .right = 4}},
              .background_color = {13, 30, 43, 215},
              .corner_radius = ui_corner_radius(3),
              .border = {.color = a->typing ? (HzUIColor){159, 217, 224, 255} : (HzUIColor){69, 104, 123, 220}, .width = ui_border_all(1)}}) {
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
      mv_chat_add(a, now, 0, str_format(ta, "You receive item: %%.", fmt_cstr(mv_item_row(item).name), fmt_str(many)));
    else if (has < had)
      mv_chat_add(a, now, 0, str_format(ta, "You sold %% for %.", fmt_cstr(mv_item_row(item).name), fmt_str(many), fmt_str(mv_money(ta, mv_item_row(item).sell * (u32)(had - has)))));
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
        b32 can = purse->copper >= mv_item_row(item).buy;
        ui_element({.id = ui_idi("MvBuy", i), .layout = {.sizing = {.width = ui_sizing_grow(0)}, .padding = {.left = 4, .right = 4, .top = 1, .bottom = 1}, .child_alignment = {.y = UI_ALIGN_Y_CENTER}, .child_gap = 8},
                    .background_color = ui_hovered() ? (HzUIColor){46, 40, 30, 255} : (HzUIColor){0, 0, 0, 0}}) {
          b32 hot = ui_hovered();
          mv_line(str_format(ta, "%", fmt_cstr(mv_item_row(item).name)), 13, hot ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){200, 205, 215, 255});
          ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
          mv_line(mv_money(ta, mv_item_row(item).buy), 13, can ? (HzUIColor){255, 215, 120, 255} : (HzUIColor){255, 90, 80, 255});
          if (hot) {
            *hot_item = item, *hot_price = mv_item_row(item).buy;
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
          mv_line(str_format(ta, "%", fmt_cstr(mv_item_row(item).name)), 13, hot ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){190, 190, 190, 255});
          ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
          mv_line(mv_money(ta, mv_item_row(item).sell), 13, purse->copper >= mv_item_row(item).sell ? (HzUIColor){255, 215, 120, 255} : (HzUIColor){255, 90, 80, 255});
          if (hot) {
            *hot_item = item, *hot_price = mv_item_row(item).sell;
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
    mv_line(str_format(ta, "%", fmt_cstr(mv_item_row(hot_item).name)), 13, (HzUIColor){255, 255, 255, 255});
    if (mv_item_row(hot_item).kind)
      ui_text(mv_text(mv_item_use_text(ta, hot_item)), ui_text_config({.fontSize = 12, .textColor = (HzUIColor){30, 255, 0, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
    mv_line(str_format(ta, "Price: %", fmt_str(mv_money(ta, hot_price))), 12, (HzUIColor){255, 215, 120, 255});
    mv_line(str_format(ta, "Sells for: %", fmt_str(mv_money(ta, mv_item_row(hot_item).sell))), 12, (HzUIColor){200, 200, 200, 255});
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
  if (!shown) return;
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
      f32 width = 8.0f * (f32)m_imax((i32)cstr_len(row->name), (i32)cstr_len(row->title) + 2) + 14.0f;
      if (s.x < width * 0.5f || s.x > cw - width * 0.5f)
        continue;
      s = mv_plate_place(a, it.entities[k], s, width, row->title[0] ? 34.0f : 20.0f);
      ui_element({.id = ui_idi("MvNpcPlate", n),
                  .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                               .attach_points = {.element = UI_ATTACH_POINT_CENTER_BOTTOM, .parent = UI_ATTACH_POINT_LEFT_TOP},
                               .offset = {s.x, s.y}},
                  .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .child_alignment = {.x = UI_ALIGN_X_CENTER}, .padding = {.left = 5, .right = 5, .top = 1, .bottom = 2}},
                  .background_color = MV_PLATE_BG,
                  .corner_radius = ui_corner_radius(3)}) {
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
    f32 width = 8.0f * (f32)name.len + 14.0f;
    if (s.x < width * 0.5f || s.x > cw - width * 0.5f)
      continue;
    s = mv_plate_place(a, best_e[i], s, width, 20.0f);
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
  a->hud_art->contacts = 0;
  if (cam)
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
  mv_status_frame(a, ta, v, cw);
  mv_target_frame(a, ta, cw);
  mv_minimap(a, ta, v, ch);
  mv_action_bar(a, ta, v, cw, ch);
  mv_micro_menu(a, cw);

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
