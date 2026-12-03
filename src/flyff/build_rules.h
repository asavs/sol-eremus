#ifndef FLYFF_BUILD_RULES_H
#define FLYFF_BUILD_RULES_H

// The server's checks for spending stat and skill points, shared by Flaris' server and the client sim

#include "private/build.inc"

enum { FF_STAT_STR, FF_STAT_STA, FF_STAT_DEX, FF_STAT_INT, FF_STAT_COUNT };

// CDPSrvr::OnModifyStatus (DPSrvr.cpp:10382): no negative part, something to add, and the points to pay for it
static b32 ff_stats_spend(i32 *points, i32 *const stat[FF_STAT_COUNT], const i32 add[FF_STAT_COUNT]) {
  i32 sum = 0;
  for (i32 i = 0; i < FF_STAT_COUNT; ++i) {
    if (add[i] < 0) return false;
    sum += add[i];
  }
  if (sum <= 0 || *points < sum) return false;
  for (i32 i = 0; i < FF_STAT_COUNT; ++i) *stat[i] += add[i];
  *points -= sum;
  return true;
}

// CDPSrvr::OnDoUseSkillPoint (DPSrvr.cpp:3263): levels never drop, never pass ExpertMax, and the whole
// request is refused when it costs more than the remaining points
static b32 ff_skills_spend(i32 *level, i32 *points, const i32 *request) {
  i32 change = 0;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    if (request[i] < level[i] || request[i] > ff_job_skills[i].expert_max) {
      log_warn("Flaris: skill points refused (TID_RESKILLPOINT_ERROR) at %", fmt_cstr(ff_job_skills[i].symbol));
      return false;
    }
    change += (request[i] - level[i]) * ff_job_skills[i].points;
  }
  if (!change) return false;
  if (*points < change) {
    log_warn("Flaris: skill points refused (TID_RESKILLPOINT_ERROR), % needed, % left", fmt_i32(change), fmt_i32(*points));
    return false;
  }
  *points -= change;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    if (request[i] > level[i])
      log_info("Flaris: skill % level % -> %", fmt_cstr(ff_job_skills[i].symbol), fmt_i32(level[i]), fmt_i32(request[i]));
    level[i] = request[i];
  }
  return true;
}

#endif
