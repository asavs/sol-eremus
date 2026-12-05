#ifndef FLYFF_WORLD_MESSAGES_H
#define FLYFF_WORLD_MESSAGES_H

typedef b32 (*FfRouteMessage)(void *, const AppInputEvent *);
typedef void (*FfWorldPress)(void *, u32);

// WndBase.cpp:1153–1156; WndWorld.cpp:6892–6908,7734–7756. Finish one message before taking the next.
static void ff_play_world_messages(FfKeys *keys, FfPlay *p, FfInteraction *i, const AppInputEvents *events,
                                   void *ctx, FfRouteMessage route, FfWorldPress press) {
  ff_keys_begin(keys, events);
  if (events->focus_lost) return;
  for (u32 at = 0; at < events->len; ++at) {
    const AppInputEvent *e = &events->events[at];
    b32 owned = route(ctx, e);
    if (e->type != INPUT_EVENT_KEYDOWN && e->type != INPUT_EVENT_KEYUP) continue;
    u32 key = e->key.type;
    if (key >= KEY_MAX) continue;
    b32 held = keys->down[key];
    ff_keys_message(keys, e, owned);
    if (!owned) continue;
    b32 down = e->type == INPUT_EVENT_KEYDOWN;
    if (key != MOUSE_LEFT && key != MOUSE_RIGHT && key != MOUSE_MIDDLE && key != MOUSE_4 && key != MOUSE_5)
      p->skill_timer_stop = !down;
    if (!down) continue;
    if (key == KEY_W || key == KEY_S || key == KEY_A || key == KEY_D) ff_interact_move_key(i);
    if (!held) press(ctx, key);
  }
}

#endif
