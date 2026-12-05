#ifndef FLYFF_BUILD_UI_H
#define FLYFF_BUILD_UI_H

// Window glue for stat points, skill points and Buff Pang: hit-tests the native controls of APP_CHARACTER3,
// APP_SKILL3, APP_STATE_CONFIRM and APP_QUEITMWARNING, draws their text, and reports parity fields.
// Include after guide_applets.h and play_sim.h.

#include "lib/string_builder.h"
#include "stats.h"
#include "skills.h"
#include "buffs.h"

typedef struct {
  FfStatStage stats;
  FfSkills skills;
  FfPlayBuffs buffs;
  b32 character_open, skill_open;
  FfTownAsks *asks; // spending goes to the server, which answers with the character
  i32 place;        // a skill icon double-clicked for the Action Slot: its job skill + 1
  i32 click_icon;   // the icon the last click focused, + 1
  i32 drag;         // a learned skill's icon pressed and held: its job skill + 1
  i32 drop;         // a skill icon let go away from where it was pressed: its job skill + 1, at drop_at
  f32 drag_at[2], drop_at[2];
  f32 time, click_time;
} FfBuild;

static const char *const ff_build_stat_names[FF_STAT_COUNT] = {"STR", "STA", "DEX", "INT"};
static const char *const ff_build_skill_buttons[4] = {"WIDC_BUTTON1", "WIDC_BUTTON2", "WIDC_BUTTON3", "WIDC_BUTTON4"};
static const char *const ff_build_skill_captions[4] = {"+", "-", "Reset", "Finish"};

static i32 ff_build_stat_base(const FfPlay *p, i32 stat) {
  return stat == FF_STAT_STR ? p->strength : stat == FF_STAT_STA ? p->stamina : stat == FF_STAT_DEX ? p->dexterity : p->intelligence;
}

// the panel prints GetStr()..GetInt(), blue when buffed above m_nStr..m_nInt, red below (WndField.cpp:3207)
static i32 ff_build_stat_value(const FfPlay *p, i32 stat) {
  return ff_play_stat(p, stat);
}

static i32 ff_build_window(const char *symbol) {
  for (i32 i = 0; i < FF_APPLET_WINDOW_COUNT; ++i)
    if (!ff_applet_strcmp(ff_applet_windows[i].symbol, symbol)) return ff_applet_windows[i].id;
  return -1;
}

// CWndCharInfo::OnInitialUpdate (WndField.cpp:3482): 14x16 plus and minus at x 128 and 144, rows 15 apart,
// Apply and Reset 36 below Int; the child's origin in APP_CHARACTER3 is measured from the S602 reference clicks
static FfAppletRect ff_build_stat_rect(i32 id) {
  if (id == 112) return (FfAppletRect){31, 283, 50, 22};
  if (id == 113) return (FfAppletRect){109, 283, 50, 22};
  if (id < 101 || id > 111 || (id - 101) % 3 == 2) return (FfAppletRect){0};
  return (FfAppletRect){139 + ((id - 101) % 3) * 16, 204 + ((id - 101) / 3) * 15, 14, 16};
}

static FfAppletRect ff_build_control(FfAppletRect f, i32 window, const char *symbol) {
  const FfAppletControl *c = ff_applet_control(window, symbol);
  return c ? ff_applet_at(f, c->rect.x, c->rect.y, c->rect.w, c->rect.h) : (FfAppletRect){0};
}

typedef struct {
  const char *symbol;
  i32 x, y;
} FfBuildExpertIcon;

// GetSkillPoint's nRectX and nRectY for the first jobs' skills (WndField.cpp:7155-7205)
static const FfBuildExpertIcon ff_build_expert_icons[] = {
  {"SI_MER_ONE_SPLMASH", 34, 109},         {"SI_MER_SHIELD_PROTECTION", 34, 161},
  {"SI_MER_ONE_KEENWHEEL", 84, 97},        {"SI_MER_ONE_BLOODYSTRIKE", 84, 123},
  {"SI_MER_SHIELD_PANBARRIER", 84, 149},   {"SI_MER_SUP_IMPOWERWEAPON", 84, 175},
  {"SI_MER_ONE_BLINDSIDE", 134, 97},       {"SI_MER_ONE_REFLEXHIT", 134, 123},
  {"SI_MER_ONE_SNEAKER", 134, 149},        {"SI_MER_SUP_SMITEAXE", 134, 175},
  {"SI_MER_SUP_BLAZINGSWORD", 134, 201},   {"SI_MER_ONE_SPECIALHIT", 184, 97},
  {"SI_MER_ONE_GUILOTINE", 184, 123},      {"SI_MER_SUP_AXEMASTER", 184, 175},
  {"SI_MER_SUP_SWORDMASTER", 184, 201},    {"SI_ASS_HEAL_HEALING", 18, 135},
  {"SI_ASS_HEAL_PATIENCE", 64, 109},       {"SI_ASS_CHEER_QUICKSTEP", 64, 135},
  {"SI_ASS_CHEER_MENTALSIGN", 64, 161},    {"SI_ASS_KNU_TAMPINGHOLE", 64, 187},
  {"SI_ASS_HEAL_RESURRECTION", 110, 109},  {"SI_ASS_CHEER_HASTE", 110, 135},
  {"SI_ASS_CHEER_HEAPUP", 110, 161},       {"SI_ASS_CHEER_STONEHAND", 110, 187},
  {"SI_ASS_CHEER_CIRCLEHEALING", 156, 109}, {"SI_ASS_CHEER_CATSREFLEX", 156, 135},
  {"SI_ASS_CHEER_BEEFUP", 156, 161},       {"SI_ASS_KNU_BURSTCRACK", 156, 187},
  {"SI_ASS_HEAL_PREVENTION", 202, 109},    {"SI_ASS_CHEER_CANNONBALL", 202, 135},
  {"SI_ASS_CHEER_ACCURACY", 202, 161},     {"SI_ASS_KNU_POWERFIST", 202, 187},
};

// CWndSkillTreeEx::GetSkillPoint (WndField.cpp:7131-7303): the Vagrant icon is its custom control, one pixel lower;
// a first job's is 24 square at nRectX less nExpertGapX 9 and nRectY less nExpertGapY 90 from WIDC_STATIC5's
// corner, shown only on the character's own job's page (InitItem, WndField.cpp:6695-6760)
static FfAppletRect ff_build_skill_icon(FfAppletRect f, i32 window, i32 i, i32 job) {
  const FfJobSkill *k = &ff_job_skills[i];
  if (k->icon) {
    FfAppletRect r = ff_build_control(f, window, k->icon);
    r.y += 1;
    r.h -= 1;
    return r;
  }
  const FfAppletControl *page = ff_applet_control(window, "WIDC_STATIC5");
  if (k->kind != FF_JTYPE_EXPERT || k->job != job || !page) return (FfAppletRect){0};
  for (u32 n = 0; n < ARRAY_SIZE(ff_build_expert_icons); ++n)
    if (cstr_equal((CString)ff_build_expert_icons[n].symbol, (CString)k->symbol))
      return ff_applet_at(f, page->rect.x + ff_build_expert_icons[n].x - 9,
                          page->rect.y + ff_build_expert_icons[n].y - 90, 24, 24);
  return (FfAppletRect){0};
}

static void ff_build_center(FfApplets *a, i32 id) {
  i32 slot = ff_applet_slot(id);
  if (slot < 0) return;
  a->pos[slot][0] = (a->vp[0] - (f32)ff_applet_windows[slot].w) * .5f;
  a->pos[slot][1] = (a->vp[1] - (f32)ff_applet_windows[slot].h) * .5f;
  ff_applets_open(a, id);
}

static b32 ff_build_hit(FfAppletRect r, f32 x, f32 y) { return r.w > 0 && ff_applet_inside(r, x, y); }

static void ff_build_answer(FfBuild *b, FfApplets *a, FfPlay *p, i32 slot, b32 yes) {
  const FfAppletWindow *win = &ff_applet_windows[slot];
  b32 stats = !ff_applet_strcmp(win->symbol, "APP_STATE_CONFIRM");
  b32 tree = !stats && b->skills.close_tree;
  b32 ok;
  if (b->asks && stats) {
    i32 add[FF_STAT_COUNT] = {0};
    ok = ff_stats_take(&b->stats, yes, add);
    if (ok) ff_town_ask(b->asks, FF_REQ_STATS, (u32)add[0], (u32)add[1], (u32)add[2], (u32)add[3]);
  } else if (b->asks) {
    ok = ff_skills_take(&b->skills, yes);
    // the raised skills in tree order, eight to a request, so each prerequisite lands with or before its skill
    u32 word[4] = {0}, n = 0;
    for (i32 i = 0; ok && i < FF_JOB_SKILL_COUNT; ++i) {
      if (b->skills.staged[i] == b->skills.level[i]) continue;
      word[n / 2] |= ff_skill_half(i, b->skills.staged[i]) << (16 * (n % 2));
      if (++n < 8 && i + 1 < FF_JOB_SKILL_COUNT) continue;
      ff_town_ask(b->asks, FF_REQ_SKILLS, word[0], word[1], word[2], word[3]);
      word[0] = word[1] = word[2] = word[3] = 0, n = 0;
    }
    if (n) ff_town_ask(b->asks, FF_REQ_SKILLS, word[0], word[1], word[2], word[3]);
  } else ok = stats ? ff_stats_confirm(&b->stats, p, yes) : ff_skills_confirm(&b->skills, p, yes);
  log_info("Flaris: % % %", fmt_cstr(win->symbol), fmt_cstr(yes ? "yes" : "no"), fmt_cstr(ok ? "applied" : "not applied"));
  ff_applets_close(a, win->id);
  if (tree) ff_applets_close(a, ff_build_window("APP_SKILL3"));
}

// one left press over the top window; true when a build control took it
static b32 ff_build_click(FfBuild *b, FfApplets *a, FfPlay *p, f32 x, f32 y) {
  i32 slot = ff_applet_top(a, x, y);
  if (slot < 0) return false;
  i32 id = ff_applet_windows[slot].id;
  const char *sym = ff_applet_windows[slot].symbol;
  FfAppletRect f = ff_applet_frame(a, slot);
  if (!ff_applet_strcmp(sym, "APP_CHARACTER3")) {
    for (i32 button = 101; button <= 113; ++button) {
      FfAppletRect r = ff_build_stat_rect(button);
      if (!ff_build_hit(ff_applet_at(f, r.x, r.y, r.w, r.h), x, y)) continue;
      b32 ok;
      if (button == 112) {
        ok = ff_stats_apply(&b->stats);
        if (ok) ff_build_center(a, ff_build_window("APP_STATE_CONFIRM"));
      } else if (button == 113) {
        ff_stats_reset(&b->stats);
        ok = true;
      } else if ((button - 101) % 3 == 0) ok = ff_stats_plus(&b->stats, p, (button - 101) / 3);
      else ok = ff_stats_minus(&b->stats, (button - 101) / 3);
      log_info("Flaris: character button % %", fmt_i32(button), fmt_cstr(ok ? "taken" : "ignored"));
      return true;
    }
    return false;
  }
  if (!ff_applet_strcmp(sym, "APP_STATE_CONFIRM") || !ff_applet_strcmp(sym, "APP_QUEITMWARNING")) {
    b32 stats = sym[4] == 'S';
    b32 yes = ff_build_hit(ff_build_control(f, id, stats ? "WIDC_YES" : "WIDC_BTN_YES"), x, y);
    b32 no = ff_build_hit(ff_build_control(f, id, stats ? "WIDC_NO" : "WIDC_BTN_NO"), x, y);
    if (!yes && !no) return false;
    ff_build_answer(b, a, p, slot, yes);
    return true;
  }
  if (ff_applet_strcmp(sym, "APP_SKILL3")) return false;
  FfSkills *sk = &b->skills;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i)
    if (ff_build_hit(ff_build_skill_icon(f, id, i, p->job), x, y)) {
      // an icon is picked up to drag onto the taskbar, which takes a learned skill only (CWndSkillTreeEx::OnMouseMove,
      // WndField.cpp:7397-7421; SetForbid, WndTaskBar.cpp:1917-1924)
      if (sk->level[i] >= 1) b->drag = i + 1, b->drag_at[0] = x, b->drag_at[1] = y;
      b32 ok = ff_skills_select(sk, p, i);
      log_info("Flaris: skill icon % %", fmt_cstr(ff_job_skills[i].symbol), fmt_cstr(ok ? "focused" : "refused"));
      // a second click within the double-click time puts it in the Action Slot (OnLButtonDblClk, WndField.cpp:8337-8346)
      b32 twice = b->click_icon == i + 1 && b->time - b->click_time < 0.5f;
      if (ok && twice) b->place = i + 1;
      b->click_icon = twice ? 0 : i + 1;
      b->click_time = b->time;
      return true;
    }
  b32 close = ff_build_hit(ff_applet_close_rect(f), x, y);
  if (close || ff_build_hit(ff_build_control(f, id, "WIDC_BUTTON4"), x, y)) {
    if (ff_skills_finish(sk, p, close)) ff_build_center(a, ff_build_window("APP_QUEITMWARNING"));
    return !close || sk->warning;
  }
  b32 plus = ff_build_hit(ff_build_control(f, id, "WIDC_BUTTON1"), x, y);
  b32 minus = ff_build_hit(ff_build_control(f, id, "WIDC_BUTTON2"), x, y);
  if (plus || minus) {
    b32 ok = plus ? ff_skills_plus(sk, p) : ff_skills_minus(sk, p);
    log_info("Flaris: skill % % (% points staged left)", fmt_cstr(plus ? "plus" : "minus"),
             fmt_cstr(ok ? "taken" : "ignored"), fmt_i32(sk->points));
    return true;
  }
  if (ff_build_hit(ff_build_control(f, id, "WIDC_BUTTON3"), x, y)) {
    ff_skills_reset(sk, p);
    return true;
  }
  return false;
}

// per frame, before the applets take input: window open edges reset the staging, closed dialogs answer no
static void ff_build_input(FfBuild *b, FfApplets *a, FfPlay *p, InputSystem *in, f32 dt, b32 clicks) {
  b->time += dt;
  if (!p->remote) ff_buffs_tick(&b->buffs, p, dt);
  b32 character = ff_applet_find_open(a, ff_build_window("APP_CHARACTER3"), NULL) >= 0;
  b32 skill = ff_applet_find_open(a, ff_build_window("APP_SKILL3"), NULL) >= 0;
  if (character && !b->character_open) {
    // CWndCharacter::Initialize creates the window at CPoint(0, 0) (WndField.cpp:4303; S602 trace windows.rects)
    i32 slot = ff_applet_slot(ff_build_window("APP_CHARACTER3"));
    a->pos[slot][0] = a->pos[slot][1] = 0;
    ff_stats_open(&b->stats);
  }
  if (skill && !b->skill_open) {
    // the reference opens APP_SKILL3 against the right edge at y 192 (S558 trace windows.rects)
    i32 slot = ff_applet_slot(ff_build_window("APP_SKILL3"));
    a->pos[slot][0] = a->vp[0] - (f32)ff_applet_windows[slot].w;
    a->pos[slot][1] = m_maxf(0, m_minf(192, a->vp[1] - (f32)ff_applet_windows[slot].h));
    ff_skills_open(&b->skills, p);
  }
  b->character_open = character;
  b->skill_open = skill;
  if (b->stats.confirm && ff_applet_find_open(a, ff_build_window("APP_STATE_CONFIRM"), NULL) < 0)
    ff_stats_confirm(&b->stats, p, false);
  if (b->skills.warning && ff_applet_find_open(a, ff_build_window("APP_QUEITMWARNING"), NULL) < 0) {
    if (b->skills.close_tree) ff_applets_close(a, ff_build_window("APP_SKILL3"));
    ff_skills_confirm(&b->skills, p, false);
  }
  if (clicks && in->buttons[MOUSE_LEFT].pressed_this_frame && ff_build_click(b, a, p, in->mouse_pos.x, in->mouse_pos.y))
    in->buttons[MOUSE_LEFT].pressed_this_frame = false;
  if (b->drag && (in->buttons[MOUSE_LEFT].released_this_frame || !in->buttons[MOUSE_LEFT].is_pressed)) {
    f32 dx = in->mouse_pos.x - b->drag_at[0], dy = in->mouse_pos.y - b->drag_at[1];
    if (dx * dx + dy * dy > 16) b->drop = b->drag, b->drop_at[0] = in->mouse_pos.x, b->drop_at[1] = in->mouse_pos.y;
    b->drag = 0;
  }
}

// CWndTaskBar::OnDropIcon: a skill let go over a taskbar slot becomes the slot's SHORTCUT_SKILL (WndTaskBar.cpp:
// 1871-1994)
static void ff_build_drop(FfBuild *b, FfPlayHud *hud, f32 w, f32 h) {
  if (!b->drop) return;
  for (i32 i = 0; i < (i32)ARRAY_SIZE(hud->taskbar[0]); ++i)
    if (ff_applet_inside(ff_item_task_slot(i, w, h), b->drop_at[0], b->drop_at[1]))
      hud->taskbar[hud->page][i] = FF_TASKBAR_SKILL | (u32)b->drop;
  b->drop = 0;
}

static i16 ff_build_z(const FfApplets *a, i32 slot) {
  for (i32 i = 0; i < a->depth; ++i)
    if (a->order[i] == slot) return (i16)(FF_APPLET_Z + 2 + i * 4 + 3);
  return (i16)FF_APPLET_Z;
}

static void ff_build_text(FfAppletRect r, String s, b32 hot, i16 z) {
  ff_applet_label(r, s, 12, hot ? (HzUIColor){255,214,90,255} : (HzUIColor){236,232,222,255}, z);
}

// the solo list as the buff window shows it
static FfTownBuffView ff_build_buff_view(const FfPlayBuffs *bs) {
  FfTownBuffView v = {0};
  for (i32 i = 0; i < bs->count && v.count < FF_TOWN_BUFFS; ++i)
    v.row[v.count] = bs->items[i].spec, v.remaining_ms[v.count++] = ff_buff_remain(bs, &bs->items[i]);
  return v;
}

static void ff_build_draw(const FfBuild *b, const FfApplets *a, const FfPlay *p, const FfTownBuffView *buffs) {
  Allocator ta = FF_APPLET_ALLOC();
  FfAppletRect f;
  i32 slot = ff_applet_find_open(a, ff_build_window("APP_CHARACTER3"), &f);
  if (slot >= 0) {
    i16 z = ff_build_z(a, slot);
    ff_build_text(ff_applet_at(f, 20, 188, 170, 14),
                  str_format(&ta, "Stat points %", fmt_i32(p->stat_points - ff_stats_staged(&b->stats))), false, z);
    for (i32 i = 0; i < FF_STAT_COUNT; ++i) {
      i32 value = ff_build_stat_value(p, i), base = ff_build_stat_base(p, i);
      HzUIColor color = b->stats.count[i] > 0 ? (HzUIColor){255,214,90,255} : value > base ? (HzUIColor){120,170,255,255}
                      : value < base ? (HzUIColor){255,90,90,255} : (HzUIColor){236,232,222,255};
      ff_applet_label(ff_applet_at(f, 20, 204 + i * 15, 110, 16),
                      b->stats.count[i] ? str_format(&ta, "%  %  +%", fmt_cstr(ff_build_stat_names[i]), fmt_i32(value),
                                                     fmt_i32(b->stats.count[i]))
                                        : str_format(&ta, "%  %", fmt_cstr(ff_build_stat_names[i]), fmt_i32(value)),
                      12, color, z);
      FfAppletRect plus = ff_build_stat_rect(101 + i * 3), minus = ff_build_stat_rect(102 + i * 3);
      ff_build_text(ff_applet_at(f, plus.x + 3, plus.y, plus.w, plus.h), STR_FROM_CSTR("+"), false, z);
      ff_build_text(ff_applet_at(f, minus.x + 4, minus.y, minus.w, minus.h), STR_FROM_CSTR("-"), false, z);
    }
    FfAppletRect apply = ff_build_stat_rect(112), reset = ff_build_stat_rect(113);
    ff_build_text(ff_applet_at(f, apply.x + 8, apply.y + 3, apply.w, 16), STR_FROM_CSTR("Apply"), ff_stats_staged(&b->stats) > 0, z);
    ff_build_text(ff_applet_at(f, reset.x + 8, reset.y + 3, reset.w, 16), STR_FROM_CSTR("Reset"), false, z);
  }
  slot = ff_applet_find_open(a, ff_build_window("APP_SKILL3"), &f);
  if (slot >= 0) {
    i16 z = ff_build_z(a, slot);
    i32 id = ff_applet_windows[slot].id;
    ff_build_text(ff_applet_at(f, 16, 44, 40, 14), str_format(&ta, "%", fmt_i32(b->skills.points)), false, z);
    for (i32 i = 0; i < 4; ++i) {
      FfAppletRect r = ff_build_control(f, id, ff_build_skill_buttons[i]);
      if (r.w) ff_build_text(ff_applet_at(r, i < 2 ? 4 : 14, 1, r.w, 16), cstr_to_str(ff_build_skill_captions[i]), false, z);
    }
    for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
      FfAppletRect r = ff_build_skill_icon(f, id, i, p->job);
      if (!r.w) continue;
      b32 usable = ff_skills_check(&b->skills, p, i);
      HzUIColor name = b->skills.focus == i + 1 ? (HzUIColor){255,214,90,255} : (HzUIColor){236,232,222,255};
      String level = usable ? str_format(&ta, "Lv %", fmt_i32(b->skills.staged[i]))
                            : str_format(&ta, "L%+", fmt_i32(ff_job_skills[i].req_level));
      // a first job's icons stand 26 apart: the name and level go inside the icon's square
      b32 page = !ff_job_skills[i].icon;
      ff_applet_label(page ? ff_applet_at(r, -10, 0, 44, 12) : ff_applet_at(r, -12, -14, 50, 12),
                      ff_hud_skill_label((u32)i), page ? 9 : 10, name, z);
      ff_build_text(page ? ff_applet_at(r, 0, 12, 40, 12) : ff_applet_at(r, 0, 24, 40, 14), level,
                    b->skills.staged[i] > b->skills.level[i], z);
    }
  }
  slot = ff_applet_find_open(a, ff_build_window("APP_STATE_CONFIRM"), &f);
  if (slot >= 0) {
    i16 z = ff_build_z(a, slot);
    const FfStatStage *c = &b->stats;
    ff_build_text(ff_applet_at(f, 16, 34, f.w - 32, 16),
                  str_format(&ta, "Apply STR +% STA +% DEX +% INT +%?", fmt_i32(c->count[0]), fmt_i32(c->count[1]),
                             fmt_i32(c->count[2]), fmt_i32(c->count[3])), false, z);
    ff_build_text(ff_applet_at(ff_build_control(f, ff_applet_windows[slot].id, "WIDC_YES"), 24, 2, 40, 16), STR_FROM_CSTR("Yes"), false, z);
    ff_build_text(ff_applet_at(ff_build_control(f, ff_applet_windows[slot].id, "WIDC_NO"), 26, 2, 40, 16), STR_FROM_CSTR("No"), false, z);
  }
  slot = ff_applet_find_open(a, ff_build_window("APP_QUEITMWARNING"), &f);
  if (slot >= 0) {
    i16 z = ff_build_z(a, slot);
    ff_build_text(ff_applet_at(f, 80, 40, f.w - 96, 16), STR_FROM_CSTR("Spend the staged skill points?"), false, z);
    ff_build_text(ff_applet_at(ff_build_control(f, ff_applet_windows[slot].id, "WIDC_BTN_YES"), 24, 2, 40, 16), STR_FROM_CSTR("Yes"), false, z);
    ff_build_text(ff_applet_at(ff_build_control(f, ff_applet_windows[slot].id, "WIDC_BTN_NO"), 26, 2, 40, 16), STR_FROM_CSTR("No"), false, z);
  }
  for (u32 i = 0; i < buffs->count; ++i) {
    u32 left = buffs->remaining_ms[i] / 1000;
    ff_build_text((FfAppletRect){8, 118 + 14 * (i32)i, 220, 14},
                  str_format(&ta, "% %m %s", fmt_cstr(buffs->row[i]->name), fmt_u32(left / 60), fmt_u32(left % 60)), false,
                  (i16)(FF_APPLET_Z + 1));
  }
}

// ---------- parity ----------

// player.buffs sorted by symbol and player.buff_remaining_ms, as the client buff window computes them
static void ff_build_parity_buffs(StringBuilder *sb, const FfTownBuffView *bs) {
  Allocator ta = FF_APPLET_ALLOC();
  i32 *order = ALLOC_ARRAY(&ta, i32, FF_TOWN_BUFFS);
  for (i32 i = 0; i < (i32)bs->count; ++i) {
    i32 j = i;
    for (; j > 0 && cstr_compare(bs->row[order[j - 1]]->symbol, bs->row[i]->symbol) > 0; --j) order[j] = order[j - 1];
    order[j] = i;
  }
  sb_append(sb, "\"buffs\":[");
  for (i32 i = 0; i < (i32)bs->count; ++i) sb_append_format(sb, "%\"%\"", fmt_cstr(i ? "," : ""), fmt_cstr(bs->row[order[i]]->symbol));
  sb_append(sb, "],\"buff_remaining_ms\":{");
  for (i32 i = 0; i < (i32)bs->count; ++i)
    sb_append_format(sb, "%\"%\":%", fmt_cstr(i ? "," : ""), fmt_cstr(bs->row[order[i]]->symbol), fmt_u32(bs->remaining_ms[order[i]]));
  sb_append(sb, "},");
}

static void ff_build_parity_skills(StringBuilder *sb, const FfSkills *sk) {
  sb_append(sb, "skills {");
  // the Vagrant page and every learned first-job skill
  b32 first = true;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    if (!ff_job_skills[i].icon && !sk->level[i]) continue;
    sb_append_format(sb, "%\"%\":%", fmt_cstr(first ? "" : ","), fmt_cstr(ff_job_skills[i].symbol),
                     fmt_i32(sk->level[i]));
    first = false;
  }
  sb_append(sb, "}");
}

static void ff_build_parity_rect(StringBuilder *sb, b32 *first, String key, FfAppletRect r) {
  if (r.w <= 0) return;
  sb_append_format(sb, "%\"%\":[%,%,%,%]", fmt_cstr(*first ? "" : ","), fmt_str(key), fmt_i32(r.x), fmt_i32(r.y),
                   fmt_i32(r.w), fmt_i32(r.h));
  *first = false;
}

// ui.controls: screen rects of the build controls the runner aims at ("APP_CHARACTER3.101", "APP_SKILL3.icon:SI_*")
static void ff_build_parity_controls(StringBuilder *sb, const FfApplets *a, i32 job) {
  Allocator ta = FF_APPLET_ALLOC();
  b32 first = true;
  FfAppletRect f;
  sb_append(sb, ",\"controls\":{");
  if (ff_applet_find_open(a, ff_build_window("APP_CHARACTER3"), &f) >= 0)
    for (i32 id = 101; id <= 113; ++id) {
      FfAppletRect r = ff_build_stat_rect(id);
      if (r.w) ff_build_parity_rect(sb, &first, str_format(&ta, "APP_CHARACTER3.%", fmt_i32(id)),
                                    ff_applet_at(f, r.x, r.y, r.w, r.h));
    }
  i32 slot = ff_applet_find_open(a, ff_build_window("APP_SKILL3"), &f);
  if (slot >= 0) {
    i32 id = ff_applet_windows[slot].id;
    for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i)
      ff_build_parity_rect(sb, &first, str_format(&ta, "APP_SKILL3.icon:%", fmt_cstr(ff_job_skills[i].symbol)),
                           ff_build_skill_icon(f, id, i, job));
    ff_build_parity_rect(sb, &first, STR_FROM_CSTR("APP_SKILL3.plus"), ff_build_control(f, id, "WIDC_BUTTON1"));
    ff_build_parity_rect(sb, &first, STR_FROM_CSTR("APP_SKILL3.minus"), ff_build_control(f, id, "WIDC_BUTTON2"));
    ff_build_parity_rect(sb, &first, STR_FROM_CSTR("APP_SKILL3.reset"), ff_build_control(f, id, "WIDC_BUTTON3"));
    ff_build_parity_rect(sb, &first, STR_FROM_CSTR("APP_SKILL3.ok"), ff_build_control(f, id, "WIDC_BUTTON4"));
  }
  slot = ff_applet_find_open(a, ff_build_window("APP_STATE_CONFIRM"), &f);
  if (slot >= 0) {
    ff_build_parity_rect(sb, &first, STR_FROM_CSTR("APP_STATE_CONFIRM.WIDC_YES"), ff_build_control(f, ff_applet_windows[slot].id, "WIDC_YES"));
    ff_build_parity_rect(sb, &first, STR_FROM_CSTR("APP_STATE_CONFIRM.WIDC_NO"), ff_build_control(f, ff_applet_windows[slot].id, "WIDC_NO"));
  }
  slot = ff_applet_find_open(a, ff_build_window("APP_QUEITMWARNING"), &f);
  if (slot >= 0) {
    ff_build_parity_rect(sb, &first, STR_FROM_CSTR("confirm.ok"), ff_build_control(f, ff_applet_windows[slot].id, "WIDC_BTN_YES"));
    ff_build_parity_rect(sb, &first, STR_FROM_CSTR("APP_QUEITMWARNING.WIDC_BTN_NO"), ff_build_control(f, ff_applet_windows[slot].id, "WIDC_BTN_NO"));
  }
  sb_append(sb, "}");
}

#endif
