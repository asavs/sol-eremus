#ifndef FLYFF_PLAY_KEYS_H
#define FLYFF_PLAY_KEYS_H

// The keyboard's owner for a frame, decided once from the state the frame began with, after ff_keys_update read its
// messages into table. An editor that holds it (typing: chat, an amount, a PIN form) takes every key from the world,
// the HUD and the Action Slot. Otherwise the first Enter that opens the chat line (ff_applets_enter_chat; blocked: a
// modal box, the class-switch confirm or death take Enter themselves) splits the ordered messages: those before it
// are the world's and every window's, it and those after it are the line's. Include after play_items.h.

// world: the view the world's steps read; returns whether an Enter opens the chat line this frame
static b32 ff_play_keys_own(FfKeys *world, const FfKeys *table, FfPlayHud *hud, const FfApplets *a, InputSystem *in,
                            AppButton *held, const AppInputEvents *events, b32 typing, b32 blocked, b32 guide_over,
                            b32 modal) {
  b32 enter = !typing && !blocked && ff_applets_enter_chat(a, in->mouse_pos.x, in->mouse_pos.y, guide_over);
  u32 end = ff_keys_world_end(events, typing, enter);
  ff_keys_world(world, table, events, typing, end);
  ff_hud_hold_keys(hud, in, held, events, typing, end, modal);
  return !typing && end < events->len;
}

// after the world's steps: an editor gets the frame's keys back for the windows; with chat opening they keep only
// the messages before its Enter
static void ff_play_keys_world_done(const FfPlayHud *hud, InputSystem *in, const AppButton *held, b32 chat) {
  if (!chat) ff_hud_return_keys(hud, in, held);
}

// after the windows: the Enter opens the chat line and the frame's keys are whole again
static void ff_play_keys_windows_done(const FfPlayHud *hud, FfApplets *a, InputSystem *in, const AppButton *held,
                                      b32 chat) {
  if (!chat) return;
  ff_hud_return_keys(hud, in, held);
  ff_applets_chat_open(a);
}

// the move keys an FfInput carries from the world's view (ControlGround's levels, WndWorldControlPlayer.cpp:140-155)
static u32 ff_play_keys_moves(const FfKeys *k, FfMotionInput input) {
  return (k->down[KEY_W] ? FF_KEY_AHEAD : 0) | (k->down[KEY_S] ? FF_KEY_BACK : 0) | (k->down[KEY_A] ? FF_KEY_LEFT : 0) |
         (k->down[KEY_D] ? FF_KEY_RIGHT : 0) | (input.walk ? FF_KEY_WALK : 0) | (input.jump ? FF_KEY_JUMP : 0);
}
#endif
