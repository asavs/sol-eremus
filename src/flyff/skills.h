#ifndef FLYFF_SKILLS_H
#define FLYFF_SKILLS_H

// Skill points: CWndSkillTreeEx staging (client) and CDPSrvr::OnDoUseSkillPoint (server).

#include "private/build.inc"

typedef struct {
  i32 level[FF_JOB_SKILL_COUNT];
  i32 staged[FF_JOB_SKILL_COUNT];
  i32 points, focus;
  b32 warning, close_tree;
} FfSkills;

// ---------- server half ----------

// CDPSrvr::OnDoUseSkillPoint (DPSrvr.cpp:3263): levels never drop, never pass ExpertMax, and the whole
// request is refused when it costs more than the remaining points
static b32 ff_skills_use_points(FfSkills *sk, FfPlay *p, const i32 *request) {
  i32 change = 0;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    if (request[i] < sk->level[i] || request[i] > ff_job_skills[i].expert_max) {
      log_warn("Flaris: skill points refused (TID_RESKILLPOINT_ERROR) at %", fmt_cstr(ff_job_skills[i].symbol));
      return false;
    }
    change += (request[i] - sk->level[i]) * ff_job_skills[i].points;
  }
  if (!change) return false;
  if (p->skill_points < change) {
    log_warn("Flaris: skill points refused (TID_RESKILLPOINT_ERROR), % needed, % left", fmt_i32(change),
             fmt_i32(p->skill_points));
    return false;
  }
  p->skill_points -= change;
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) {
    if (request[i] > sk->level[i])
      log_info("Flaris: skill % level % -> %", fmt_cstr(ff_job_skills[i].symbol), fmt_i32(sk->level[i]), fmt_i32(request[i]));
    sk->level[i] = request[i];
    if (ff_job_skills[i].id == ff_skill_specs[0].id) p->clean_hit = sk->level[i] > 0;
  }
  return true;
}

// ---------- client half ----------

// CWndSkillTreeEx::InitItem copies the player's skills and m_nSkillPoint (WndField.cpp:6695)
static void ff_skills_open(FfSkills *sk, const FfPlay *p) {
  for (i32 i = 0; i < FF_JOB_SKILL_COUNT; ++i) sk->staged[i] = sk->level[i];
  sk->points = p->skill_points;
  sk->focus = 0;
  sk->warning = sk->close_tree = false;
}

// CWndSkillTreeEx::CheckSkill (WndField.cpp:6608)
static b32 ff_skills_check(const FfSkills *sk, const FfPlay *p, i32 i) {
  if (i < 0 || i >= FF_JOB_SKILL_COUNT) return false;
  const FfJobSkill *k = &ff_job_skills[i];
  if (p->level < k->req_level) return false;
  if (k->re_skill1 >= 0 && sk->staged[k->re_skill1] < k->re_level1) return false;
  if (k->re_skill2 >= 0 && sk->staged[k->re_skill2] < k->re_level2) return false;
  return true;
}

// CWndSkillTreeEx::OnLButtonDown focuses an icon only when CheckSkill passes (WndField.cpp:8252)
static b32 ff_skills_select(FfSkills *sk, const FfPlay *p, i32 i) {
  if (!ff_skills_check(sk, p, i)) return false;
  sk->focus = i + 1;
  return true;
}

// WIDC_BUTTON1, the + button (WndField.cpp:8008)
static b32 ff_skills_plus(FfSkills *sk, const FfPlay *p) {
  if (!sk->focus || p->skill_points <= 0) return false;
  i32 i = sk->focus - 1;
  const FfJobSkill *k = &ff_job_skills[i];
  if (k->points > sk->points || sk->staged[i] >= k->expert_max) return false;
  sk->points -= k->points;
  ++sk->staged[i];
  return true;
}

// CWndSkillTreeEx::SubSkillPointDown (WndField.cpp:6506) refunds every skill whose prerequisite fell short
static void ff_skills_drop_dependents(FfSkills *sk, i32 i) {
  for (i32 j = 0; j < FF_JOB_SKILL_COUNT; ++j) {
    const FfJobSkill *k = &ff_job_skills[j];
    b32 short1 = k->re_skill1 == i && k->re_level1 && sk->staged[i] < k->re_level1;
    b32 short2 = k->re_skill2 == i && k->re_level2 && sk->staged[i] < k->re_level2;
    if ((short1 || short2) && sk->staged[j] > 0) {
      sk->points += k->points * sk->staged[j];
      sk->staged[j] = 0;
      ff_skills_drop_dependents(sk, j);
    }
  }
}

// WIDC_BUTTON2, the - button: only below the level the server holds (IsDownPoint, WndField.cpp:6490)
static b32 ff_skills_minus(FfSkills *sk, const FfPlay *p) {
  if (!sk->focus || p->skill_points <= 0) return false;
  i32 i = sk->focus - 1;
  if (sk->staged[i] <= sk->level[i]) return false;
  sk->points += ff_job_skills[i].points;
  --sk->staged[i];
  ff_skills_drop_dependents(sk, i);
  return true;
}

// WIDC_BUTTON3, Reset (WndField.cpp:8040)
static void ff_skills_reset(FfSkills *sk, const FfPlay *p) {
  if (p->skill_points <= 0) return;
  if (sk->points != p->skill_points) ff_skills_open(sk, p);
  sk->focus = 0;
}

// WIDC_BUTTON4, Finish, and the close box (nID 10000) open APP_QUEITMWARNING while points are staged; only the
// close box passes InitItem(TRUE), so either answer also closes the tree (WndField.cpp:8063)
static b32 ff_skills_finish(FfSkills *sk, const FfPlay *p, b32 close) {
  if (sk->points == p->skill_points) return false;
  sk->warning = true;
  sk->close_tree = close;
  return true;
}

// CWndReSkillWarning::OnChildNotify (WndField.cpp:13685); the reply re-runs InitItem (DPClient OnDoUseSkillPoint)
static b32 ff_skills_confirm(FfSkills *sk, FfPlay *p, b32 yes) {
  if (!sk->warning) return false;
  sk->warning = sk->close_tree = false;
  if (!yes) return false;
  b32 ok = ff_skills_use_points(sk, p, sk->staged);
  if (ok) ff_skills_open(sk, p);
  return ok;
}

#endif
