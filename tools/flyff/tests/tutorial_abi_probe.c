/*
 * ABI probe: compiles src/flyff/tutorial.h against the include that
 * tools/flyff/tutorial_data.py actually emits, so the runtime and the compiler
 * cannot drift apart. The strings here come from the compiler's own fixture.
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

static char ff_test_logs[16][128];
static int ff_test_log_count;

static void ff_test_log(const char *fmt, ...) {
  char *out = ff_test_logs[ff_test_log_count < 16 ? ff_test_log_count : 15];
  if (ff_test_log_count < 16) ff_test_log_count++;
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
  return (f32)length * 5.4f * (size / 13.0f);
}

HzHandleT(UIFontData) ui_family_resolve(UISystem *ui, HzHandleT(UIFontFamily) family, UIFontStyleTag want) {
  (void)family;
  (void)want;
  return ui->default_font;
}

#include "tutorial.h"
#include <assert.h>
#include <string.h>

int main(void) {
  FfTutorial t;
  InputSystem in = {0};
  in.mouse_pos = (v2){100, 100};
  ff_tutorial_start(&t, 1, 0, 0, 0);
  assert(t.active && t.index >= 0);
  assert(strstr(ff_test_logs[0], "Flaris: guide chapter 01 step 02 condition 00"));

  // The welcome page is the compiler's two-line greeting in the verified panel.
  FfTutLayout l;
  ff_tut_layout(&t, NULL, 1024, 768, &l);
  assert(l.gx == 928 && l.gy == 656);
  assert(l.bx == 608 && l.bw == 320);
  assert(l.lines == 2 && l.ngap == 226 - 8 * 22 && l.bh == 272);
  assert(l.by == 768 - 272 && l.nx == 608 + 4 + 164);

  // The ring cue fires once per page, never per frame.
  assert(ff_tutorial_take_cue(&t));
  assert(!ff_tutorial_take_cue(&t));
  assert(!ff_tutorial_take_cue(&t));

  // Walk the scripted pages: the compiler's fixture gates on keyboard movement.
  ff_tut_advance(&t);
  assert(ff_tut_step(&t)->condition == 6);
  ff_tutorial_input(&t, NULL, &in, 1024, 768, 2.1f, false);
  ff_tutorial_event(&t, 6, 0, NULL);
  ff_tutorial_finish_frame(&t);
  assert(ff_tut_step(&t)->condition == 7 && ff_tut_step(&t)->input == 577);
  assert(strstr(ff_test_logs[ff_test_log_count - 1], "Flaris: guide step 03 -> 04 via 06"));
  assert(t.completed == 1);

  // A different applet id cannot satisfy the open-window step.
  assert(ff_tutorial_take_cue(&t));
  i32 at = t.index;
  ff_tutorial_event(&t, 7, 577 + 1, NULL);
  ff_tutorial_finish_frame(&t);
  assert(t.index == at && !ff_tutorial_take_cue(&t));
  ff_tutorial_event(&t, 7, 577, NULL);
  ff_tutorial_finish_frame(&t);
  assert(strstr(ff_test_logs[ff_test_log_count - 1], "Flaris: guide complete"));
  assert(!t.active && t.completed == 2);
  return 0;
}
