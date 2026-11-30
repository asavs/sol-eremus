// Talking to NPCs: right-click or F opens a gossip window by role (greeting, vendor, innkeeper home, class trainer, guard directions); the window is client state, only buying goes to the server

#define MV_TALK_RANGE (5.0f * MV_YD)

hz_internal String mv_money(Allocator *ta, u32 copper); // mv_hud.c
enum { MV_GOSSIP_MAIN = 0, MV_GOSSIP_WHERE, MV_GOSSIP_TRAIN, MV_GOSSIP_ANSWER, MV_GOSSIP_QUEST };
enum { MV_DEST_INN = 0, MV_DEST_VENDOR, MV_DEST_TRAINER };

hz_global const char *const mv_greetings[MV_NPC_COUNT] = {
    "Fresh loaves, still warm from the oven. I walk the old road every day, and the road is always glad of company.", // Mirel Crumb
    "Hearthvale stands because her people stand together. Keep the peace, traveller, and the peace will keep you.",   // Marshal Aldous Venn
    "Move along, citizen. Nothing to see here but the road, and the road is quiet today.",                            // Brindle Guard
    "Mind the horses, they bite when they are bored. Gentle hands and a good oat bag, that is all they ask.",       // Hettie Rook
    "",                                                                                                              // Chestnut Stallion
    "Keep your blade sheathed inside the village and we will get on fine.",                                          // Brindle Guard
    "",                                                                                                              // Bay Mare
    "A sound coat of mail has saved more lives than any sword. Take a look at what I have, friend.",                // Garrick Holt
    "The forge never rests and neither do I. If it is worth carrying, it is worth making well.",                    // Smith Dunmore
    "Steel and a steady hand, that is all a weaponsmith needs. Browse the racks as you please.",                    // Wren Hallow
    "Do you want to see my frog? I found it by the creek, but you cannot keep it.",                                   // Pip
    "Fire answers to those who respect it. Come to me when you are ready to learn how to command it.",              // Ovelle Marrin
    "Hear ye, hear ye! Wolves on the north road, and ale at the inn, and both are said to bite!",                   // Tolly Twice
    "The Light watches over the humble and the brave alike. How may I help you?",                                    // Sister Alma
    "A good seat, a better drink and a story, that is what the inn is for. Pull up a chair.",                       // Wilbur Pell
    "Rope, lamp oil, flint and nails. Everything a traveller forgets and wishes he had remembered.",                // Dessa Linn
    "Good leather lasts a lifetime and cloth for the rest of it. What can I stitch up for you?",                    // Odo Fenn
    "Hold still, this will sting for only a moment. Were you hurt out on the road?",                                 // Nurse Ilsa
    "Welcome to the Gilded Hearth. Mind the stairs, the cellar is another matter entirely.",                        // Rosamund Teal
    "A shield is the first friend a soldier makes and the last he loses. Raise it, always.",                        // Brother Anselm
    "A warrior's strength is in her discipline. Train hard, fight smart, and stay on your feet.",                   // Captain Lyra Ward
    "Welcome to the Hearth and Kettle, traveller. Rest your feet and warm your hands, you look weary.",             // Barnaby Kettle
    "Quiet. Speak softly and stay in the light. Some jobs are best never mentioned.",                               // Silas Quill
    "Rope, rations, a bit of everything. If I do not have it, you probably do not need it.",                        // Brogan Tuck
    "What will it be? The ale is cold and the cook is hot-tempered, so do not complain about either.",             // Dobbs Alder
    "Fresh cuts, fair prices. Nothing goes to waste in my shop, nothing at all.",                                   // Tobias Hock
    "The secret is patience and a little salt. Care for a taste while it is still hot?",                            // Tomas Pan
    "The cellar holds more than barrels, friend. Keep your torch high and your wits higher.",                      // Cyla Ash
    "Barrels, rats, cobwebs, and the odd noise in the dark. I have stopped asking about the noise.",               // Maxim Crow
    "Everything in the cellar is counted twice, and I still find it short. Watch your step down there.",            // Remy Marl
    "Hee hee! Are you a hero? You do not look like a hero. Heroes have bigger hats.",                              // Marty
    "Shhh! We are playing hide and seek. Do not tell Marty where I am hiding.",                                     // Josh
    "The north road is long and the wolves are hungry. Keep your wits about you out there, traveller.",            // Brindle Guard
    "Beyond the east ridge the road is quiet, but quiet is not safe. Watch the shadows after dusk.",              // Brindle Guard
    "The old forest is no place for the careless. If you must go in, do not go in alone.",                        // Brindle Guard
    "Good bread, good company. What more does a body need?",                                                      // villager
    "Sit, sit. The baker will be round again before long.",                                                       // villager
    "They say the wolves came right up to the north fold last night.",                                            // villager
};

// where an NPC of this role stands
hz_internal b32 mv_npc_is_vendor(const MvNpcRow *r) { return r->vendor != 255u; }
hz_internal b32 mv_npc_talks(const MvNpcRow *r) { return r->kind != MV_NPC_HORSE; }

// the class an NPC teaches, or 0
hz_internal u32 mv_npc_teaches(const MvNpcRow *r) {
  if (r->kind != MV_NPC_TRAINER)
    return 0u;
  if (r->title[0] == 'W' && r->title[1] == 'a') // Warrior Teacher
    return MV_WARRIOR + 1u;
  if (r->title[0] == 'M' && r->title[1] == 'a') // Mage Teacher
    return MV_MAGE + 1u;
  return 0u;
}

hz_internal b32 mv_gossip_open(const MvApp *a) { return a->gossip && ecs_entity_is_alive(a->world, a->gossip); }

// the compass word for a bearing from `from` to `to`
hz_internal const char *mv_compass(v3 from, v3 to) {
  f32 dx = to.x - from.x, dz = to.z - from.z;
  f32 ang = m_atan2f(dx, dz) * (180.0f / M_PI); // 0 = +Z (north), 90 = +X (east)
  if (ang < 0.0f)
    ang += 360.0f;
  u32 k = (u32)((ang + 22.5f) / 45.0f) % 8u;
  hz_global const char *const names[8] = {"north", "north-east", "east", "south-east", "south", "south-west", "west", "north-west"};
  return names[k];
}

// the nearest NPC row of a destination kind to `me`, for the guard's directions
hz_internal u32 mv_dest_npc(u32 dest, v3 me) {
  u32 best = MV_NPC_COUNT;
  f32 best_d = 1.0e9f;
  for (u32 i = 0; i < MV_NPC_COUNT; i++) {
    const MvNpcRow *r = &mv_npcs[i];
    if (r->route != 255u && r->kind != MV_NPC_INN)
      continue;
    b32 ok = dest == MV_DEST_INN ? r->kind == MV_NPC_INN : dest == MV_DEST_VENDOR ? (mv_npc_is_vendor(r) && r->kind == MV_NPC_VENDOR) : mv_npc_teaches(r) != 0u;
    if (!ok)
      continue;
    f32 d = mv_flat_dist((v3){r->x, 0.0f, r->z}, me);
    if (d < best_d) {
      best_d = d;
      best = i;
    }
  }
  return best;
}

// metres to an NPC for talking: the flat distance, or out of reach when it stands on another floor
hz_internal f32 mv_talk_dist(v3 npc, v3 me) { return m_absf(npc.y - me.y) > 2.5f ? 1.0e9f : mv_flat_dist(npc, me); }

// main lane: the NPC's position this frame

// main lane: opens the gossip of `e`, or sets the red "too far" error and opens nothing
hz_internal void mv_npc_talk(MvApp *a, EcsEntity e, v3 me) {
  const MvNpcUnit *nu = e && ecs_entity_is_alive(a->world, e) ? ecs_component_get(a->world, e, MvNpcUnit) : NULL;
  if (!nu || !mv_npc_talks(&mv_npcs[nu->id % MV_NPC_COUNT]))
    return;
  v3 p;
  if (!mv_unit_pos(a, e, &p))
    return;
  if (e != a->target)
    a->vendor_open = false;
  a->target = e;
  if (mv_talk_dist(p, me) > MV_TALK_RANGE) {
    a->err_local = MV_ERR_TOO_FAR;
    a->gossip = 0;
    a->vendor_open = false;
    return;
  }
  a->gossip = e;
  a->gossip_page = MV_GOSSIP_MAIN;
  a->vendor_open = false;
}


// main lane: F. An NPC target in reach is talked to; else (none, a mob, a player, or the target out of reach) the nearest NPC within range in front, else the nearest within range on any side, else the far target says it is too far. Returns false when F was not for an NPC (a corpse to loot)
hz_internal b32 mv_interact_press(MvApp *a, v3 me, f32 yaw) {
  EcsEntity far_target = 0;
  if (a->target && ecs_entity_is_alive(a->world, a->target) && ecs_component_get(a->world, a->target, MvNpcUnit)) {
    const MvNpcUnit *nu = ecs_component_get(a->world, a->target, MvNpcUnit);
    if (!mv_npc_talks(&mv_npcs[nu->id % MV_NPC_COUNT]))
      return false;
    v3 tp;
    if (!mv_unit_pos(a, a->target, &tp) || mv_talk_dist(tp, me) <= MV_TALK_RANGE) {
      mv_npc_talk(a, a->target, me);
      return true;
    }
    far_target = a->target;
  }
  const MvMobUnit *mu = a->target && ecs_entity_is_alive(a->world, a->target) ? ecs_component_get(a->world, a->target, MvMobUnit) : NULL;
  v3 cp;
  if (mu && mu->state == MV_MOB_DEAD && mv_unit_pos(a, a->target, &cp) && mv_flat_dist(cp, me) <= MV_LOOT_RANGE + 1.0f)
    return false; // a corpse in reach is looted
  f32 fx = m_sinf(yaw), fz = m_cosf(yaw), best_d = 1.0e9f, near_d = 1.0e9f, far_d = 1.0e9f;
  EcsEntity best = 0, near_e = 0, far_e = 0;
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvNpcUnit)), it) {
    const MvNpcUnit *nu = ecs_iter_get_component(&it, MvNpcUnit, 0);
    for (i32 k = 0; k < it.count; k++) {
      if (!mv_npc_talks(&mv_npcs[nu[k].id % MV_NPC_COUNT]))
        continue;
      v3 p;
      if (!mv_unit_pos(a, it.entities[k], &p))
        continue;
      f32 dx = p.x - me.x, dz = p.z - me.z, d = mv_talk_dist(p, me);
      b32 ahead = d <= 0.01f || (dx * fx + dz * fz) / m_sqrtf(dx * dx + dz * dz + 1.0e-6f) >= 0.35f;
      if (ahead && d <= MV_TALK_RANGE && d < best_d) {
        best_d = d;
        best = it.entities[k];
      } else if (d <= MV_TALK_RANGE && d < near_d) { // in reach at any side: the nearest, when none is in front
        near_d = d;
        near_e = it.entities[k];
      } else if (ahead && d <= 3.0f * MV_TALK_RANGE && d < far_d) {
        far_d = d;
        far_e = it.entities[k];
      }
    }
  }
  if (best || near_e) {
    mv_npc_talk(a, best ? best : near_e, me);
    return true;
  }
  if (far_e || far_target) { // an NPC ahead, or the target, beyond reach
    a->err_local = MV_ERR_TOO_FAR;
    return true;
  }
  return false;
}

// the NPC under the pointer: a name plate, else the body at three heights; 0 for none
hz_internal EcsEntity mv_pick_npc(MvApp *a, const Camera *cam, v2 mouse, f32 w, f32 h) {
  for (u32 i = 0; i < a->plate_n; i++) {
    const v4 *r = &a->plate_rect[i];
    if (a->plate_ent[i] && ecs_entity_is_alive(a->world, a->plate_ent[i]) && ecs_component_get(a->world, a->plate_ent[i], MvNpcUnit) && mouse.x >= r->x && mouse.x <= r->z && mouse.y >= r->y &&
        mouse.y <= r->w)
      return a->plate_ent[i];
  }
  EcsEntity best = 0;
  f32 best_d = 40.0f;
  ecs_query_foreach(ecs_query(a->world, EcsIn(MvNpcUnit)), it) {
    const MvNpcUnit *units = ecs_iter_get_component(&it, MvNpcUnit, 0);
    for (i32 k = 0; k < it.count; k++) {
      if (!mv_npc_talks(&mv_npcs[units[k].id % MV_NPC_COUNT]))
        continue;
      v3 feet;
      if (!mv_unit_pos(a, it.entities[k], &feet))
        continue;
      for (u32 part = 0; part < 3u; part++) {
        v3 p = v3_add(feet, (v3){0.0f, part == 0u ? 1.0f : part == 1u ? 1.6f : 0.5f, 0.0f});
        v2 s;
        if (!mv_project(cam, p, w, h, &s) || !mv_world_seen(a, cam, p))
          continue;
        f32 d = m_sqrtf((s.x - mouse.x) * (s.x - mouse.x) + (s.y - mouse.y) * (s.y - mouse.y));
        if (d < best_d) {
          best_d = d;
          best = it.entities[k];
        }
      }
    }
  }
  return best;
}

// main lane, every frame: the window closes when its NPC is gone or the player has walked out of range
hz_internal void mv_gossip_update(MvApp *a, v3 me) {
  EcsEntity who = a->gossip ? a->gossip : a->vendor_open ? a->target : 0;
  if (!who)
    return;
  v3 p;
  if (!ecs_entity_is_alive(a->world, who) || !mv_unit_pos(a, who, &p) || mv_talk_dist(p, me) > MV_TALK_RANGE + 1.5f * MV_YD) {
    a->gossip = 0;
    a->vendor_open = false;
  }
}

hz_internal void mv_gossip_close(MvApp *a) {
  a->gossip = 0;
  a->vendor_open = false;
}

// one clickable line of a gossip window: true when it was clicked this frame
hz_internal b32 mv_gossip_option(MvApp *a, u32 id, String text) {
  b32 hit = false;
  ui_element({.id = ui_idi("MvGoss", id), .layout = {.sizing = {.width = ui_sizing_grow(0)}, .padding = {.left = 6, .right = 6, .top = 3, .bottom = 3}, .child_gap = 8}}) {
    b32 hot = ui_hovered();
    mv_line(STR_FROM_CSTR("*"), 14, (HzUIColor){255, 209, 0, 255});
    ui_text(mv_text(text), ui_text_config({.fontSize = 14, .textColor = hot ? (HzUIColor){255, 255, 255, 255} : (HzUIColor){225, 210, 160, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
    hit = hot && a->clicked;
  }
  return hit;
}

// the NPC's gossip window: portrait, name and title, the greeting, then the options of its role
hz_internal void mv_gossip_window(MvApp *a, Allocator *ta, f32 cw, f32 ch) {
  if (!mv_gossip_open(a))
    return;
  const MvNpcUnit *nu = ecs_component_get(a->world, a->gossip, MvNpcUnit);
  if (!nu)
    return;
  u32 npc_id = nu->id % MV_NPC_COUNT;
  const MvNpcRow *row = &mv_npcs[npc_id];
  const MvUnit *own = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvUnit) : NULL;
  ui_element({.id = ui_id("MvGossip"),
              .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                           .attach_points = {.element = UI_ATTACH_POINT_LEFT_TOP, .parent = UI_ATTACH_POINT_LEFT_TOP},
                           .offset = {0.05f * cw, 0.14f * ch}},
              .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(350.0f)}, .padding = {.left = 12, .right = 12, .top = 10, .bottom = 10}, .child_gap = 6},
              .background_color = {14, 16, 24, 240},
              .corner_radius = ui_corner_radius(4),
              .border = {.color = {200, 180, 110, 255}, .width = ui_border_all(1)}}) {
    ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_gap = 10, .child_alignment = {.y = UI_ALIGN_Y_CENTER}}}) {
      ui_element({.id = ui_id("MvGossipPortrait"),
                  .layout = {.layout_direction = UI_TOP_TO_BOTTOM, .sizing = {.width = ui_sizing_fixed(58), .height = ui_sizing_fixed(58)}, .child_alignment = {.x = UI_ALIGN_X_CENTER, .y = UI_ALIGN_Y_BOTTOM}},
                  .background_color = {40, 52, 70, 255},
                  .corner_radius = ui_corner_radius(4),
                  .border = {.color = {200, 180, 110, 255}, .width = ui_border_all(2)}}) {
        GpuTexture face = mv_portrait_npc(a->portraits, npc_id);
        if (handle_is_valid(HANDLE_CAST(HzHandle, face)))
          ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0), .height = ui_sizing_grow(0)}}, .background_color = {255, 255, 255, 255}, .image = {.texture = face}}) {}
      }
      ui_element({.layout = {.layout_direction = UI_TOP_TO_BOTTOM, .child_gap = 2}}) {
        mv_line(str_format(ta, "%", fmt_cstr(row->name)), 17, (HzUIColor){255, 209, 0, 255});
        if (row->title[0])
          mv_line(str_format(ta, "<%>", fmt_cstr(row->title)), 13, (HzUIColor){180, 190, 210, 255});
      }
    }
    u32 oid = 0;
    if (ecs_resource_get(a->world, MvSide)->flyff) {
      static const char *const field_notes[] = {
        "The little Aibatts south of town won't chase you until you hit them. Try one before you draw a crowd.",
        "Burudeng have a tough shell. Watch your target's level before you follow it away from the meadow.",
        "Want to try a larger pull? F9 opens the Assist practice field. Draw the Giggle Boxes together, then use Burst Crack.",
        "A Wooden Sword is enough to get started. Spend your stat points in Character Status each time you level.",
      };
      ui_text(mv_text(cstr_to_str(field_notes[npc_id % 4u])), ui_text_config({.fontSize = 14, .textColor = (HzUIColor){230, 230, 235, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
      if (mv_gossip_option(a, oid++, STR_FROM_CSTR("Back to the field.")))
        mv_gossip_close(a);
    } else if (a->gossip_page == MV_GOSSIP_MAIN) {
      ui_text(mv_text(cstr_to_str(mv_greetings[npc_id])), ui_text_config({.fontSize = 14, .textColor = (HzUIColor){230, 230, 235, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
      if (mv_npc_is_vendor(row) && mv_gossip_option(a, oid++, STR_FROM_CSTR("Let me browse your goods."))) {
        a->gossip = 0;
        a->vendor_open = true;
        return;
      }
      if (mv_npc_teaches(row) && mv_gossip_option(a, oid++, STR_FROM_CSTR("I seek training.")))
        a->gossip_page = MV_GOSSIP_TRAIN;
      if (row->kind == MV_NPC_GUARD && mv_gossip_option(a, oid++, STR_FROM_CSTR("Where is...?")))
        a->gossip_page = MV_GOSSIP_WHERE;
      const MvPurse *purse = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvPurse) : NULL;
      for (u32 q = 0; q < MV_QUEST_COUNT && purse && own; q++) { // the giver's quests: ! to take, ? to hand in
        const MvQuestRow *qr = &mv_quests[q];
        u32 st = purse->quest_state[q];
        if (qr->giver != npc_id || st == MV_QUEST_DONE || (st == MV_QUEST_NONE && own->level < qr->min_level))
          continue;
        String label = str_format(ta, "% %%", fmt_cstr(st == MV_QUEST_NONE ? "(!)" : "(?)"), fmt_cstr(qr->title),
                                  fmt_cstr(st == MV_QUEST_TAKEN ? " (in progress)" : st == MV_QUEST_MET ? " (complete)" : ""));
        if (mv_gossip_option(a, oid++, label)) {
          a->gossip_page = MV_GOSSIP_QUEST;
          a->gossip_quest = q;
        }
      }
      if (mv_gossip_option(a, oid++, STR_FROM_CSTR("Goodbye."))) {
        mv_gossip_close(a);
        return;
      }
    } else if (a->gossip_page == MV_GOSSIP_WHERE) {
      ui_text(mv_text(STR_FROM_CSTR("Where would you like to go?")), ui_text_config({.fontSize = 14, .textColor = (HzUIColor){230, 230, 235, 255}}));
      if (mv_gossip_option(a, oid++, STR_FROM_CSTR("The inn."))) {
        a->gossip_page = MV_GOSSIP_ANSWER;
        a->gossip_dest = MV_DEST_INN;
      }
      if (mv_gossip_option(a, oid++, STR_FROM_CSTR("A vendor."))) {
        a->gossip_page = MV_GOSSIP_ANSWER;
        a->gossip_dest = MV_DEST_VENDOR;
      }
      if (mv_gossip_option(a, oid++, STR_FROM_CSTR("A trainer."))) {
        a->gossip_page = MV_GOSSIP_ANSWER;
        a->gossip_dest = MV_DEST_TRAINER;
      }
      if (mv_gossip_option(a, oid++, STR_FROM_CSTR("Never mind.")))
        a->gossip_page = MV_GOSSIP_MAIN;
    } else if (a->gossip_page == MV_GOSSIP_QUEST) {
      const MvPurse *purse = a->own_entity ? ecs_component_get(a->world, a->own_entity, MvPurse) : NULL;
      u32 q = a->gossip_quest % MV_QUEST_COUNT, st = purse ? purse->quest_state[q] : MV_QUEST_DONE;
      const MvQuestRow *qr = &mv_quests[q];
      mv_line(str_format(ta, "%", fmt_cstr(qr->title)), 16, (HzUIColor){255, 209, 0, 255});
      String body = st == MV_QUEST_MET ? cstr_to_str(qr->thanks) : st == MV_QUEST_TAKEN ? STR_FROM_CSTR("Have you done what I asked of you?") : cstr_to_str(qr->text);
      ui_text(mv_text(body), ui_text_config({.fontSize = 14, .textColor = (HzUIColor){230, 230, 235, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
      mv_line(str_format(ta, "%: %/%", fmt_cstr(qr->goal), fmt_u32(purse ? purse->quest_kills[q] : 0u), fmt_u32(qr->need)), 14, (HzUIColor){200, 200, 120, 255});
      mv_line(str_format(ta, "Rewards: % experience, %", fmt_u32(qr->xp), fmt_str(mv_money(ta, qr->copper))), 13, (HzUIColor){150, 220, 150, 255});
      if (st == MV_QUEST_NONE && mv_gossip_option(a, oid++, STR_FROM_CSTR("Accept"))) {
        a->cmd.trade_op = MV_TRADE_QUEST_ACCEPT;
        a->cmd.trade_arg = q;
        mv_gossip_close(a);
        return;
      }
      if (st == MV_QUEST_MET && mv_gossip_option(a, oid++, STR_FROM_CSTR("Complete Quest"))) {
        a->cmd.trade_op = MV_TRADE_QUEST_DONE;
        a->cmd.trade_arg = q;
        mv_gossip_close(a);
        return;
      }
      if (mv_gossip_option(a, oid++, st == MV_QUEST_NONE ? STR_FROM_CSTR("Decline") : STR_FROM_CSTR("Back.")))
        a->gossip_page = MV_GOSSIP_MAIN;
    } else if (a->gossip_page == MV_GOSSIP_ANSWER) {
      String ans = STR_FROM_CSTR("I cannot say.");
      u32 d = mv_dest_npc(a->gossip_dest, a->own_last);
      const char *what = a->gossip_dest == MV_DEST_INN ? "The Hearth and Kettle inn" : a->gossip_dest == MV_DEST_VENDOR ? "The nearest merchant" : "The nearest trainer";
      if (d < MV_NPC_COUNT) {
        v3 at = {mv_npcs[d].x, 0.0f, mv_npcs[d].z};
        ans = str_format(ta, "% is % yards %. Look for %, the %.", fmt_cstr(what), fmt_u32((u32)(mv_flat_dist(at, a->own_last) / MV_YD + 0.5f)), fmt_cstr(mv_compass(a->own_last, at)),
                         fmt_cstr(mv_npcs[d].name), fmt_cstr(mv_npcs[d].title));
      }
      ui_text(mv_text(ans), ui_text_config({.fontSize = 14, .textColor = (HzUIColor){230, 230, 235, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
      if (mv_gossip_option(a, oid++, STR_FROM_CSTR("Thank you.")))
        mv_gossip_close(a);
    } else {
      u32 teach = mv_npc_teaches(row) - 1u;
      b32 mine = own && own->class_id == teach;
      ui_text(mv_text(mine ? STR_FROM_CSTR("These are the skills I can teach you.") : STR_FROM_CSTR("I have nothing to teach your class.")),
              ui_text_config({.fontSize = 14, .textColor = (HzUIColor){230, 230, 235, 255}, .wrapMode = UI_TEXT_WRAP_WORDS}));
      for (u32 ab = 1; ab < MV_AB_AUTO && mine; ab++) {
        const MvAbilityDef *d = &mv_abilities[ab];
        if (d->class_id != teach)
          continue;
        b32 known = own->level >= d->level;
        ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}, .child_gap = 8}}) {
          mv_line(str_format(ta, "%", fmt_cstr(d->name)), 14, known ? (HzUIColor){120, 230, 120, 255} : (HzUIColor){255, 90, 80, 255});
          ui_element({.layout = {.sizing = {.width = ui_sizing_grow(0)}}}) {}
          mv_line(known ? STR_FROM_CSTR("Known") : str_format(ta, "Level %", fmt_u32(d->level)), 13, (HzUIColor){200, 200, 210, 255});
        }
      }
      if (mv_gossip_option(a, oid++, STR_FROM_CSTR("Back.")))
        a->gossip_page = MV_GOSSIP_MAIN;
    }
  }
}
