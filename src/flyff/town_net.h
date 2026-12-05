// The avatar ghost Flaris replicates and the input its owner sends: the server owns every value here
#pragma once

#include "lib/reflect.h"
#include "lib/hzmath.h"
#include "ecs/ecs.h"
#include "netcode/netcode.h"

#define FF_TOWN_PROTOCOL 0x4646545cu
#define FF_TOWN_PORT 4470
#define FF_TOWN_PLAYERS 16
#define FF_TOWN_BAG 42      // FF_INVENTORY_MAX
#define FF_TOWN_BANK 126    // FF_BANK_SLOTS * FF_BANK_MAX
#define FF_TOWN_BANKS 3
#define FF_TOWN_PARTS 31    // FF_PARTS_MAX
#define FF_TOWN_QUESTS 100  // FF_MAX_QUEST: CMover::m_aQuest
#define FF_TOWN_DONE 300    // FF_MAX_COMPLETE_QUEST
#define FF_TOWN_FEED 16
#define FF_TOWN_SWINGS 4 // ATK1 through ATK4 before another attack request
#define FF_TOWN_GROUND 64 // things on the ground at once across the town
#define FF_TOWN_SKILLS 45   // MAX_SKILL_JOB (Mover.h:95): MAX_JOB_SKILL 3, MAX_EXPERT_SKILL 20, MAX_PRO_SKILL 20, 1, 1
#define FF_TOWN_MOBS 160    // mob ghosts the spawn regions hold at most
#define FF_TOWN_BUFFS 28    // MAX_SKILLBUFF_COUNT (SkillInfluence.h:11)
#define FF_TOWN_ACTION_SLOTS 5 // MAX_SLOT_QUEUE (ProjectCmn.h:902)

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
  FF_REQ_ATTACK,      // a mob slot, b its spawn serial, c 0 a swing or a job skill + 1, d 1 starts the Action Slot
                      // (OnUseSkill's SUT_QUEUESTART)
  FF_REQ_PICKUP,      // a drop serial
  FF_REQ_STATS,       // a..d STR, STA, DEX, INT to add (OnModifyStatus)
  FF_REQ_SKILLS,      // a..d up to eight job skills' new levels (OnDoUseSkillPoint), two to a word, each half
                      // ff_skill_half's (job skill + 1) << 8 | level, ascending; 0 halves name none
  FF_REQ_TUTORIAL,    // a the guide chapter reached (OnTutorialState)
  FF_REQ_GUEST,       // a, b the low and high half of the guest key this browser or machine keeps
  FF_REQ_REVIVE,      // a dead character back at the lodestar (OnRevivalLodestar)
  FF_REQ_BANK_OPEN,   // a npc, b the PIN's four digits as a number (OnOpenBankWnd, OnConfirmBank)
  FF_REQ_BANK_CLOSE,  // (OnCloseBankWnd)
  FF_REQ_NPC_BUFF,    // a npc: its SetBuffSkill buffs (OnNPCBuff)
  FF_REQ_BANK_PIN,    // a the old PIN, b the new one, each four digits as a number (OnChangeBankPass)
  FF_REQ_SKILL_BAR,   // a the Action Slot's five slots, six bits each: a job skill + 1, 0 empty (OnSkillTaskBar)
  FF_REQ_SKILL_STOP,  // the Action Slot stops (OnEndSkillQueue)
  FF_REQ_CAST_CANCEL, // a command given while an item's cast runs, which only cancels it (MoverMsg.cpp:182-208)
  FF_REQ_PARTY_INVITE, // a the invitee's roster slot + 1 (SendPartyMemberRequest)
  FF_REQ_PARTY_ACCEPT, // the pending invite's YES (SendAddPartyMember)
  FF_REQ_PARTY_DECLINE, // a 0, or 3 from the refuse-party option (SendPartyMemberCancle)
  FF_REQ_PARTY_LEAVE,  // (SendRemovePartyMember naming itself)
  FF_REQ_PARTY_KICK,   // a the member's roster slot + 1 (SendRemovePartyMember)
  FF_REQ_PARTY_LEADER, // a the member's roster slot + 1 (SendPartyChangeLeader)
  FF_REQ_PARTY_ITEM,   // a the item share mode 0-3 (SendChangeShareItem)
  FF_REQ_PARTY_EXP,    // a the EXP share mode 0-3 (SendChangeShareExp)
  FF_REQ_SKILL_CAST,   // a a job skill + 1, b the target's roster slot + 1, 0 the caster (OnUseSkill's idFocusObj)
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
  FF_FEED_BUFF,        // a skill, b level: a buff cast or its time renewed (AddSetSkillState)
  FF_FEED_BUFF_LEVEL,  // a skill: TID_GAME_NPCBUFF_LEVELLIMIT, the level is outside its SetBuffSkill range
  FF_FEED_BUFF_FAILED, // a skill: TID_GAME_NPCBUFF_FAILED, the matching Assist buff is held
  FF_FEED_BANK_PIN,    // AddChangeBankPass(1): the server keeps the new bank PIN
  FF_FEED_STRUCK,      // a mob's strike: a its spawn slot | FF_AF_* << 16, b the HP it took (0 on a miss)
  FF_FEED_DEATH,       // a the spawn slot of the mob whose strike killed the character
  FF_FEED_NOTICE,      // a FF_TID_* the server told the player of a request that went ahead, b the request
  FF_FEED_PARTY,       // a FF_PARTY_*, b the roster slot + 1 it names, or the party's new level
  FF_FEED_REAP_FROM,   // a item: TID_GAME_REAPITEM "name from item", b the receiver's roster slot + 1
};

// FfFeed.a of FF_FEED_PARTY: the party texts a v15 client shows (DPClient.cpp:4338-4481, 4929-4941)
enum {
  FF_PARTY_INVITED = 1, // PARTYREQEST: b the leader inviting
  FF_PARTY_CREATE,      // TID_GAME_PARTYCREATE
  FF_PARTY_JOIN1,       // TID_GAME_PARTYJOIN1: b the member who joined
  FF_PARTY_JOIN2,       // TID_GAME_PARTYJOIN2: b the leader whose party it joined
  FF_PARTY_REMOVE,      // TID_GAME_PARTYREMOVE: b the member who left
  FF_PARTY_EXIT,        // TID_GAME_PARTYEXIT
  FF_PARTY_DESTROY,     // TID_GAME_PARTYDESTROY
  FF_PARTY_LEADER,      // AddPartyChangeLeader: b the new leader
  FF_PARTY_OFFLINE,     // PP_REMOVE 1: b the member who went
  FF_PARTY_ONLINE,      // PP_REMOVE 0: b the member who came back
  FF_PARTY_LEVEL,       // TID_GAME_PARTYLUP, TID_GAME_TROUPEUP at 10: b the new level
  FF_PARTY_DECLINED,    // TID_GAME_PARTYFAILINVATE: b the invitee who said no
  FF_PARTY_DENIED,      // TID_GAME_PARTYDENY: b the invitee whose option refuses parties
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
  FF_TID_SKILL,             // the skill's MP is short
  FF_TID_BUSY,              // the character is already playing on another connection
  FF_TID_FULL,              // the roster has no room for a new character
  FF_TID_KEY,               // the session named no usable key
  FF_TID_BANK_PIN,          // AddconfirmBankPass(0): the bank password does not match
  FF_TID_BANK_CLOSED,       // a bank request with no bank open at that banker
  FF_TID_PRIORITY,          // TID_GAME_PRIORITYITEMPER: IsLoot refused the item to this character
  FF_TID_HAND,              // the hand holds no weapon this port resolves (ff_hand_specs)
  FF_TID_SLOTFULL,          // AddBankIsFull: TID_GAME_SLOTFULL, the bank or the bag cannot take the stack
  FF_TID_REQFP,             // TID_GAME_REQFP: the skill needs more FP than the character has
  FF_TID_BLOCKTARGETING,    // TID_GAME_BLOCKTARGETING: something stands between the arrived avatar and its target
  FF_TID_RESKILLPOINT,      // TID_RESKILLPOINT_ERROR: a rank past ExpertMax, below the current one, or short of points
  FF_TID_SKILLLEVEL1,       // DoUseSkill's AddText("SkillLevel1 "): the prerequisite skill's rank is short
  FF_TID_BLINK_LIMIT,       // TID_PK_BLINK_LIMIT: a cast already runs, or its item left the bag before it completed
  FF_TID_LIMITHP,           // TID_GAME_LIMITHP: food past dwAbilityMin heals only 30% (DoUseItemFood)
  FF_TID_LIMITMP,           // TID_GAME_LIMITMP: the same for MP
  FF_TID_LIMITFP,           // TID_GAME_LIMITFP: the same for FP
  FF_TID_PARTY_LEADER,      // TID_DIAG_0007: not the party's leader, or the party is full
  FF_TID_FULLPARTY1,        // TID_GAME_FULLPARTY1: party level 1-5
  FF_TID_FULLPARTY2,        // TID_GAME_FULLPARTY2: party level 6-9
  FF_TID_FULLPARTY3,        // TID_GAME_FULLPARTY3
  FF_TID_PARTY_OTHERSVR,    // TID_GAME_PARTYINVATEOTHERSVR: the invitee is not connected
  FF_TID_PARTY_OTHER,       // TID_GAME_PARTYOTHER: the invitee is in another party
  FF_TID_PARTY_EXISTCHR,    // TID_GAME_PARTYEXISTCHR: the invitee is already in this one
  FF_TID_BATTLE_NOTPARTY,   // TID_GAME_BATTLE_NOTPARTY: the invitee is in attack mode
  FF_TID_PARTY_DIFFERENT,   // TID_GAME_DIFFRENTPARTY
  FF_TID_PARTY_NOINVITE,    // TID_GAME_PARTYNOINVATE: only the leader may add members
  FF_TID_PARTY_MASTER,      // TID_GAME_PARTY_ALREADYMASTER
  FF_TID_PARTY_NOTMEMBER,   // TID_GAME_PARTYNOTEXMEMBER
  FF_TID_PARTY_NONE,        // TID_GAME_NOPARTY
  FF_TID_WRONGITEM,         // TID_GAME_WRONGITEM: the held item is not the hold the skill asks for
  FF_TID_SKILLLEVEL2,       // DoUseSkill's AddText("SkillLevel2 "): the second prerequisite skill's rank is short
  FF_TID_NOTELEWEAPON,      // TID_SKILL_NOTELEWEAPON: no weapon in hand carries an element
  FF_TID_DONOTUSEBUFF,      // TID_GAME_DONOTUSEBUFF: the target holds this buff at a higher level
  FF_TID_FLIGHT_NOUSE,      // TID_PK_FLIGHT_NOUSE: an item with a ready time, used while riding
  FF_TID_USINGNOTLEVEL,     // TID_GAME_USINGNOTLEVEL: a Blinkwing's dwLimitLevel1 is above the level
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

// an item's ready time (STATE_BASEMOTION_MODE), its owner only, never saved: a new mover starts with none
// (Mover.cpp:471-472). slot is m_dwUseItemId as the bag slot + 1, FF_TOWN_CAST_LOST once that stack left the bag
// (GetAtId then fails, User.cpp:389-398); item the item it held; end m_nReadyTime as the tick the cast completes
#define FF_TOWN_CAST_LOST (FF_TOWN_BAG + 1)
ECS_COMPONENT_TYPEDEF(FfCast);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfCast {
  u32 slot, item, end;
} FfCast;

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
  u8 skill[FF_TOWN_SKILLS]; // ranks, none past an ExpertMax of 20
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
  b32 mob;         // m_bDropMob: a death dropped it, so a party shares it (MoverEquip.cpp:2316; MoverActEvent.cpp:2501)
  v3 pos;
  u32 drop_tick; // the server tick it fell; it lies FF_TOWN_DROP_TICKS more
} FfGround;

// results land here as state: the newest FF_TOWN_FEED entries; a client shows what advanced seq
ECS_COMPONENT_TYPEDEF(FfFeed);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfFeed {
  u32 seq;
  u32 ack; // the last request sequence the server took, accepted or refused
  u32 refused; // FF_TID_* for ack, zero on success
  u32 accepted_attack; // request sequence of the last attack the server started
  u32 kind[FF_TOWN_FEED];
  u32 a[FF_TOWN_FEED];
  i32 b[FF_TOWN_FEED];
  u32 req[FF_TOWN_FEED]; // the request sequence an entry answers, 0 for one no request made
} FfFeed;

// where the avatar stands and faces: the server's motion step moves it, its owner predicts it
ECS_COMPONENT_TYPEDEF(FfBody);
HZ_REFLECT()
NET_COMPONENT()
typedef struct FfBody {
  v3 pos;
  f32 yaw;
  f32 flight_pitch; // CObj::m_fAngX in degrees while flying, positive nose down; 0 on the ground
} FfBody;

// FfInput.keys: the levels ControlGround reads each pass (WndWorldControlPlayer.cpp:383-553), the pass's ClearDest,
// the held attack (button or auto-attack) a basic swing's end reads (ActionMoverState.cpp:802-831), and whether the
// mover still has a destination. WALK_POLL marks the newest counted X command on its input tick: the periodic poll
// follows the world step (WndWorld.cpp:8500,8535-8537); the button-message command precedes it (:7112).
enum {
  FF_KEY_AHEAD = 1u << 0,
  FF_KEY_BACK = 1u << 1,
  FF_KEY_LEFT = 1u << 2,
  FF_KEY_RIGHT = 1u << 3,
  FF_KEY_WALK_POLL = 1u << 4,
  FF_KEY_JUMP = 1u << 5,
  FF_KEY_CLEAR = 1u << 6,
  FF_KEY_LOCKED = 1u << 7,
  FF_KEY_CHAIN = 1u << 8,
  FF_KEY_DEST = 1u << 9,
};

// the client's tick: the movement it asks for and its oldest unanswered request. A new destination comes with a new
// click count, so a late or repeated input sets it once. The request rides every tick under its sequence number until
// FfFeed.ack reaches it, so a lost or late input never loses or repeats it
ECS_COMPONENT_TYPEDEF(FfInput);
HZ_REFLECT()
NET_INPUT()
typedef struct FfInput {
  NET_F(.max = 1024) u32 keys; // FF_KEY_*; overflow clamps to the unused bit, no key down
  NET_F(.max = 32768) v3 dest; // bounds the whole Madrigal play space (FF_TOWN_SPACE)
  u32 click;
  u32 walk_count;
  // in flight W looks down, S up, A and D turn; these count, never reset: Space presses and the mouse's signed pixel
  // moves (modular sums). The server takes each new count once, so a lost or repeated input loses or repeats nothing
  u32 flight_count, flight_mouse_x, flight_mouse_y;
  NET_F(.max = 1) NetInputEvent action;
  u32 seq; // the request's sequence number; the server takes each one once
  NET_F(.max = 33) u32 op; // overflow clamps to FF_REQ_COUNT, never a valid operation
  u32 a, b, c, d;
} FfInput;

// FfStride.flags: FfMotion's and FfSwing's flags
enum {
  FF_STRIDE_WALK = 1u << 0,
  FF_STRIDE_DEST = 1u << 1,
  FF_STRIDE_DEST_X = 1u << 2,
  FF_STRIDE_DEST_Z = 1u << 3,
  FF_STRIDE_LATCH = 1u << 4,
  FF_STRIDE_LOCKED = 1u << 5,
  FF_STRIDE_SWING = 1u << 7,
  FF_STRIDE_SWING_END = 1u << 8,
  FF_STRIDE_SWING_SKILL = 1u << 9,
};

// the avatar's mover between ticks beside FfBody: FfMotion and the swing's FfSwing, whose clip is an ff_motion_defs
// index + 1. Only its owner gets it, so a rollback restarts from the server's numbers. target and serial are the
// swing's mob; swings, contacts and releases count the swings started, the hit markers reached and the swings let
// go, for the server's tick and the owner to act on once
ECS_COMPONENT_TYPEDEF(FfStride);
HZ_REFLECT()
NET_COMPONENT(.send = NET_SEND_PREDICTED, .owner = NET_OWNER_ONLY)
typedef struct FfStride {
  NET_F(.smooth = NET_SMOOTH_NONE) v3 dest;
  NET_F(.smooth = NET_SMOOTH_NONE) f32 angle;
  NET_F(.smooth = NET_SMOOTH_NONE) f32 vy;
  i32 move, jump, turn, ground;
  u32 flags, click, walk_count;
  u32 clip;
  NET_F(.smooth = NET_SMOOTH_NONE) f32 old;
  NET_F(.smooth = NET_SMOOTH_NONE) f32 frame;
  NET_F(.smooth = NET_SMOOTH_NONE) f32 last;
  NET_F(.smooth = NET_SMOOTH_NONE) f32 step;
  i32 pause, fired;
  u32 target, serial;
  i32 combo, skill, rank; // the ATKn swung, and a melee skill's job skill + 1 at its learned level
  u32 swings, contacts, releases;
  u32 hits; // the current swing's contacts, from 0 at its start
  u32 started_clip[FF_TOWN_SWINGS];
  f32 started_speed[FF_TOWN_SWINGS];
} FfStride;

// the owner's flight mover beside FfStride while a ride is worn: the input counts taken, OBJSTAF_ACC and the
// move state and thrust, and m_vDelta. Only its owner gets it, predicted as the stride is
ECS_COMPONENT_TYPEDEF(FfFlight);
HZ_REFLECT()
NET_COMPONENT(.send = NET_SEND_PREDICTED, .owner = NET_OWNER_ONLY)
typedef struct FfFlight {
  u32 flight_count, flight_mouse_x, flight_mouse_y; // the input counts taken (FfInput)
  u32 flight_item;  // the ride the flight state belongs to; another one resets it (ff_flight_mount)
  u32 flight_on;    // OBJSTAF_ACC: propulsion toggled on
  u32 flight_move;  // FF_FLIGHT_MOVE_*: the move state ControlFlying's FORWARD/STAND left
  u32 flight_thrust; // m_fAccPower is the ride's thrust (set by FMOVE, cleared by STAND)
  u32 flight_look;  // FF_FLIGHT_LOOK_*
  u32 flight_attr;  // the terrain attribute this tick's flight collision met (FF_ATTR_*)
  NET_F(.smooth = NET_SMOOTH_NONE) v3 flight_delta; // m_vDelta per action
} FfFlight;

// CMover::m_buffs' skill buffs: each one's skill, level and clock in sim ticks (IBuff m_tmInst, m_tmTotal). What they add
// is their SetBuffSkill row's, so only these travel: its owner shows them and predicts its run speed from them
ECS_COMPONENT_TYPEDEF(FfBuffs);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfBuffs {
  u32 count;
  u16 skill[FF_TOWN_BUFFS];
  u8 level[FF_TOWN_BUFFS];
  u32 start[FF_TOWN_BUFFS]; // the tick its clock started
  u32 total[FF_TOWN_BUFFS]; // its length in ticks
} FfBuffs;

// CUserTaskBar's Action Slot (m_aSlotQueue), its Action Points (m_nActionPoint) and the slot it runs
// (m_nUsedSkillQueue): the server keeps them, its owner draws them
ECS_COMPONENT_TYPEDEF(FfSkillBar);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfSkillBar {
  u8 slot[FF_TOWN_ACTION_SLOTS]; // a job skill + 1, 0 empty
  i32 action_point;              // 0..100
  i32 queue;                     // the running slot, -1 while the bar is not running
  u32 target, serial;            // CUser::m_idSetTarget: the mob slot and spawn serial the running bar strikes
  b32 approach;                  // the running slot's command waits to arrive in reach (ProcessMoveArrival)
} FfSkillBar;

// the character's party as its owner sees it, and an invite waiting on it: g_Party and the PARTYREQEST snapshot
// (party.cpp:169-223; User.cpp:1353-1365). Members are roster slot + 1, the leader first
#define FF_PARTY_MEMBERS 8 // MAX_PTMEMBER_SIZE_SPECIAL (party.h:34)
ECS_COMPONENT_TYPEDEF(FfParty);
HZ_REFLECT()
NET_COMPONENT(.owner = NET_OWNER_ONLY)
typedef struct FfParty {
  u32 id, size; // id 0: no party
  u32 me;       // this character's roster slot + 1 while it has a party
  u32 member[FF_PARTY_MEMBERS];
  i32 member_level[FF_PARTY_MEMBERS], member_job[FF_PARTY_MEMBERS];
  u32 offline; // bit i: member i is away (m_bRemove)
  i32 level, exp, point;
  u32 share_item, share_exp;
  u32 invite_from; // the inviting leader's roster slot + 1, 0 when no invite waits
  i32 invite_level, invite_job;
  u32 invite_seq; // counts the invites this character has been sent: which one waits, so a client can always answer it
} FfParty;

// who a character is to every viewer: its roster slot + 1, the id a party request names (m_idPlayer)
ECS_COMPONENT_TYPEDEF(FfIdentity);
HZ_REFLECT()
NET_COMPONENT()
typedef struct FfIdentity {
  u32 slot;
} FfIdentity;

// the server's bookkeeping of an avatar: never sent
ECS_COMPONENT_TYPEDEF(FfAvatar);
HZ_REFLECT()
typedef struct FfAvatar {
  u32 connection, slot;
  b32 save_dirty; // changed character columns still to publish into the roster
  u32 applied; // the last request sequence taken
  u64 rng;
  u32 contacts, releases; // the FfStride counts this tick has acted on
  f64 recovery_at;  // m_dwTickRecoveryStand: the next three-second recovery
  u32 atk_cnt;      // m_nAtkCnt in world processes: IsAttackMode while 0 < atk_cnt < SEC1 * 10 (Mover.cpp:9227-9230)
  u32 battle_tick;  // the tick atk_cnt was last set to 1: InviteParty's attack mode is 600 ticks from it (spec 04 §9)
  u32 guard_until;  // m_nDead as the tick it runs out: before it no hit lands after a revival (DPSrvr.cpp:1086)
  u32 deaths;       // deaths so far: a system that clears state on death (buffs) acts when this moves
  u32 bank_pin;     // CUser::m_szBankPass as a number, 0 for the default 0000
  u32 bank_npc;     // the banker npc + 1 of the open bank session, 0 when none
  u32 pin_tick;     // the tick + 1 of the last PIN the server compared, 0 before any (the one-a-second throttle);
                    // spawned from and published to the character's roster entry, so a rejoin keeps it
  u32 buff_phase;   // where its 64-tick buff check falls: m_nCount starts at xRandom(128) (Mover.cpp:232)
  u32 point_tick;   // m_tmActionPoint as the tick + 1 of the last Action Point gain or start, 0 before any
} FfAvatar;

// a spawn region's mob: the server owns its life; every viewer animates what changes. A corpse is OBJSTA_DEAD, then
// OBJSTA_DISAPPEAR until it is deleted (ActionMoverState.cpp:540-579)
enum { FF_TOWN_MOB_EMPTY, FF_TOWN_MOB_ALIVE, FF_TOWN_MOB_CORPSE, FF_TOWN_MOB_DISAPPEAR };
// FfMob.act: what its AI does (CAIMonster's STATE_IDLE, STATE_RAGE, and an idle mover walking home)
enum { FF_TOWN_ACT_IDLE, FF_TOWN_ACT_RAGE, FF_TOWN_ACT_RETURN };
#define FF_MOB_STRIKES 8
ECS_COMPONENT_TYPEDEF(FfMob);
HZ_REFLECT()
NET_COMPONENT()
typedef struct FfMob {
  v3 pos;
  u32 slot, spec, state, serial; // slot: its place in the spawn table, spec: ff_mob_specs, serial: counts its spawns
  i32 hp, max_hp;
  u32 hits;  // landed hits so far: a viewer plays the damage motion when it moves
  u32 act;      // FF_TOWN_ACT_*
  b32 moving;   // it steps this tick
  f32 yaw;      // the way it faces, radians about +Y
  f32 speed;    // m_fSpeedFactor: 1 wandering, 2 chasing, 2.66 walking home
  u32 target;   // the roster slot + 1 of the character it chases, 0 none
  // its newest swing: the count, and 1 for OBJMSG_ATK1 or 3 for the deathblow
  u32 swing_seq, swing_method;
  // the newest swings resolved on it, misses included, by sequence: strike[seq % FF_MOB_STRIKES]
  u32 strike_seq;
  u32 strike_avatar[FF_MOB_STRIKES]; // the swinging avatar's roster slot + 1
  i32 strike_damage[FF_MOB_STRIKES]; // the HP it took, after the cap to what was left
  u32 strike_flags[FF_MOB_STRIKES];  // FF_AF_*
  b32 death_force;   // it died to OBJMSG_DAMAGE_FORCE: MTI_DMGFLY, flung by DoDamageFly (ActionMoverMsg.cpp:953-960)
  f32 death_angle;   // the killer's facing in degrees as it struck, the flight's heading
} FfMob;

NET_GHOST(.mode = NET_GHOST_OWNER_PREDICTED, .input = FfInput, .position = body.pos)
typedef struct FfAvatarGhost {
  FfBody body;
  FfStride stride;
  FfFlight flight;
  FfGear gear;
  FfCharacter character;
  FfProgress progress;
  FfPurse purse;
  FfCast cast;
  FfBank bank;
  FfQuestLog quests;
  FfFeed feed;
  FfBuffs buffs;
  FfSkillBar skill_bar;
  FfParty party;
  FfIdentity identity;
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
