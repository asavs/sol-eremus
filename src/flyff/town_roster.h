#pragma once

#include "lib/reflect.h"
#include "lib/array.h"
#include "lib/hzmath.h"

// The v8 file contract: v5, the buffs v6 added, the Action Slot v7 added and the first-job skills v8 added. These
// widths and field names belong to the file, not the net components.
#define FF_TOWN_ROSTER 1024

HZ_REFLECT()
typedef struct FfRosterStack {
  u32 slot, item;
  i32 count, hitpoint;
} FfRosterStack;

HZ_REFLECT()
typedef struct FfRosterQuest {
  u16 id;
  i8 state;
  u8 patrol;
  u16 time;
  i16 kills0, kills1;
} FfRosterQuest;

// a held buff and the ticks it has left (CBuffMgr's save, buff.cpp:124-145)
HZ_REFLECT()
typedef struct FfRosterBuff {
  u16 skill;
  u8 level;
  u32 remaining;
} FfRosterBuff;

// a learned first-job skill by its propSkill id and level, as m_aJobSkill saves dwSkill and dwLevel
// (DbManagerFun.cpp:1000-1012)
HZ_REFLECT()
typedef struct FfRosterSkill {
  u32 id;
  u8 level;
} FfRosterSkill;

HZ_REFLECT()
typedef struct FfRosterEntry {
  u32 kind;
  FixedArray(u8, 64) player;
  u64 guest;
  v3 position;
  f32 yaw;
  i32 level, job, sex, hp, max_hp;
  i64 xp;
  i32 stat_points, skill_points, str, sta, dex, intl;
  i32 skill[4]; // the Vagrant's MAX_JOB_SKILL levels in ff_job_skills order, the fourth always 0
  i32 mp, fp, tutorial, penya;
  FixedArray(FfRosterStack, 42) bag;
  FixedArray(FfRosterStack, 31) gear;
  FixedArray(FfRosterStack, 126) bank;
  i32 bank_penya[3];
  u32 bank_pin;
  f32 cooldown_remaining[4];
  f32 maintain_remaining[2];
  FixedArray(FfRosterQuest, 100) quests;
  FixedArray(u16, 300) completed;
  // v7's fields come before rng and buffs: a non-last character ends at its struct's last field, so a v6 file's
  // characters, which end at buffs, read one by one
  u8 action_slot[5]; // CUserTaskBar::m_aSlotQueue as job skill + 1, 0 empty, saved with m_SkillBar (DbManagerFun.cpp:1015)
  i32 action_point;  // m_nActionPoint, serialized with the task bar (UserTaskBar.cpp:127, 167)
  FixedArray(FfRosterSkill, 42) skills; // v8: the first job's learned skills, MAX_SKILL_JOB less the Vagrant's three
  u64 rng;
  FixedArray(FfRosterBuff, 28) buffs;
} FfRosterEntry;

HZ_REFLECT()
typedef struct FfRosterFile {
  FixedArray(FfRosterEntry, FF_TOWN_ROSTER) characters;
} FfRosterFile;
