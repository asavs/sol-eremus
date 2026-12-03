#ifndef FF_TUTORIAL_H
#define FF_TUTORIAL_H

#include "engine/ui/ui.h"

// Behavior source: NukeZero/Flyff-v15 937ca24f966410e13a1a8f8330261b49d5751c51,
// Source/Source/_Interface WndGuideSystem.cpp (LoadGuide, GuideStart, CheckCompletion,
// Process, PassToNext, CWndGuideTextMgr::_SetGuideText, CWndMenu placement) and
// WndTutorial.cpp (LoadTutorial, OnChildNotify). Ordering, text and rects come only
// from the sealed US-v15 tables via private/tutorial.inc; this file adds no content.

#if __has_include("private/tutorial.inc")
#define FF_TUTORIAL_DATA 1
#include "private/tutorial.inc"
#if __has_include("private/pang.inc")
#define FF_TUTORIAL_ACTOR 1
#include "private/pang.inc"
#endif
#endif

#define FF_TUT_Z 30000
#define FF_TUT_LINE 22.0f
#define FF_TUT_TEXT_COLOR 0xff646464u
#define FF_TUT_GATE 2.0f

enum { FF_TUT_INTRO, FF_TUT_IDLE, FF_TUT_BYTE };

// Native shapes: APP_GUIDE 96x112 (bottom-right of the root), APP_GUIDE_TEXT 320x320,
// APP_TUTORIAL_VIEW 496x352. The guide is placed against the root rect, not the
// taskbar-reserved layout rect.
typedef struct {
  i32 index, completed, mode, family, scroll, menu, book_sel, book_scroll;
  u32 serial, key, opened, pressed;
  b32 active, bubble, hidden, book, menu_open;
  b32 cam_move, cam_zoom, key_move, click_land;
  b32 hot_next, hot_menu[3], hot_book, cue;
  f32 mx, my, mw;
  char typed[96];
  f32 time, start, anim_time, press_time;
  i32 anim;
} FfTutorial;

#if FF_TUTORIAL_DATA

typedef struct { const char *s; u32 len, color; u16 weight; f32 x, w; } FfTutSpan;
typedef struct { i32 first, count; } FfTutLine;

#define FF_TUT_MAX_SPANS 256
#define FF_TUT_MAX_LINES 96

typedef struct {
  FfTutSpan spans[FF_TUT_MAX_SPANS];
  FfTutLine lines[FF_TUT_MAX_LINES];
  i32 spans_used, lines_used;
} FfTutFlow;

typedef struct {
  f32 gx, gy, gw, gh, bx, by, bw, bh, tx, ty, tw, th, nx, ny, mx, my, mw;
  i32 lines, ngap;
} FfTutLayout;

typedef struct { f32 x, y, w, h; } FfTutBox;

static u32 ff_tut_strlen(const char *s) {
  u32 n = 0;
  while (s && s[n]) n++;
  return n;
}

static b32 ff_tut_contains(const char *haystack, const char *needle) {
  if (!haystack || !needle || !needle[0]) return false;
  for (u32 i = 0; haystack[i]; i++)
    for (u32 j = 0;; j++) {
      if (!needle[j]) return true;
      if (haystack[i + j] != needle[j]) break;
    }
  return false;
}

static f32 ff_tut_width(UISystem *ui, const char *s, u32 n, f32 size) {
  u32 top = ui->default_family_stack.len;
  HzHandleT(UIFontData) font = top ? ui_family_resolve(ui, ui->default_family_stack.items[top - 1],
                                                       ui->default_style_stack.items[top - 1])
                                   : ui->default_font;
  return n ? ui_measure_text_width(ui, font, s, n, size) : 0;
}

static b32 ff_tut_hex(const char *p, u32 n, u32 *out) {
  u32 v = 0;
  if (n < 8) return false;
  for (u32 i = 0; i < 8; i++) {
    u32 d = (u32)p[i];
    d = d >= '0' && d <= '9' ? d - '0' : d >= 'a' && d <= 'f' ? d - 'a' + 10 :
        d >= 'A' && d <= 'F' ? d - 'A' + 10 : 99;
    if (d > 15) return false;
    v = (v << 4) | d;
  }
  *out = v;
  return true;
}

static void ff_tut_word(FfTutFlow *f, UISystem *ui, const char *s, u32 n, u32 color, u16 weight,
                        f32 size, f32 width) {
  if (f->lines_used <= 0) f->lines[f->lines_used++] = (FfTutLine){0, 0};
  FfTutLine *line = &f->lines[f->lines_used - 1];
  f32 w = ff_tut_width(ui, s, n, size);
  f32 x = line->count ? f->spans[f->spans_used - 1].x + f->spans[f->spans_used - 1].w : 0;
  if (line->count && x + w > width) {
    if (f->lines_used >= FF_TUT_MAX_LINES) return;
    f->lines[f->lines_used++] = (FfTutLine){f->spans_used, 0};
    line = &f->lines[f->lines_used - 1];
    while (n && *s == ' ') { s++; n--; }
    if (!n) return;
    w = ff_tut_width(ui, s, n, size);
    x = 0;
  }
  if (line->count) {
    FfTutSpan *prev = &f->spans[f->spans_used - 1];
    if (prev->color == color && prev->weight == weight && prev->s + prev->len == s) {
      prev->len += n;
      prev->w += w;
      return;
    }
  }
  if (f->spans_used >= FF_TUT_MAX_SPANS) return;
  f->spans[f->spans_used++] = (FfTutSpan){s, n, color, weight, x, w};
  line->count++;
}

static void ff_tut_break(FfTutFlow *f) {
  if (f->lines_used < FF_TUT_MAX_LINES) f->lines[f->lines_used++] = (FfTutLine){f->spans_used, 0};
}

static void ff_tut_run(FfTutFlow *f, UISystem *ui, const char *s, u32 n, u32 color, u16 weight,
                       f32 size, f32 width) {
  u32 i = 0;
  while (i < n) {
    if (s[i] == '\n') {
      ff_tut_break(f);
      i++;
      continue;
    }
    u32 lead = i;
    while (i < n && s[i] == ' ') i++;
    u32 start = i < n && lead < i ? i - 1 : i, end = i;
    while (end < n && s[end] != ' ' && s[end] != '\n') end++;
    if (end == i) {
      i++;
      continue;
    }
    ff_tut_word(f, ui, s + start, end - start, color, weight, size, width);
    i = end;
  }
}

// CEditString markup (#b, #cAARRGGBB, #nb, #nc, #u, #nu) over a base colour that #nc restores
static void ff_tut_flow_in(UISystem *ui, FfTutFlow *f, const char *text, f32 width, f32 size, u32 base) {
  u32 color = base, n = ff_tut_strlen(text), i = 0, run = 0;
  u16 weight = 0;
  f->spans_used = f->lines_used = 0;
  if (!n || width <= 0) return;
  while (i < n && f->lines_used < FF_TUT_MAX_LINES) {
    if (text[i] != '#') {
      i++;
      continue;
    }
    u32 argb = 0, skip = 0, next_color = color;
    u16 next_weight = weight;
    if (text[i + 1] == 'c' && ff_tut_hex(text + i + 2, n - i - 2, &argb)) { next_color = argb; skip = 10; }
    else if (text[i + 1] == 'n' && text[i + 2] == 'c') { next_color = base; skip = 3; }
    else if (text[i + 1] == 'n' && text[i + 2] == 'b') { next_weight = 0; skip = 3; }
    else if (text[i + 1] == 'n' && text[i + 2] == 'u') { skip = 3; }
    else if (text[i + 1] == 'b') { next_weight = 700; skip = 2; }
    else if (text[i + 1] == 'u') { skip = 2; }
    if (!skip) {
      i++;
      continue;
    }
    ff_tut_run(f, ui, text + run, i - run, color, weight, size, width);
    color = next_color;
    weight = next_weight;
    i += skip;
    run = i;
  }
  ff_tut_run(f, ui, text + run, n - run, color, weight, size, width);
  while (f->lines_used > 1 && !f->lines[f->lines_used - 1].count) f->lines_used--;
}

static void ff_tut_flow(UISystem *ui, FfTutFlow *f, const char *text, f32 width, f32 size) {
  ff_tut_flow_in(ui, f, text, width, size, FF_TUT_TEXT_COLOR);
}

static const FfGuideStep *ff_tut_step(const FfTutorial *t) {
  return t->index >= 0 && (u32)t->index < ARRAY_SIZE(ff_guide_steps) ? ff_guide_steps + t->index : NULL;
}

static void ff_tut_page(FfTutorial *t) {
  t->bubble = true;
  t->scroll = 0;
  t->serial++;
  t->cue = true;
}

// SND_INF_MESSENGERRING, fired once per AddGuideText page.
static b32 ff_tutorial_take_cue(FfTutorial *t) {
  b32 cue = t->cue;
  t->cue = false;
  return cue;
}

static void ff_tut_advance(FfTutorial *t) {
  const FfGuideStep *s = ff_tut_step(t);
  i32 from = s->sequence, via = s->condition;
  if (t->index + 1 < (i32)ARRAY_SIZE(ff_guide_steps)) {
    ++t->index;
    const FfGuideStep *next = ff_guide_steps + t->index;
    if (next->level > t->completed + 1) t->completed = next->level - 1;
    ff_tut_page(t);
    log_info("Flaris: guide step % -> % via %", fmt_i32(from), fmt_i32(next->sequence), fmt_i32(via));
  } else {
    t->completed = s->level;
    t->bubble = false;
    t->index = -1;
    t->active = false;
    log_info("Flaris: guide complete");
  }
}

static b32 ff_tut_ready(const FfTutorial *t, const FfGuideStep *s) {
  switch (s->condition) {
  case 1: return t->cam_move;
  case 2: return t->cam_zoom;
  case 3: return s->input && t->key == (u32)s->input;
  case 4: return ff_tut_contains(t->typed, s->input_string);
  case 5: return t->click_land;
  case 6: return t->key_move;
  case 7: return t->opened != 0;
  }
  return false;
}

// family: 0 vagrant, 1 knight/blade/mercenary, 2 ringmaster/billposter/assist,
// 3 psychic/ele (magician), 4 acrobat/ranger/jester - CWndGuideSystem::ChangeModel.
static void ff_tutorial_start(FfTutorial *t, i32 level, i32 completed, i32 mode, i32 family) {
  *t = (FfTutorial){.index = -1, .completed = completed, .mode = mode, .family = family,
                    .anim = FF_TUT_INTRO};
  for (u32 i = completed ? 0 : (u32)(ff_guide_start - 1); i < ARRAY_SIZE(ff_guide_steps); i++) {
    if (!mode && level <= 5 && completed + 1 <= ff_guide_steps[i].level) {
      t->index = (i32)i;
      t->active = true;
      ff_tut_page(t);
      log_info("Flaris: guide chapter % step % condition %", fmt_i32(ff_guide_steps[i].level),
               fmt_i32(ff_guide_steps[i].sequence), fmt_i32(ff_guide_steps[i].condition));
      return;
    }
  }
}

static void ff_tutorial_show_actor(FfTutorial *t) {
  t->hidden = false;
  t->anim = FF_TUT_INTRO;
  t->anim_time = 0;
}

// Condition producers live one frame, exactly like CWndGuideSystem::m_Condition.
static void ff_tutorial_event(FfTutorial *t, i32 condition, i32 input, const char *chat) {
  const FfGuideStep *s = ff_tut_step(t);
  if (!t->active || !s || s->condition != condition) return;
  switch (condition) {
  case 1: t->cam_move = true; break;
  case 2: t->cam_zoom = true; break;
  case 3: if (s->input == input) t->key = (u32)input; break;
  case 4: {
    u32 n = ff_tut_strlen(chat), i = 0;
    if (n > sizeof t->typed - 1) n = sizeof t->typed - 1;
    for (; i < n; i++) t->typed[i] = chat[i];
    t->typed[i] = 0;
    break;
  }
  case 5: t->click_land = true; break;
  case 6: t->key_move = true; break;
  case 7: if (s->input == input) t->opened = 1; break;
  }
}

static void ff_tutorial_finish_frame(FfTutorial *t) {
  const FfGuideStep *s = ff_tut_step(t);
  if (t->time < t->start + FF_TUT_GATE) return;
  if (t->active && s && s->condition && ff_tut_ready(t, s)) ff_tut_advance(t);
  t->cam_move = t->cam_zoom = t->key_move = t->click_land = false;
  t->key = t->opened = 0;
  t->typed[0] = 0;
}

static f32 ff_tut_snap(f32 height) {
  return (f32)(((i32)height + 8) / 16 * 16);
}

static void ff_tut_layout(const FfTutorial *t, UISystem *ui, f32 w, f32 h, FfTutLayout *l) {
  l->gx = w - ff_guide_model.w;
  l->gy = h - ff_guide_model.h;
  l->gw = ff_guide_model.w;
  l->gh = ff_guide_model.h;
  l->mx = l->my = l->mw = 0;
  const FfGuideStep *s = ff_tut_step(t);
  l->lines = 0;
  l->ngap = 0;
  if (s && t->bubble) {
    FfTutFlow flow;
    ff_tut_flow(ui, &flow, s->text, ff_guide_body.w - 12, 13);
    l->lines = flow.lines_used;
    if (l->lines < 10) l->ngap = ff_guide_body.h - MAX(l->lines, 8) * (i32)FF_TUT_LINE;
    l->ngap = MAX(l->ngap, 0);
  }
  l->bw = ff_guide_frame.w;
  l->bh = ff_tut_snap(ff_guide_frame.h - l->ngap);
  l->bx = l->gx > ff_guide_frame.w ? l->gx - ff_guide_frame.w : l->gx + l->gw;
  l->by = l->gy + l->gh - l->bh;
  if (l->by < 0) l->by = l->gy;
  l->tx = l->bx + 4 + ff_guide_body.x;
  l->ty = l->by + 22 + ff_guide_body.y;
  l->tw = ff_guide_body.w - 12;
  l->th = ff_guide_body.h - l->ngap;
  l->nx = l->bx + 4 + ff_guide_next.x;
  l->ny = l->by + 22 + ff_guide_next.y - l->ngap;
}

#if defined(FF_GUIDE_MENU)
static void ff_tut_menu_layout(const FfTutLayout *l, UISystem *ui, FfTutLayout *out) {
  f32 widest = 0;
  for (u32 i = 0; i < 3; i++)
    widest = MAX(widest, ff_tut_width(ui, ff_guide_menu[i], ff_tut_strlen(ff_guide_menu[i]), 13));
  out->mw = widest + 60;
  out->mx = l->gx - out->mw < out->mw ? l->gx + out->mw : l->gx - out->mw;
  out->my = l->gy;
}
#endif

static b32 ff_tut_hit(FfTutBox b, const InputSystem *in) {
  return in->mouse_pos.x >= b.x && in->mouse_pos.x < b.x + b.w &&
         in->mouse_pos.y >= b.y && in->mouse_pos.y < b.y + b.h;
}

static b32 ff_tut_inside(f32 x, f32 y, f32 w, f32 h, const InputSystem *in) {
  return ff_tut_hit((FfTutBox){x, y, w, h}, in);
}

static void ff_tut_restore(FfTutorial *t) {
  if (ff_tut_step(t) && !t->hidden) {
    t->bubble = true;
    t->serial++;
    t->cue = true;
  }
}

static void ff_tut_menu_pick(FfTutorial *t, u32 item) {
  const FfGuideStep *s = ff_tut_step(t);
  t->menu_open = false;
  if (item == 0) {
    t->anim = FF_TUT_BYTE;
    t->anim_time = 0;
    t->bubble = false;
    t->book = false;
  } else if (item == 1) {
    if (s) {
      t->bubble = !t->bubble;
      if (t->bubble) {
        t->serial++;
        t->cue = true;
      }
    }
  } else if (item == 2) {
    t->book = true;
    t->book_sel = -1;
    t->book_scroll = 0;
  }
}

static b32 ff_tutorial_input(FfTutorial *t, UISystem *ui, const InputSystem *in, f32 w, f32 h,
                             f32 dt, b32 blocked) {
  FfTutLayout l;
  t->time += dt;
  ff_tut_layout(t, ui, w, h, &l);
  b32 over_bubble = t->bubble && ff_tut_inside(l.bx, l.by, l.bw, l.bh, in);
  b32 over_guide = !t->hidden && ff_tut_inside(l.gx, l.gy, l.gw, l.gh, in);
  b32 over_book = false;
#if defined(FF_GUIDE_BOOK)
  FfTutBox book = (FfTutBox){(w - ff_guide_book.w) * .5f, (h - (f32)ff_guide_book.h) * .5f,
                             (f32)ff_guide_book.w, (f32)ff_guide_book.h};
  over_book = t->book && ff_tut_hit(book, in);
#endif
  if (blocked) {
    t->pressed = 0;
    return over_bubble || over_guide || over_book;
  }
  const FfGuideStep *step = ff_tut_step(t);
  if (!t->hidden && t->mode != 2 && t->time >= t->start + FF_TUT_GATE) {
    t->anim_time += dt;
#if FF_TUTORIAL_ACTOR
    const FfPangClip *clip = &ff_pang_clips[t->family][t->anim];
    if (clip->count && t->anim_time * clip->fps >= (f32)clip->count) {
      if (t->anim == FF_TUT_INTRO) {
        t->anim = FF_TUT_IDLE;
        t->anim_time = 0;
      } else if (t->anim == FF_TUT_BYTE) {
        t->hidden = true;
        t->bubble = false;
      }
    }
#endif
  }
  const b32 can_next = step && step->condition == 0 && t->bubble;
  t->hot_next = can_next && ff_tut_inside(l.nx, l.ny, ff_guide_next.w, ff_guide_next.h, in);
  t->hot_menu[0] = t->hot_menu[1] = t->hot_menu[2] = false;
  if (t->menu_open)
    for (u32 i = 0; i < 3; i++)
      t->hot_menu[i] = ff_tut_inside(t->mx + 5, t->my + 5 + i * 22, t->mw - 10, 20, in);
  t->hot_book = false;
#if defined(FF_GUIDE_BOOK)
  t->hot_book = t->book && ff_tut_inside(book.x + ff_guide_book_close.x, book.y + ff_guide_book_close.y,
                                         ff_guide_book_close.w, ff_guide_book_close.h, in);
#endif
  if (t->bubble && over_bubble && l.lines > (i32)(l.th / FF_TUT_LINE)) {
    i32 most = l.lines - (i32)(l.th / FF_TUT_LINE);
    if (in->scroll_delta.y < 0) ++t->scroll;
    else if (in->scroll_delta.y > 0) --t->scroll;
    t->scroll = MIN(MAX(t->scroll, 0), most);
  }
#if defined(FF_GUIDE_BOOK)
  if (over_book && in->scroll_delta.y != 0)
    t->book_scroll = MAX(0, t->book_scroll + (in->scroll_delta.y > 0 ? -3 : 3));
#endif
  if (in->buttons[MOUSE_RIGHT].pressed_this_frame) {
#if defined(FF_GUIDE_MENU)
    if (over_guide) {
      FfTutLayout m;
      ff_tut_menu_layout(&l, ui, &m);
      t->mx = m.mx, t->my = m.my, t->mw = m.mw;
      t->menu_open = !t->menu_open;
      t->menu = 0;
    }
#endif
  }
  if (in->buttons[MOUSE_LEFT].pressed_this_frame) {
    t->pressed = 0;
#ifdef FF_GUIDE_MENU
    if (t->menu_open) {
      for (u32 i = 0; i < 3; i++)
        if (ff_tut_inside(t->mx + 5, t->my + 5 + i * 22, t->mw - 10, 20, in)) t->pressed = 100 + i;
      if (!t->pressed) t->menu_open = false;
    }
#endif
#if defined(FF_GUIDE_BOOK)
    if (!t->pressed && over_book) {
      if (ff_tut_inside(book.x + ff_guide_book_close.x, book.y + ff_guide_book_close.y,
                        ff_guide_book_close.w, ff_guide_book_close.h, in)) t->pressed = 30;
      else if (ff_tut_inside(book.x + 4 + ff_guide_list.x + 6, book.y + 22 + ff_guide_list.y + 9,
                             ff_guide_list.w - 12, ff_guide_list.h - 12, in)) {
        i32 row = (i32)((in->mouse_pos.y - (book.y + 22 + ff_guide_list.y + 9)) / 16);
        i32 last = MIN(t->completed, (i32)ARRAY_SIZE(ff_guide_articles)) - 1;
        if (row >= 0 && row <= last) t->pressed = 200 + (u32)row;
      } else t->pressed = 40;
    }
#endif
    if (!t->pressed && can_next && ff_tut_inside(l.nx, l.ny, ff_guide_next.w, ff_guide_next.h, in))
      t->pressed = 10;
    if (!t->pressed && over_bubble) t->pressed = 12;
    if (!t->pressed && over_guide) {
      t->pressed = t->time - t->press_time < 0.35f ? 14 : 13;
      t->press_time = t->time;
    }
  }
  if (in->buttons[MOUSE_LEFT].released_this_frame) {
    u32 id = t->pressed;
    t->pressed = 0;
    if (id >= 100 && id < 110) {
      if (ff_tut_inside(t->mx + 5, t->my + 5 + (id - 100) * 22, t->mw - 10, 20, in))
        ff_tut_menu_pick(t, id - 100);
    } else if (id >= 200 && id < 300) {
      t->book_sel = (i32)(id - 200);
      t->book_scroll = 0;
    } else if (id == 30) t->book = false;
    else if (id == 10) ff_tut_advance(t);
    else if (id == 12) t->bubble = false;
    else if (id == 13) {
      t->bubble = false;
      t->menu_open = false;
    } else if (id == 14) ff_tut_restore(t);
  }
  return over_bubble || over_guide || over_book || t->pressed != 0;
}

static HzUIElementDesc ff_tut_box(f32 x, f32 y, f32 w, f32 h, i16 z) {
  return (HzUIElementDesc){
    .floating = {.attach_to = UI_ATTACH_TO_ROOT,
                 .attach_points = {.parent = UI_ATTACH_POINT_LEFT_TOP, .element = UI_ATTACH_POINT_LEFT_TOP},
                 .offset = {x, y}, .z_index = z, .pointer_capture_mode = UI_POINTER_CAPTURE_MODE_PASSTHROUGH},
    .layout = {.sizing = {.width = ui_sizing_fixed(w), .height = ui_sizing_fixed(h)}},
    .pointer_capture_mode = UI_POINTER_CAPTURE_MODE_PASSTHROUGH};
}

static HzUIColor ff_tut_rgba(u32 argb) {
  return (HzUIColor){(f32)((argb >> 16) & 255), (f32)((argb >> 8) & 255), (f32)(argb & 255),
                     (f32)((argb >> 24) & 255)};
}

static void ff_tut_fill(f32 x, f32 y, f32 w, f32 h, u32 argb, i16 z) {
  if (w <= 0 || h <= 0) return;
  HzUIElementDesc box = ff_tut_box(x, y, w, h, z);
  box.background_color = ff_tut_rgba(argb);
  ui_element_of(&box) {}
}

static void ff_tut_blit(const FfMedia *m, u32 tex, f32 x, f32 y, f32 w, f32 h, f32 alpha, i16 z) {
  if (!handle_is_valid(m->textures[tex]) || w <= 0 || h <= 0) return;
  HzUIElementDesc box = ff_tut_box(x, y, w, h, z);
  box.image.texture = m->textures[tex];
  if (alpha < 1) box.opacity = opt_some(f32, alpha);
  ui_element_of(&box) {}
}

static void ff_tut_text(f32 x, f32 y, f32 w, f32 h, const char *s, u32 len, u32 argb, u16 weight,
                        f32 size, i16 z) {
  if (!len || w <= 0) return;
  HzUIElementDesc box = ff_tut_box(x, y, w, h, z);
  box.layout.child_alignment = (HzUIChildAlignment){.x = UI_ALIGN_X_LEFT, .y = UI_ALIGN_Y_TOP};
  ui_element_of(&box) {
    ui_text(((HzUIString){.chars = s, .length = (i32)len}),
            ui_text_config({.fontSize = size, .textColor = ff_tut_rgba(argb),
                            .wrapMode = UI_TEXT_WRAP_NONE, .weight = weight}));
  }
}

static void ff_tut_flow_draw(const FfTutFlow *f, f32 x, f32 y, f32 w, f32 h, i32 scroll, i16 z) {
  HzUIElementDesc clip = ff_tut_box(x, y, w, h, z);
  clip.clip = (HzUIClip){.horizontal = true, .vertical = true, .child_offset = {0, -(f32)scroll * FF_TUT_LINE}};
  clip.layout.child_alignment = (HzUIChildAlignment){.x = UI_ALIGN_X_LEFT, .y = UI_ALIGN_Y_TOP};
  clip.layout.layout_direction = UI_TOP_TO_BOTTOM;
  ui_element_of(&clip) {
    for (i32 i = 0; i < f->lines_used; i++) {
      const FfTutLine *line = &f->lines[i];
      HzUIElementDesc row = {.layout = {.sizing = {.width = ui_sizing_fixed(w),
                                                   .height = ui_sizing_fixed(FF_TUT_LINE)}}};
      row.layout.child_alignment = (HzUIChildAlignment){.x = UI_ALIGN_X_LEFT, .y = UI_ALIGN_Y_TOP};
      ui_element_of(&row) {
        for (i32 k = 0; k < line->count; k++) {
          const FfTutSpan *span = &f->spans[line->first + k];
          HzUIElementDesc cell = {.layout = {.sizing = {.width = ui_sizing_fixed(span->w + 1),
                                                        .height = ui_sizing_fixed(FF_TUT_LINE)}}};
          ui_element_of(&cell) {
            ui_text(((HzUIString){.chars = span->s, .length = (i32)span->len}),
                    ui_text_config({.fontSize = 13, .textColor = ff_tut_rgba(span->color),
                                    .wrapMode = UI_TEXT_WRAP_NONE, .weight = span->weight}));
          }
        }
      }
    }
  }
}

static void ff_tutorial_draw(const FfTutorial *t, const FfMedia *m, UISystem *ui, f32 w, f32 h) {
  FfTutLayout l;
  i16 z = FF_TUT_Z;
  ff_tut_layout(t, ui, w, h, &l);
#if FF_TUTORIAL_ACTOR
  if (!t->hidden && t->mode != 2) {
    const FfPangClip *clip = &ff_pang_clips[t->family][t->anim];
    if (clip->count) {
      i32 frame = (i32)(t->anim_time * MAX(clip->fps, 1.0f));
      frame = t->anim == FF_TUT_IDLE ? frame % clip->count : MIN(frame, clip->count - 1);
      ff_tut_blit(m, (u32)ff_pang_frames[clip->first + frame], l.gx + 4, l.gy + 22,
                  l.gw - 12, l.gh - 32, 1, z);
    }
  }
#endif
  const FfGuideStep *step = ff_tut_step(t);
  if (step && t->bubble) {
    ff_tut_blit(m, (u32)ff_guide_backdrop, l.bx + 12, l.by + 22, 292, m_minf(285, l.bh - 22),
                200.0f / 255, z + 1);
    FfTutFlow flow;
    ff_tut_flow(ui, &flow, step->text, l.tw, 13);
    ff_tut_flow_draw(&flow, l.tx, l.ty, l.tw, l.th, t->scroll, z + 2);
    if (step->condition == 0) {
      i32 state = t->pressed == 10 ? 2 : t->hot_next ? 1 : 0;
      ff_tut_blit(m, (u32)ff_guide_next_tex[state], l.nx, l.ny, ff_guide_next.w, ff_guide_next.h, 1, z + 2);
    }
  }
#if defined(FF_GUIDE_MENU)
  if (t->menu_open) {
    ff_tut_fill(t->mx, t->my, t->mw, 76, 0xffe2c6b5, z + 3);
    ff_tut_fill(t->mx + 3, t->my + 3, t->mw - 6, 70, 0xffffffff, z + 3);
    for (u32 i = 0; i < 3; i++) {
      if (t->hot_menu[i]) ff_tut_fill(t->mx + 5, t->my + 5 + i * 22, t->mw - 10, 20, 0x9bc8c8c8, z + 4);
      ff_tut_text(t->mx + 31, t->my + 7 + i * 22, t->mw - 36, 20, ff_guide_menu[i],
                  ff_tut_strlen(ff_guide_menu[i]), 0xff000000, 400, 13, z + 4);
    }
  }
#endif
#if defined(FF_GUIDE_BOOK)
  if (t->book) {
    f32 bx = (w - ff_guide_book.w) * .5f, by = (h - ff_guide_book.h) * .5f;
    ff_tut_blit(m, (u32)ff_guide_book_bg, bx, by, ff_guide_book.w, ff_guide_book.h, 1, z + 5);
    ff_tut_text(bx + 10, by + 4, ff_guide_book.w - 60, 18, ff_guide_book_title,
                ff_tut_strlen(ff_guide_book_title), 0xff646464, 400, 12, z + 6);
    i32 last = MIN(t->completed, (i32)ARRAY_SIZE(ff_guide_articles)) - 1;
    f32 lx = bx + 4 + ff_guide_list.x + 6, ly = by + 22 + ff_guide_list.y + 9;
    for (i32 i = 0; i <= last; i++)
      ff_tut_text(lx + 3, ly + (f32)i * 16, ff_guide_list.w - 30, 16, ff_guide_articles[i].title,
                  ff_tut_strlen(ff_guide_articles[i].title),
                  i == t->book_sel ? 0xff4040ff : 0xff404040, 400, 12, z + 6);
    if (t->book_sel >= 0 && t->book_sel <= last) {
      ff_tut_text(bx + 4 + ff_guide_topic.x + 3, by + 22 + ff_guide_topic.y + 7, ff_guide_topic.w, 18,
                  ff_guide_articles[t->book_sel].title, ff_tut_strlen(ff_guide_articles[t->book_sel].title),
                  0xff000000, 0, 13, z + 6);
      FfTutFlow flow;
      ff_tut_flow(ui, &flow, ff_guide_articles[t->book_sel].text, ff_guide_content.w - 27, 13);
      i32 most = flow.lines_used - (i32)(ff_guide_content.h / FF_TUT_LINE);
      i32 scroll = MIN(MAX(t->book_scroll, 0), MAX(most, 0));
      ff_tut_flow_draw(&flow, bx + 4 + ff_guide_content.x, by + 22 + ff_guide_content.y,
                       ff_guide_content.w - 27, ff_guide_content.h, scroll, z + 6);
    }
    ff_tut_blit(m, (u32)ff_guide_book_close_tex[t->hot_book ? 1 : 0],
                bx + ff_guide_book_close.x, by + ff_guide_book_close.y, 15, 14, 1, z + 6);
  }
#endif
}

#else

static void ff_tutorial_start(FfTutorial *t, i32 level, i32 completed, i32 mode, i32 family) {
  *t = (FfTutorial){.index = -1, .completed = completed, .mode = mode, .family = family};
  UNUSED(level);
}
static void ff_tutorial_show_actor(FfTutorial *t) { UNUSED(t); }
static void ff_tutorial_event(FfTutorial *t, i32 condition, i32 input, const char *chat) {
  UNUSED(t); UNUSED(condition); UNUSED(input); UNUSED(chat);
}
static void ff_tutorial_finish_frame(FfTutorial *t) { UNUSED(t); }
static b32 ff_tutorial_take_cue(FfTutorial *t) { UNUSED(t); return false; }
static b32 ff_tutorial_input(FfTutorial *t, UISystem *ui, const InputSystem *in, f32 w, f32 h,
                             f32 dt, b32 blocked) {
  UNUSED(t); UNUSED(ui); UNUSED(in); UNUSED(w); UNUSED(h); UNUSED(dt); UNUSED(blocked);
  return false;
}
static void ff_tutorial_draw(const FfTutorial *t, const FfMedia *m, UISystem *ui, f32 w, f32 h) {
  UNUSED(t); UNUSED(m); UNUSED(ui); UNUSED(w); UNUSED(h);
}

#endif
#endif
