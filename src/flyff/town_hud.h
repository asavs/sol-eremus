#ifndef FF_TOWN_HUD_H
#define FF_TOWN_HUD_H

static b32 ff_town_ask_stop(void *asks) { return ff_town_ask(asks, FF_REQ_SKILL_STOP, 0, 0, 0, 0) != 0; }

// the Action Slot as the server holds it: the HUD draws its slots and points, and an edit, a start or a stop of it is
// a request (OnSkillTaskBar, OnUseSkill's SUT_QUEUESTART, OnEndSkillQueue)
static void ff_town_client_bar(FfTownSeen *view, FfTownAsks *asks, FfPlayHud *hud, FfPlay *p) {
  const FfSkillBar *bar = &view->said.skill_bar;
  // the frame's play mirrors the snapshot's cast before anything here dispatches against it
  p->casting = view->said.cast.slot != 0;
  if (hud->bar_dirty) {
    u32 packed = 0;
    b32 jobs = true;
    for (i32 i = 0; i < hud->draft_count; ++i) {
      u32 job = ff_town_job_of_slot(hud->draft[i]);
      jobs = jobs && job, packed |= job << (6 * i);
    }
    if (!jobs) ff_hud_message(hud, p, "The action slot accepts melee skills.");
    if (!jobs || ff_town_ask(asks, FF_REQ_SKILL_BAR, packed, 0, 0, 0)) hud->bar_dirty = false;
  }
  hud->drafting = hud->bar_dirty || ff_town_asking(asks, FF_REQ_SKILL_BAR);
  hud->count = 0;
  for (i32 i = 0; i < FF_TOWN_ACTION_SLOTS && bar->slot[i]; ++i) hud->queue[hud->count++] = ff_town_slot_of_job(bar->slot[i]);
  hud->action_point = bar->action_point;
  p->bar_running = bar->queue >= 0;
  ff_hud_remote_intent(hud, p, bar->queue >= 0, view->attack_request != 0, ff_town_ask_stop, asks);
  // the server runs each later slot from where the avatar stands: out of the skill's reach it follows the target
  // until the server's arrival test starts it (MoverMsg.cpp:389-419, MoverMove.cpp:279-325)
  if (bar->queue >= 0 && bar->approach && !hud->halting && !hud->stop && p->cmd_target < 0 && p->hp > 0 &&
      bar->target < p->count && p->mobs[bar->target].serial == bar->serial && ff_play_targetable(&p->mobs[bar->target])) {
    p->cmd = FF_PLAY_FOLLOW, p->cmd_target = (i32)bar->target, p->cmd_serial = bar->serial;
    p->dest_slot = ff_town_slot_of_job(bar->slot[bar->queue]);
  }
  if (!hud->launch) return;
  hud->launch = false;
  // CMD_SetUseSkill answers a running cast with its cancel alone, target or not, and the bar gives up
  // (MoverMsg.cpp:194-200; UseSkillQueue, WndTaskBar.cpp:2228-2252)
  if (p->casting) {
    if (hud->count) ff_play_use(p, hud->queue[0]);
    hud->intent = false;
    return;
  }
  // the approach runs as the slot's own shortcut, and its request is the one that starts the bar
  if (bar->queue < 0 && hud->count && ff_play_use(p, hud->queue[0])) p->queue_slot = hud->queue[0];
  else {
    hud->intent = false;
    ff_hud_message(hud, p, "Action unavailable: check target, skill and resources.");
  }
}

// a taskbar buff or heal: FF_REQ_SKILL_CAST on the character picked in the party window, else the caster; a WUI_NOW
// or EXT_SELFCHGPARAMET skill always on the caster; a rider sends nothing (CMD_SetUseSkill, MoverMsg.cpp:176,
// 207-226, 386-393)
static void ff_town_client_cast(FfTownAsks *asks, FfPlayHud *hud, u32 picked, b32 flying) {
  u32 job = hud->cast_job;
  hud->cast_job = 0;
  if (!job || flying) return;
  const FfJobSkillCast *c = &ff_job_skill_casts[job - 1];
  ff_town_ask(asks, FF_REQ_SKILL_CAST, job, c->now || c->exe == FF_EXT_SELFCHGPARAMET ? 0 : picked, 0, 0);
}

#endif
