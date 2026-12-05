#ifndef FLYFF_PLAY_KEYS_H
#define FLYFF_PLAY_KEYS_H

// the keyboard's owner for a frame, after ff_keys_update read its messages into table: an editor that holds it
// (typing: chat, an amount, a PIN form) takes every key from the world, the HUD and the Action Slot, and an Enter that
// opens the chat line (enter_chat) takes the messages after it; world is the view the world's steps read
static void ff_play_keys_own(FfKeys *world, const FfKeys *table, FfPlayHud *hud, InputSystem *in, AppButton *held,
                             const AppInputEvents *events, b32 typing, b32 enter_chat, b32 modal) {
  u32 end = ff_keys_world_end(events, typing, enter_chat);
  ff_keys_world(world, table, events, typing, end);
  ff_hud_hold_keys(hud, in, held, events, typing, end, modal);
}
#endif
