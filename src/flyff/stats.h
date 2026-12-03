#ifndef FLYFF_STATS_H
#define FLYFF_STATS_H

// Stat points: the CWndCharInfo staging buttons (client) and CDPSrvr::OnModifyStatus (server).

#include "build_rules.h"

typedef struct {
  i32 count[FF_STAT_COUNT];
  b32 confirm;
} FfStatStage;

// ---------- server half ----------

// CDPSrvr::OnModifyStatus on the sim's own character
static b32 ff_stats_modify(FfPlay *p, i32 str, i32 sta, i32 dex, i32 intl) {
  i32 *const stat[FF_STAT_COUNT] = {&p->strength, &p->stamina, &p->dexterity, &p->intelligence};
  const i32 add[FF_STAT_COUNT] = {str, sta, dex, intl};
  if (!ff_stats_spend(&p->stat_points, stat, add)) return false;
  ff_play_pools(p, false);
  log_info("Flaris: modify_status str % sta % dex % int %, % points left", fmt_i32(str), fmt_i32(sta), fmt_i32(dex),
           fmt_i32(intl), fmt_i32(p->stat_points));
  return true;
}

// ---------- client half ----------

static i32 ff_stats_staged(const FfStatStage *c) {
  return c->count[0] + c->count[1] + c->count[2] + c->count[3];
}

// CWndCharInfo constructor zeroes the staged counts (WndField.cpp:2947)
static void ff_stats_open(FfStatStage *c) { *c = (FfStatStage){0}; }

// CWndCharInfo::OnChildNotify plus buttons 101/104/107/110 (WndField.cpp:3624); Process disables them
// once the staged points use every remaining point (WndField.cpp:3766)
static b32 ff_stats_plus(FfStatStage *c, const FfPlay *p, i32 stat) {
  if (c->confirm || stat < 0 || stat >= FF_STAT_COUNT || p->stat_points - ff_stats_staged(c) <= 0) return false;
  ++c->count[stat];
  return true;
}

// minus buttons 102/105/108/111; Process enables one only while its count is above zero (WndField.cpp:3743)
static b32 ff_stats_minus(FfStatStage *c, i32 stat) {
  if (c->confirm || stat < 0 || stat >= FF_STAT_COUNT || c->count[stat] <= 0) return false;
  --c->count[stat];
  return true;
}

// Reset button 113 (WndField.cpp:3659)
static void ff_stats_reset(FfStatStage *c) {
  if (!c->confirm) c->count[0] = c->count[1] = c->count[2] = c->count[3] = 0;
}

// Apply button 112 opens APP_STATE_CONFIRM when anything is staged (WndField.cpp:3651)
static b32 ff_stats_apply(FfStatStage *c) {
  if (!ff_stats_staged(c)) return false;
  c->confirm = true;
  return true;
}

// CWndStateConfirm::OnChildNotify (WndField.cpp:4444): WIDC_YES takes the staged counts for SendModifyStatus;
// WIDC_NO only closes the dialog
static b32 ff_stats_take(FfStatStage *c, b32 yes, i32 add[FF_STAT_COUNT]) {
  if (!c->confirm) return false;
  c->confirm = false;
  if (!yes) return false;
  for (i32 i = 0; i < FF_STAT_COUNT; ++i) add[i] = c->count[i], c->count[i] = 0;
  return true;
}

static b32 ff_stats_confirm(FfStatStage *c, FfPlay *p, b32 yes) {
  i32 add[FF_STAT_COUNT] = {0};
  return ff_stats_take(c, yes, add) && ff_stats_modify(p, add[0], add[1], add[2], add[3]);
}

#endif
