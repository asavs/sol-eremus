#ifndef FLYFF_STATS_H
#define FLYFF_STATS_H

// Stat points: the CWndCharInfo staging buttons (client) and CDPSrvr::OnModifyStatus (server).

enum { FF_STAT_STR, FF_STAT_STA, FF_STAT_DEX, FF_STAT_INT, FF_STAT_COUNT };

typedef struct {
  i32 count[FF_STAT_COUNT];
  b32 confirm;
} FfStatStage;

// ---------- server half ----------

// CDPSrvr::OnModifyStatus (DPSrvr.cpp:10382)
static b32 ff_stats_modify(FfPlay *p, i32 str, i32 sta, i32 dex, i32 intl) {
  i32 sum = str + sta + dex + intl;
  if (str < 0 || sta < 0 || dex < 0 || intl < 0 || sum <= 0 || p->stat_points < sum) return false;
  p->strength += str;
  p->stamina += sta;
  p->dexterity += dex;
  p->intelligence += intl;
  p->stat_points -= sum;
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

// CWndStateConfirm::OnChildNotify (WndField.cpp:4444): WIDC_YES sends SendModifyStatus and clears the
// staged counts; WIDC_NO only closes the dialog
static b32 ff_stats_confirm(FfStatStage *c, FfPlay *p, b32 yes) {
  if (!c->confirm) return false;
  c->confirm = false;
  if (!yes) return false;
  b32 ok = ff_stats_modify(p, c->count[0], c->count[1], c->count[2], c->count[3]);
  c->count[0] = c->count[1] = c->count[2] = c->count[3] = 0;
  return ok;
}

#endif
