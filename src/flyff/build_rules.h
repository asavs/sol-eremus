#ifndef FLYFF_BUILD_RULES_H
#define FLYFF_BUILD_RULES_H

// The server's checks for spending stat and skill points, shared by Flaris' server and the client sim

#include "private/build.inc"

enum { FF_STAT_STR, FF_STAT_STA, FF_STAT_DEX, FF_STAT_INT, FF_STAT_COUNT };

// CDPSrvr::OnModifyStatus (DPSrvr.cpp:10392-10404): no negative part, something to add, and the points to pay for
// it. Each part is bounded by the points before the sum, and the sum is 64-bit, so no addition can overflow
static b32 ff_stats_spend(i32 *points, i32 *const stat[FF_STAT_COUNT], const i64 add[FF_STAT_COUNT]) {
  i64 sum = 0;
  for (i32 i = 0; i < FF_STAT_COUNT; ++i) {
    if (add[i] < 0 || add[i] > *points) return false;
    sum += add[i];
  }
  if (sum <= 0 || sum > *points) return false;
  for (i32 i = 0; i < FF_STAT_COUNT; ++i) *stat[i] += (i32)add[i];
  *points -= (i32)sum;
  return true;
}

// one job skill's new level in a FF_REQ_SKILLS word
static u32 ff_skill_half(i32 i, i32 level) { return (u32)(i + 1) << 8 | (u32)level; }

// CWndSkillTreeEx::CheckSkill (WndField.cpp:6608): the skill is one of the character's m_aJobSkill, the Vagrant's or
// its own job's (Mover.cpp:1487-1498), the character's level reaches the skill's and the prerequisite skills reach
// their levels among the given ones
static b32 ff_skill_allowed(const i32 *level, i32 character_level, i32 job, i32 i) {
  if (i < 0 || i >= FF_JOB_SKILL_COUNT) return false;
  const FfJobSkill *k = &ff_job_skills[i];
  if (k->kind != FF_JTYPE_BASE && k->job != job) return false;
  if (character_level < k->req_level) return false;
  if (k->re_skill1 >= 0 && level[k->re_skill1] < k->re_level1) return false;
  if (k->re_skill2 >= 0 && level[k->re_skill2] < k->re_level2) return false;
  return true;
}

// CDPSrvr::OnDoUseSkillPoint (DPSrvr.cpp:3263-3296): levels never drop, never pass ExpertMax, and the whole
// request is refused when it costs more than the remaining points. v15's server leaves the level and prerequisite
// gate to the client's CheckSkill; this server applies it to every skill the request raises
static b32 ff_skills_spend(i32 *level, i32 *points, const i32 *request, i32 character_level, i32 job) {
  i32 change = 0;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    if (request[i] < level[i] || request[i] > ff_job_skills[i].expert_max ||
        (request[i] > level[i] && !ff_skill_allowed(request, character_level, job, i))) {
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
