// The avatar ghost Flaris replicates and the input its owner sends: the server owns every value here
#pragma once

#include "lib/reflect.h"
#include "lib/hzmath.h"
#include "ecs/ecs.h"
#include "netcode/netcode.h"

#define FF_TOWN_PROTOCOL 0x46465457u
#define FF_TOWN_PORT 4470
#define FF_TOWN_PLAYERS 16
#define FF_TOWN_BAG 42      // FF_INVENTORY_MAX
#define FF_TOWN_BANK 126    // FF_BANK_SLOTS * FF_BANK_MAX
#define FF_TOWN_BANKS 3
#define FF_TOWN_PARTS 31    // FF_PARTS_MAX
#define FF_TOWN_QUESTS 100  // FF_MAX_QUEST: CMover::m_aQuest
#define FF_TOWN_DONE 300    // FF_MAX_COMPLETE_QUEST
#define FF_TOWN_FEED 16
#define FF_TOWN_GROUND 64 // things on the ground at once across the town
#define FF_TOWN_SKILLS 4    // job skills a FF_REQ_SKILLS carries
#define FF_TOWN_MOBS 128    // mob ghosts the spawn regions hold at most

// requests: FfInput.op, with a..d its arguments
enum {
  FF_REQ_NONE = 0,
  FF_REQ_BUY,        // a npc, b its stock row in ff_shop_items, d count (OnBuyItem)
  FF_REQ_SELL,       // a npc, b bag slot, c count (OnSellItem)
  FF_REQ_USE,        // a bag slot: equip or consume (DoUseItem)
  FF_REQ_TAKE_OFF,   // a part
  FF_REQ_BANK_PUT,   // a npc, b bank, c bag slot, d count
  FF_REQ_BANK_GET,   // a npc, b bank, c bank slot, d count
  FF_REQ_BANK_PENYA, // a npc, b bank, c Penya as i32 bits: positive deposits
  FF_REQ_QUEST_BEGIN, // a npc, b quest (__QuestBeginYes)
  FF_REQ_QUEST_END,   // a npc, b quest (__QuestEndComplete)
  FF_REQ_ATTACK,      // a mob slot, b its spawn serial, c 0 a swing or 1 Clean Hit (ff_play_action)
  FF_REQ_PICKUP,      // a drop serial
  FF_REQ_STATS,       // a..d STR, STA, DEX, INT to add (OnModifyStatus)
  FF_REQ_SKILLS,      // a..d the job skills' new levels (OnDoUseSkillPoint)
  FF_REQ_TUTORIAL,    // a the guide chapter reached (OnTutorialState)
  FF_REQ_GUEST,       // a, b the low and high half of the guest key this browser or machine keeps
  FF_REQ_REVIVE,      // a dead character back at the lodestar (OnRevivalLodestar)
  FF_REQ_BANK_OPEN,   // a npc, b the PIN's four digits as a number (OnOpenBankWnd, OnConfirmBank)
  FF_REQ_BANK_CLOSE,  // (OnCloseBankWnd)
  FF_REQ_COUNT,
};

// FfFeed.kind: what a request did; refusals carry the v15 text id in a
enum {
  FF_FEED_REFUSED = 1, // a FF_TID_*, b the request
  FF_FEED_ITEM,        // a item, b count gained (negative: lost)
  FF_FEED_PENYA,       // b the change
  FF_FEED_EXP,         // b experience gained
  FF_FEED_LEVEL,       // b the new level
  FF_FEED_QUEST,       // a quest, b FF_QS_* it reached
  FF_FEED_EQUIP,       // a item, b part
  FF_FEED_USED,        // a the consumable spent: its heal lands on the client's pools
  FF_FEED_REVIVED,     // the character stands at the lodestar again
};

// the refusals the server reports (the TID a v15 client shows)
enum {
  FF_TID_INVALID = 1,
  FF_TID_RANGE,             // IsCloseNpc failed: the request is dropped silently in v15
  FF_TID_LACKMONEY,         // TID_GAME_LACKMONEY
  FF_TID_LACKSPACE,         // TID_GAME_LACKSPACE
  FF_TID_QUEST_CONDITION,
  FF_TID_QUEST_NOSPACE,     // TID_QUEST_NOINVENTORYSPACE
  FF_TID_CANNOT_EQUIP,
  FF_TID_TOOFAST,           // a swing before the last one finished
  FF_TID_TARGET,            // the mob is gone, dead or respawned
  FF_TID_SKILL,             // the skill is not learned, not reached or its FP/MP is short
  FF_TID_BUSY,              // the character is already playing on another connection
  FF_TID_FULL,              // the roster has no room for a new character
  FF_TID_KEY,               // the session named no usable key
  FF_TID_BANK_PIN,          // AddconfirmBankPass(0): the bank password does not match
  FF_TID_BANK_CLOSED,       // a bank request with no bank open at that banker
  FF_TID_PRIORITY,          // TID_GAME_PRIORITYITEMPER: IsLoot refused the item to this character
};

// a connection before it plays: it names its key, the server binds it to a character or says why not
enum { FF_SESSION_PENDING, FF_SESSION_REFUSED };
ECS_COMPONENT_TYPEDEF(FfSession);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfSession {
  u32 state;   // FF_SESSION_*
  u32 refused; // FF_TID_* when refused
} FfSession;

// Penya, the bag and the consumable timers: CMover::m_dwGold and m_Inventory, its owner only
ECS_COMPONENT_TYPEDEF(FfPurse);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfPurse {
  i32 penya;
  u32 item[FF_TOWN_BAG];
  i32 count[FF_TOWN_BAG];
  i32 hitpoint[FF_TOWN_BAG];
  f32 cool_until[4];
  f32 maintain_until[2];
} FfPurse;

// the three bank slots of CMover::m_Bank and their Penya, its owner only
ECS_COMPONENT_TYPEDEF(FfBank);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfBank {
  i32 penya[FF_TOWN_BANKS];
  u32 item[FF_TOWN_BANK];
  i32 count[FF_TOWN_BANK];
  i32 hitpoint[FF_TOWN_BANK];
  u32 open;   // CUser::m_bBank: the banker's npc + 1 while the server holds a bank session, else 0
  b32 locked; // the bank PIN is not 0000, so opening asks for it (OnOpenBankWnd, DPSrvr.cpp:3216)
} FfBank;

// what the avatar wears: every viewer draws it
ECS_COMPONENT_TYPEDEF(FfGear);
HZ_REFLECT()
NET_COMPONENT()
typedef struct FfGear {
  u32 item[FF_TOWN_PARTS];
  i32 count[FF_TOWN_PARTS];
  i32 hitpoint[FF_TOWN_PARTS];
} FfGear;

// what every viewer draws of a character: its level, job, sex and hit points
ECS_COMPONENT_TYPEDEF(FfCharacter);
HZ_REFLECT()
NET_COMPONENT()
typedef struct FfCharacter {
  i32 level, job, sex;
  i32 hp, max_hp;
} FfCharacter;

// experience, the points a level gives, stats, skills, mana, fatigue and the guide: its owner only
ECS_COMPONENT_TYPEDEF(FfProgress);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfProgress {
  i64 xp;
  i32 stat_points, skill_points;
  i32 str, sta, dex, intl;
  i32 skill[FF_TOWN_SKILLS];
  i32 mp, fp;
  i32 tutorial; // CMover::m_nTutorialState
} FfProgress;

// CMover::m_aQuest and m_aCompleteQuest, its owner only
ECS_COMPONENT_TYPEDEF(FfQuestLog);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfQuestLog {
  u32 count, done_count;
  u16 id[FF_TOWN_QUESTS];
  i8 state[FF_TOWN_QUESTS];
  u8 patrol[FF_TOWN_QUESTS];
  u16 time[FF_TOWN_QUESTS];
  i16 kills0[FF_TOWN_QUESTS];
  i16 kills1[FF_TOWN_QUESTS];
  u16 done[FF_TOWN_DONE];
} FfQuestLog;

// one CItem on the ground, seen by everyone near it: a kill's Penya seed, or a quest item that found no room in its
// holder's bag (Mover.cpp:7872-7931, 7414-7525)
ECS_COMPONENT_TYPEDEF(FfGround);
HZ_REFLECT()
NET_COMPONENT()
typedef struct FfGround {
  u32 serial; // 0: the slot is empty
  u32 item;   // 0: Penya
  i32 amount;
  u32 holder;     // m_idHolder: roster slot + 1 of the only character who may ever take it, 0 none
  EcsEntity owner; // m_idOwn: the avatar that takes it first, 0 none
  v3 pos;
  f32 dropped, expires;
} FfGround;

// results land here as state: the newest FF_TOWN_FEED entries; a client shows what advanced seq
ECS_COMPONENT_TYPEDEF(FfFeed);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfFeed {
  u32 seq;
  u32 ack; // the last request sequence the server took, accepted or refused
  u32 kind[FF_TOWN_FEED];
  u32 a[FF_TOWN_FEED];
  i32 b[FF_TOWN_FEED];
} FfFeed;

// where the avatar stands: the owner reports it in its input, the server bounds it
ECS_COMPONENT_TYPEDEF(FfBody);
HZ_REFLECT()
NET_COMPONENT()
typedef struct FfBody {
  v3 pos;
  f32 yaw;
} FfBody;

// the client's tick: where it stands and its oldest unanswered request. The request rides every tick under its
// sequence number until FfFeed.ack reaches it, so a lost or late input never loses or repeats it
ECS_COMPONENT_TYPEDEF(FfInput);
HZ_REFLECT()
NET_INPUT()
typedef struct FfInput {
  v3 pos;
  NET_F(.quant = 10000) f32 yaw;
  u32 seq; // the request's sequence number; the server takes each one once
  u32 op;  // FF_REQ_*
  u32 a, b, c, d;
} FfInput;

// the server's bookkeeping of an avatar: never sent
ECS_COMPONENT_TYPEDEF(FfAvatar);
HZ_REFLECT()
typedef struct FfAvatar {
  u32 connection, slot;
  u32 applied; // the last request sequence taken
  f32 budget; // metres the next inputs may move
  u64 rng;
  f64 attack_ready; // when the next swing may land
  f64 recovery_at;  // the next three-second recovery
  f64 attack_mode;  // until when IsAttackMode holds: no standing recovery before it (Mover.cpp:8384-8405)
  u32 bank_pin;     // CUser::m_szBankPass as a number, 0 for the default 0000
  u32 bank_npc;     // the banker npc + 1 of the open bank session, 0 when none
  b32 replaced;     // the server moved it (REPLACE): inputs from the old place count only once one is near the new
} FfAvatar;

// a spawn region's mob: the server owns its life; every viewer animates what changes
enum { FF_TOWN_MOB_EMPTY, FF_TOWN_MOB_ALIVE, FF_TOWN_MOB_CORPSE };
ECS_COMPONENT_TYPEDEF(FfMob);
HZ_REFLECT()
NET_COMPONENT()
typedef struct FfMob {
  v3 pos;
  u32 slot, spec, state, serial; // slot: its place in the spawn table, spec: ff_mob_specs, serial: counts its spawns
  i32 hp, max_hp;
  u32 hits;  // landed hits so far: a viewer plays the damage motion when it moves
  f32 died;  // server seconds of its death, for the corpse
} FfMob;

NET_GHOST(.mode = NET_GHOST_OWNER_PREDICTED, .input = FfInput, .position = body.pos)
typedef struct FfAvatarGhost {
  FfBody body;
  FfGear gear;
  FfCharacter character;
  FfProgress progress;
  FfPurse purse;
  FfBank bank;
  FfQuestLog quests;
  FfFeed feed;
  NET_LOCAL FfAvatar avatar;
} FfAvatarGhost;

NET_GHOST(.mode = NET_GHOST_OWNER_PREDICTED, .input = FfInput)
typedef struct FfSessionGhost {
  FfSession session;
  NET_LOCAL FfAvatar avatar;
} FfSessionGhost;

NET_GHOST(.mode = NET_GHOST_INTERPOLATED, .position = mob.pos)
typedef struct FfMobGhost {
  FfMob mob;
} FfMobGhost;

NET_GHOST(.mode = NET_GHOST_INTERPOLATED, .position = ground.pos)
typedef struct FfGroundGhost {
  FfGround ground;
} FfGroundGhost;
