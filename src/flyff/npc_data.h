#ifndef FLYFF_NPC_DATA_H
#define FLYFF_NPC_DATA_H

// the town NPC tables: where each stands, its menus and its dialog scripts

typedef struct { CString caption; u32 id; CString symbol; } FfNpcMenu;
typedef struct {
  u32 type_id, index;
  v3 position;
  CString key, name;
  i32 portrait, portrait_w, portrait_h;
  u32 first_menu, menu_count;
  b32 character;
  i32 script;
  u32 source_quests;
} FfNpc;
// a character.inc key and its menus, as CNpcChecker files any NPC of it the world adds
typedef struct { CString key; u32 first_menu, menu_count; } FfNpcCharacter;
typedef struct { CString name; u32 first_fn, fn_count; } FfNpcScript;
typedef struct { u32 key, first_op, op_count; CString needs; } FfNpcFn;
typedef struct { i32 op, a, b; } FfNpcOp;
// a job instructor's ChangeJob + InitStat body: quest at QS_END, job and level its gate, to the new job
typedef struct { i32 script; u32 key; CString quest; i32 job, level, to; } FfNpcJobChange;
typedef struct { i32 x, y, w, h; } FfNpcRect;
typedef struct {
  i32 plate, w, h;
  CString title, group;
  FfNpcRect text, keys, portrait, enter, group_rect;
  i32 enter_tex[4];
} FfNpcDialogWindow;
enum { FF_NPC_SAY, FF_NPC_ADDKEY, FF_NPC_SPEAK, FF_NPC_EXIT, FF_NPC_LAUNCHQUEST, FF_NPC_REMOVEALLKEY, FF_NPC_REMOVEKEY };
#include "private/npcs.inc"

// ShowMoverMenu's per-character filter (WndWorld.cpp:6671-6676): MMI_GUILDBANKING needs a guild, MMI_ARENA_ENTER a job
// past the base one (IsBaseJob)
static b32 ff_npc_menu_shown(u32 id, b32 base_job) {
  return id != FF_MMI_GUILDBANKING && !(id == FF_MMI_ARENA_ENTER && base_job);
}

#endif
