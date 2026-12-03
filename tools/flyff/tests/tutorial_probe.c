/*
 * Authored fixture test for src/flyff/tutorial.h. Every string and pointer below
 * is invented for this test; the runtime's real content comes only from
 * private/tutorial.inc. Rect numbers mirror the native APP_GUIDE (96x112),
 * APP_GUIDE_TEXT (320x320) and APP_TUTORIAL_VIEW (496x352) geometry so the
 * layout assertions exercise the source-derived panel math.
 */
#include "engine/ui/ui.h"

#include <stdarg.h>
#include <stdio.h>

typedef struct { int i; } TestArg;
#undef fmt_i32
#undef log_info
#define fmt_i32(v) ((TestArg){(v)})
#define log_info(...) ff_test_log(__VA_ARGS__)
typedef struct { GpuTexture textures[128]; } FfMedia;

static char ff_test_logs[32][128];
static int ff_test_log_count;

static void ff_test_log(const char *fmt, ...) {
  char *out = ff_test_logs[ff_test_log_count < 32 ? ff_test_log_count : 31];
  if (ff_test_log_count < 32) ff_test_log_count++;
  va_list ap;
  va_start(ap, fmt);
  char *o = out;
  for (const char *p = fmt; *p && o < out + 127; p++) {
    if (*p == '%') {
      int v = va_arg(ap, TestArg).i;
      *o++ = (char)('0' + v / 10 % 10);
      *o++ = (char)('0' + v % 10 % 10);
      continue;
    }
    *o++ = *p;
  }
  va_end(ap);
  *o = 0;
}

f32 ui_measure_text_width(UISystem *ui, HzHandleT(UIFontData) font, const char *text, u32 length,
                          f32 size) {
  (void)ui;
  (void)font;
  (void)text;
  return (f32)length * 6.0f * (size / 13.0f);
}

HzHandleT(UIFontData) ui_family_resolve(UISystem *ui, HzHandleT(UIFontFamily) family, UIFontStyleTag want) {
  (void)family;
  (void)want;
  return ui->default_font;
}

#include "tutorial.h"
#include <assert.h>
#include <string.h>

static FfTutorial tut;
static InputSystem in;

static void press(f32 x, f32 y, f32 dt) {
  memset(&in, 0, sizeof in);
  in.mouse_pos = (v2){x, y};
  in.buttons[MOUSE_LEFT].pressed_this_frame = true;
  ff_tutorial_input(&tut, NULL, &in, 1200, 900, dt, false);
}

static void release(f32 x, f32 y) {
  memset(&in, 0, sizeof in);
  in.mouse_pos = (v2){x, y};
  in.buttons[MOUSE_LEFT].released_this_frame = true;
  ff_tutorial_input(&tut, NULL, &in, 1200, 900, 0.016f, false);
}

static void click(f32 x, f32 y) {
  press(x, y, 0.016f);
  release(x, y);
}

static void right(f32 x, f32 y) {
  memset(&in, 0, sizeof in);
  in.mouse_pos = (v2){x, y};
  in.buttons[MOUSE_RIGHT].pressed_this_frame = true;
  ff_tutorial_input(&tut, NULL, &in, 1200, 900, 0.016f, false);
}

static void frames(f32 seconds) {
  for (int i = 0; i < (int)(seconds / 0.05f + .5f); i++) {
    memset(&in, 0, sizeof in);
    in.mouse_pos = (v2){200, 200};
    ff_tutorial_input(&tut, NULL, &in, 1200, 900, 0.05f, false);
    ff_tutorial_finish_frame(&tut);
  }
}

static void expect(int n, const char *text) {
  assert(ff_test_log_count == n);
  if (strcmp(ff_test_logs[n - 1], text)) {
    fprintf(stderr, "log %d: '%s' != '%s'\n", n, ff_test_logs[n - 1], text);
    assert(0);
  }
}

int main(void) {
  // Start picks the first chapter at or above the saved level and reports it.
  ff_tutorial_start(&tut, 1, 0, 0, 0);
  expect(1, "Flaris: guide chapter 01 step 02 condition 00");
  assert(tut.active && tut.index == 1 && tut.bubble);

  // Native bottom-right anchor, bubble to the left of the mascot, short text
  // shrinking the frame to eight lines and lifting NEXT.
  FfTutLayout l;
  ff_tut_layout(&tut, NULL, 1200, 900, &l);
  assert(l.gx == 1104 && l.gy == 788 && l.gw == 96 && l.gh == 112);
  assert(l.bx == 784 && l.bw == 320 && l.ngap == 50 && l.bh == 272 && l.by == 628);
  assert(l.tx == 810 && l.ty == 664 && l.tw == 260 && l.th == 176);
  assert(l.nx == 952 && l.ny == 846);
  
  // NEXT is a button, not a Process condition, so it is not behind the 2 s model
  // gate; condition producers are, and their flags persist until Process runs.
  click(960, 850);
  expect(2, "Flaris: guide step 02 -> 03 via 00");
  assert(tut.index == 2);

  frames(1.0f);
  assert(tut.index == 2);
  ff_tutorial_event(&tut, 1, 0, NULL);
  ff_tutorial_finish_frame(&tut);
  assert(tut.index == 2);
  frames(1.2f);
  expect(3, "Flaris: guide step 03 -> 04 via 01");

  // Condition 3 matches the exact native key code.
  ff_tutorial_event(&tut, 3, 13, NULL);
  ff_tutorial_finish_frame(&tut);
  assert(tut.index == 3);
  ff_tutorial_event(&tut, 3, 32, NULL);
  ff_tutorial_finish_frame(&tut);
  expect(4, "Flaris: guide step 04 -> 05 via 03");

  // Condition 4 is a substring test over the submitted chat line.
  ff_tutorial_event(&tut, 4, 0, "hello there");
  ff_tutorial_finish_frame(&tut);
  assert(tut.index == 4);
  ff_tutorial_event(&tut, 4, 0, "hello /s world");
  ff_tutorial_finish_frame(&tut);
  expect(5, "Flaris: guide step 05 -> 06 via 04");

  ff_tutorial_event(&tut, 5, 0, NULL);
  ff_tutorial_finish_frame(&tut);
  expect(6, "Flaris: guide step 06 -> 07 via 05");
  ff_tutorial_event(&tut, 6, 0, NULL);
  ff_tutorial_finish_frame(&tut);
  expect(7, "Flaris: guide step 07 -> 08 via 06");
  assert(tut.index == 7 && tut.completed == 2);

  // Condition 7 matches the exact applet id, and entering chapter 4 saves 3.
  ff_tutorial_event(&tut, 7, 228, NULL);
  ff_tutorial_finish_frame(&tut);
  assert(tut.index == 7);
  ff_tutorial_event(&tut, 7, 577, NULL);
  ff_tutorial_finish_frame(&tut);
  expect(8, "Flaris: guide step 08 -> 09 via 07");
  assert(tut.completed == 3);

  // The closing page advances on NEXT, then the session ends.
  assert(ff_tut_step(&tut)->condition == 0);
  click(960, 850);
  expect(9, "Flaris: guide complete");
  assert(!tut.active && tut.index == -1 && !tut.bubble);
  assert(tut.completed == 4);

  // A relog resumes from the saved chapter.
  ff_tutorial_start(&tut, 3, 3, 0, 0);
  expect(10, "Flaris: guide chapter 04 step 09 condition 00");
  assert(tut.index == 8);

  // Guide mode off disables the script, a higher fresh level skips it.
  ff_tutorial_start(&tut, 1, 0, 1, 0);
  assert(!tut.active && tut.index == -1);
  ff_tutorial_start(&tut, 1, 0, 2, 0);
  assert(!tut.active);
  ff_tutorial_start(&tut, 9, 0, 0, 0);
  assert(!tut.active);

  // Clicking the panel hides it, a double click on the mascot restores the page.
  ff_tutorial_start(&tut, 1, 0, 0, 0);
  frames(2.6f);
  click(900, 700);
  assert(!tut.bubble);
  assert(!ff_tutorial_input(&tut, NULL, &(InputSystem){.mouse_pos = {500, 400}}, 1200, 900, 0.016f, false));
  press(1150, 830, 0.016f);
  release(1150, 830);
  press(1150, 830, 0.1f);
  release(1150, 830);
  assert(tut.bubble);

  // The right-click menu sits against the mascot; its middle item toggles the
  // panel without inventing a step.
  right(1150, 830);
  assert(tut.menu_open && tut.mx == 996 && tut.my == 788);
  click(tut.mx + 40, tut.my + 5 + 22 + 10);
  assert(!tut.menu_open && !tut.bubble && tut.index == 1);
  right(1150, 830);
  click(tut.mx + 40, tut.my + 5 + 22 + 10);
  assert(tut.bubble && tut.index == 1);

  // Its third item opens the reference book, which lists only the chapters the
  // saved level has unlocked.
  ff_tutorial_start(&tut, 3, 1, 0, 0);
  assert(tut.index == 4 && tut.completed == 1);
  right(1150, 830);
  click(tut.mx + 40, tut.my + 5 + 44 + 10);
  assert(tut.book);
  click(380, 323);
  assert(tut.book_sel == 0);
  click(352 + 473, 274 + 4);
  assert(!tut.book);

  // Menu item 0 dissolves the mascot and hides the panel for the session.
  right(1150, 830);
  click(tut.mx + 40, tut.my + 5 + 10);
  assert(!tut.menu_open && !tut.bubble);
  frames(2.5f);
#if FF_TUTORIAL_ACTOR
  assert(tut.hidden);
  assert(!ff_tutorial_input(&tut, NULL, &(InputSystem){.mouse_pos = {1150, 830}}, 1200, 900, 0.016f, false));
#else
  assert(!tut.hidden);
#endif

  // A blocking interruption swallows input but never advances the script.
  ff_tutorial_start(&tut, 1, 0, 0, 0);
  frames(2.6f);
  i32 before = tut.index;
  memset(&in, 0, sizeof in);
  in.mouse_pos = (v2){960, 850};
  in.buttons[MOUSE_LEFT].pressed_this_frame = true;
  assert(ff_tutorial_input(&tut, NULL, &in, 1200, 900, 0.016f, true));
  release(960, 805);
  assert(tut.index == before);

#if FF_TUTORIAL_ACTOR
  assert(ff_pang_clips[0][FF_TUT_INTRO].count == 3);
#endif
  return 0;
}
