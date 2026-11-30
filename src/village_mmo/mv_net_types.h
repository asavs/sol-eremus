// Hearthvale's replicated types: what the avatar's owner predicts, what every viewer sees, the input the client sends
#pragma once

#include "lib/reflect.h"
#include "lib/hzmath.h"
#include "ecs/ecs.h"
#include "netcode/netcode.h"
#include "gameplay/character/character.h"
#include "gameplay/multiplayer/multiplayer.h"

#define MV_PROTOCOL 0x464c5231u
#define MV_PORT 4460    // its own: the engine demos host on 4433/4434
#define MV_TICK_HZ 60u
#define MV_BATCH_TICKS 24u // 400 ms: effects resolve only on ticks where tick % 24 == 0
#define MV_GRID CHARACTER_NET_GRID // the wire's position grid (1 mm): a mob's path and a placed body sit on it
#define MV_ANGLE_GRID CHARACTER_NET_ANGLE_GRID
#define MV_YD 0.9144f // one yard in metres: the game states ranges in yards
#define MV_MAX_CONNECTIONS 272 // Studio runs up to 8 windows and 256 bots; 8 to spare
#define MV_CROWD_DEFAULT 48u // the walkers a host keeps: a living village
#define MV_NEAR_SET (MV_MAX_CONNECTIONS + MV_CROWD_DEFAULT) // every player and walker: all of them in a view take the near tier, with their whole state (max_relevant)
#define MV_BODY_MAX (MV_NEAR_SET + MV_NPC_COUNT + MV_SPAWN_COUNT) // mv_data.h counts; every skinned body a client can hold at once: every player and walker, every NPC and every mob
#define MV_BODY_JOINTS 80u // the most joints a body slot has (the kobold's 78, the hero's 77)
#define MV_ONLINE_PLAYERS 16   // Kaigen Online joiners a hosted session lists and takes over ICE; bots connect locally and do not count
#define MV_MAX_GHOSTS 65536 // avatars, walkers, mobs, NPCs and spare
#define MV_TILE_M 4.0f      // the ground tiles every viewer shares
#define MV_FEED_RING 16
#define MV_LOOT_SLOTS 4
#define MV_FAMILIES 13
#define MV_BAG_SLOTS 16
#define MV_QUEST_COUNT 2 // mv_quests (mv_trade.c)
#define MV_BUYBACK_SLOTS 12
#define MV_LINE_WORDS 64 // a chat line: 256 bytes of UTF-8
#define MV_NAME_WORDS 16 // a player's name in a chat line or whisper: a MultiplayerName's 63 bytes and a zero

#define MV_VIEW_RADIUS 220.0f // how far a client sees: past the 210 m a body keeps its animated model
#define MV_PLAY_HALF 380.0f // half the playable square, metres
#define MV_RIM_RUN 10.0f     // the last metres of the square rise into the rim
#define MV_RIM_HEIGHT 14.0f  // and climb this high: steeper than the walkable slope, it hides the world's edge
#define MV_PLAY_EDGE (MV_PLAY_HALF - 2.0f) // no body stands past this
#define MV_HEIGHTMAP_RES 1025u

// movement, metres per second (7.0, 4.5, 2.5 yd/s)
#define MV_RUN_SPEED 6.40f
#define MV_BACK_SPEED 4.11f
#define MV_WALK_SPEED 2.29f
#define MV_TURN_RATE (M_PI)   // 180 degrees a second
#define MV_GRAVITY 17.64f     // 19.29 yd/s2
#define MV_JUMP_HEIGHT 1.5f

typedef enum MvClass {
  MV_WARRIOR = 0,
  MV_MAGE,
  MV_CLASS_COUNT,
} MvClass;

// the input's button bits
enum {
  MV_BTN_WALK = 1u << 0,
  MV_BTN_ATTACK_HELD = 1u << 1,
  MV_BTN_TALK = 1u << 2, // a gossip or vendor window is open on the input's target: a walking NPC stops for it
};

// MvUnit.flags
enum {
  MV_UNIT_COMBAT = 1u << 0,
  MV_UNIT_AUTOATTACK = 1u << 1,
  MV_UNIT_DEAD = 1u << 2,
  MV_UNIT_SWING_SHIFT = 8u, // 8 bits: counts the unit's swings and spells; every viewer plays the attack when it moves
};

// a player's or walker's body: the flags to every viewer; pos and yaw mirror the ghost's CharacterNet, which carries them on the wire
ECS_COMPONENT_TYPEDEF(MvBody);
HZ_REFLECT()
NET_COMPONENT()
typedef struct MvBody {
  NET_F(.skip) v3 pos;
  NET_F(.skip) f32 yaw; // 0 faces +Z
  u32 flags;            // MV_BODY_* below
} MvBody;

enum {
  MV_BODY_GROUNDED = 1u << 0,
  MV_BODY_MOVING = 1u << 1,
  MV_BODY_BACK = 1u << 2,
  MV_BODY_WALK = 1u << 3,
  MV_BODY_SWIM = 1u << 4, // afloat in a lake: chest-deep water or more
};

#define MV_SWIM_SPEED 4.32f // m/s
#define MV_SWIM_DEPTH 1.5f  // water over the bed at which a walker lifts off and swims (a margin over the float height)
#define MV_SWIM_FLOAT 1.3f  // the feet this far under the surface: chest deep, the head above

// the social bits of MvBody.flags: an emote state that holds until the body moves, and the newest one-shot emote
#define MV_BODY_SOCIAL_MASK 0xffffff00u
#define MV_BODY_STATE_SHIFT 8u   // 3 bits: MvState
#define MV_BODY_EMOTE_SEQ_SHIFT 16u // 8 bits: counts one-shot emotes
#define MV_BODY_EMOTE_ID_SHIFT 24u  // 6 bits: which

typedef enum MvEmote {
  MV_EMOTE_WAVE = 0, MV_EMOTE_BOW, MV_EMOTE_CHEER, MV_EMOTE_CLAP, MV_EMOTE_LAUGH, MV_EMOTE_CRY, MV_EMOTE_KISS, MV_EMOTE_FLEX, MV_EMOTE_SALUTE,
  MV_EMOTE_POINT, MV_EMOTE_RUDE, MV_EMOTE_ROAR, MV_EMOTE_CHICKEN, MV_EMOTE_YES, MV_EMOTE_NO, MV_EMOTE_TALK,
  MV_EMOTE_DANCE, MV_EMOTE_SIT, MV_EMOTE_SLEEP, MV_EMOTE_KNEEL, // the four states
  MV_EMOTE_COUNT,
} MvEmote;

#define MV_EMOTE_SWIM MV_EMOTE_COUNT // a drawn pose only: no input can ask for it

typedef enum MvState { MV_STATE_NONE = 0, MV_STATE_DANCE, MV_STATE_SIT, MV_STATE_SLEEP, MV_STATE_KNEEL, MV_STATE_WAVE, MV_STATE_CHEER, MV_STATE_FIGHT, MV_STATE_COUNT } MvState; // wave, cheer and fight loop; only walkers hold them

// what every viewer holds of a player or a walker, four bytes set once (the far tiers carry it): bits 0-1 class, bit 2 sex, bits 8 up a hash the name comes from
ECS_COMPONENT_TYPEDEF(MvLook);
HZ_REFLECT()
NET_COMPONENT()
typedef struct MvLook {
  u32 v;
} MvLook;

force_inline MvLook mv_look_make(u32 hash, u32 class_id, u32 sex) { return (MvLook){.v = (hash << 8) | (sex << 2) | (class_id & 3u)}; }
force_inline u32 mv_look_class(const MvLook *l) { return l->v & 3u; }
force_inline u32 mv_look_hash(const MvLook *l) { return l->v >> 8; }

// a name's bytes as a value, zero-padded
typedef struct MvName {
  u32 text[MV_NAME_WORDS];
} MvName;

// what any viewer shows of a unit; the owner predicts the parts its own input decides
ECS_COMPONENT_TYPEDEF(MvUnit);
HZ_REFLECT()
NET_COMPONENT()
typedef struct MvUnit {
  u32 class_id; // presentation rig
  u32 job;
  u32 weapon_id;
  i32 mp, mp_max, fp, fp_max;
  u32 level;
  i32 hp;
  i32 hp_max;
  i32 power;     // rage (tenths of a point never: whole rage 0..100) or mana
  i32 power_max;
  EcsEntity target;
  u32 cast_ability; // 0 none, else the ability id being cast
  NetTick cast_end;
  u32 flags;        // MV_UNIT_*
} MvUnit;

// the caster's timers: predicted by its owner, never shown to anyone else
ECS_COMPONENT_TYPEDEF(MvCaster);
HZ_REFLECT()
NET_COMPONENT(.send = NET_SEND_PREDICTED, .owner = NET_OWNER_ONLY)
typedef struct MvCaster {
  NetTick gcd_end;
  NetTick cd_end[3]; // per ability slot
  NetTick swing_next;
  NetTick cast_start;
  NetTick combat_end; // 5 s after the last hostile action
  u32 strike_queued;  // Mighty Strike: the next swing hits harder
  NetTick rush_end;   // Rush: until this tick the body is carried to rush_to
  NET_F(.quant = 1000, .smooth = NET_SMOOTH_NONE) v3 rush_to;
  u32 action_seq; // the caster's own action counter
  u32 error_code;
  u32 error_seq;
  u32 eat_kind;      // 0 none, 1 food, 2 drink: sitting and restoring
  NetTick eat_start;
  u32 chain_slot;
  EcsEntity chain_target;
} MvCaster;

#define MV_PENDING_SLOTS 4

// effects the caster started and the server resolves on the next batch tick: never sent, rolled back with the avatar
ECS_COMPONENT_TYPEDEF(MvPending);
HZ_REFLECT()
typedef struct MvPending {
  u32 count;
  u32 ability[MV_PENDING_SLOTS]; // MvAbility, or MV_PEND_INTERACT
  u64 dst[MV_PENDING_SLOTS];     // EcsEntity
  u32 tick[MV_PENDING_SLOTS];
  u32 strike[MV_PENDING_SLOTS];  // the swing carried Mighty Strike
  u32 seq[MV_PENDING_SLOTS];     // the caster's action number
} MvPending;

#define MV_PEND_INTERACT 0xfeu
#define MV_FF_FEED_SKILL 0x10000u

// the progression only its owner sees
ECS_COMPONENT_TYPEDEF(MvPurse);
HZ_REFLECT()
NET_COMPONENT(.send = NET_SEND_PREDICTED, .owner = NET_OWNER_ONLY)
typedef struct MvPurse {
  u32 xp;
  u32 stats[4];
  u32 stat_points, skill_points;
  u32 copper;
  u16 item[MV_BAG_SLOTS]; // the bag
  u8 count[MV_BAG_SLOTS];
  u16 bb_item[MV_BUYBACK_SLOTS]; // the last items sold, newest first
  u8 bb_count[MV_BUYBACK_SLOTS];
  u32 rested; // rested experience: doubles the next kills' experience
  u8 quest_state[MV_QUEST_COUNT]; // MV_QUEST_*: none, taken, its goal met, handed in
  u8 quest_kills[MV_QUEST_COUNT];
} MvPurse;

// results land here as state: the newest MV_FEED_RING entries; a client plays what advanced `seq`
ECS_COMPONENT_TYPEDEF(MvFeed);
HZ_REFLECT()
NET_COMPONENT()
typedef struct MvFeed {
  u32 seq;
  EcsEntity source0, source1, source2, source3, source4, source5, source6, source7;
  EcsEntity source8, source9, source10, source11, source12, source13, source14, source15;
  u32 ability[MV_FEED_RING];
  i32 amount[MV_FEED_RING];
  u32 result[MV_FEED_RING]; // MvResult
  u32 tick[MV_FEED_RING];
} MvFeed;

typedef enum MvResult {
  MV_RES_HIT = 0,
  MV_RES_CRIT,
  MV_RES_MISS,
  MV_RES_DODGE,
  MV_RES_PARRY,
  MV_RES_RESIST,
  MV_RES_KILL,  // amount is the damage of the killing blow
  MV_RES_XP,    // amount is the experience gained
  MV_RES_LEVEL, // amount is the new level
  MV_RES_LOOT,  // ability 0: amount is the copper; else ability is the item and amount its count
  MV_RES_DEATH, // the avatar died
  MV_RES_COUNT,
} MvResult;

// the avatar's input: one per tick, every client action is a field here
ECS_COMPONENT_TYPEDEF(MvInput);
HZ_REFLECT()
NET_INPUT()
typedef struct MvInput {
  NET_F(.quant = 127, .max = 1) v2 move; // x strafe right, y forward; each in {-1, 0, 1} so it is exact on the wire
  NET_F(.quant = 10000) f32 yaw;
  u32 buttons;                                // MV_BTN_*
  NET_F(.max = 3) NetInputEvent allocate;
  u32 stat_index;
  NET_F(.max = 3) NetInputEvent action_slot;
  NET_F(.max = 3) NetInputEvent practice;
  NET_F(.max = 3) NetInputEvent job_change;
  NET_F(.max = 3) NetInputEvent jump;
  NET_F(.max = 3) NetInputEvent ability;      // a press of ability_slot on the current target
  u32 ability_slot;                           // 1 to 3, kept until the next press
  NET_F(.max = 3) NetInputEvent attack;       // toggle auto-attack
  NET_F(.max = 3) NetInputEvent interact;     // loot the target corpse
  NET_F(.max = 3) NetInputEvent trade;        // a vendor transaction on the target NPC
  u32 trade_op;                               // MV_TRADE_*
  u32 trade_arg;                              // stock index, bag slot or buyback slot
  NET_F(.max = 3) NetInputEvent use;          // eat or drink the bag slot use_slot
  u32 use_slot;
  NET_F(.max = 3) NetInputEvent emote;        // an emote or state
  u32 emote_id;                               // MV_EMOTE_*
  EcsEntity target;                           // the current target, 0 = none
} MvInput;

enum {
  MV_TRADE_BUY = 1,
  MV_TRADE_SELL,
  MV_TRADE_BUYBACK,
  MV_TRADE_QUEST_ACCEPT, // trade_arg the quest, the target its giver
  MV_TRADE_QUEST_DONE,
};

enum { MV_QUEST_NONE = 0, MV_QUEST_TAKEN, MV_QUEST_MET, MV_QUEST_DONE };

enum {
  MV_CHAT_SAY = 1,
  MV_CHAT_YELL,
  MV_CHAT_WHISPER,
  MV_CHAT_EMOTE,
  MV_CHAT_GENERAL,
  MV_CHAT_TRADE,  // the world-wide Trade channel, /2
  MV_CHAT_SYSTEM, // the server to one player: a GM command's result
};

// client to server: a typed line; the server checks its kind, length, channel gap and range
ECS_COMPONENT_TYPEDEF(MvChatSend);
HZ_REFLECT()
NET_RPC(.rate = 3)
typedef struct MvChatSend {
  u32 kind; // MV_CHAT_SAY .. MV_CHAT_TRADE
  u32 len;  // bytes of text
  u32 text[MV_LINE_WORDS];
} MvChatSend;

// server to each player in a line's range
ECS_COMPONENT_TYPEDEF(MvChatHeard);
HZ_REFLECT()
NET_RPC()
typedef struct MvChatHeard {
  EcsEntity speaker; // 0 when the listener does not hold the speaker's ghost
  u32 kind;          // MV_CHAT_*
  u32 name[MV_NAME_WORDS];
  u32 text[MV_LINE_WORDS];
} MvChatHeard;

typedef enum MvGmVerb {
  MV_GM_HELP = 1,
  MV_GM_LEVEL, // value: 1 to 10
  MV_GM_CLASS, // value: MvClass
  MV_GM_TP,    // x, z: where to stand; y: a floor over the ground (0: the ground)
  MV_GM_MONEY, // value: copper to add
  MV_GM_XP,    // value: experience into the current level, held short of the next
  MV_GM_POWER, // value: rage or mana to hold
  MV_GM_COUNT,
} MvGmVerb;

// client to server: a `.` command; the server runs it only for a GM
ECS_COMPONENT_TYPEDEF(MvGmCommand);
HZ_REFLECT()
NET_RPC(.rate = 4)
typedef struct MvGmCommand {
  u32 verb; // MvGmVerb
  u32 value;
  f32 x, y, z;
} MvGmCommand;

// ---- mobs: scene ghosts that move as splines ----

// one straight segment: every viewer evaluates the same integer-tick lerp, so a walking mob costs one delta per segment
ECS_COMPONENT_TYPEDEF(MvMobPath);
HZ_REFLECT()
NET_COMPONENT()
typedef struct MvMobPath {
  NET_F(.quant = 1000, .smooth = NET_SMOOTH_NONE) v3 from;
  NET_F(.quant = 1000, .smooth = NET_SMOOTH_NONE) v2 to; // x and z: the ground gives its height
  NET_F(.smooth = NET_SMOOTH_NONE) u32 start_tick;
  NET_F(.smooth = NET_SMOOTH_NONE) u32 speed_cms; // centimetres a second
  NET_F(.quant = 10000, .smooth = NET_SMOOTH_NONE) f32 yaw; // facing along the segment
  NET_F(.smooth = NET_SMOOTH_NONE) u32 plan;      // not 0: a stroll the spawn's table and this seed make (seed << 1, bit 0 the way back); from, to and yaw are not read
  NET_F(.smooth = NET_SMOOTH_NONE) u32 home_ref;  // 1 + the spawn row a plan walks around
} MvMobPath;

typedef enum MvMobState {
  MV_MOB_IDLE = 0,
  MV_MOB_WANDER,
  MV_MOB_COMBAT,
  MV_MOB_EVADE,
  MV_MOB_DEAD,
  MV_MOB_GONE, // the corpse has despawned: hidden until the respawn
} MvMobState;

ECS_COMPONENT_TYPEDEF(MvMobUnit);
HZ_REFLECT()
NET_COMPONENT()
typedef struct MvMobUnit {
  u32 family; // MvFamily render proxy
  u32 monster_id, aggressive;
  u32 level;
  i32 hp;
  i32 hp_max;
  EcsEntity target;
  u32 state; // MvMobState
  EcsEntity tapped_by;
  u32 die_tick; // the tick it died, for the corpse timer and the death pose
  u32 strike_tick; // the batch tick its latest bite resolves on: clients start the attack clip so its contact lands there
  u16 loot_item[MV_LOOT_SLOTS];
  u8 loot_count[MV_LOOT_SLOTS];
  u32 loot_copper;
} MvMobUnit;

// an NPC: its row in the generated table; the table holds everything that never changes, so a still NPC costs no bytes
ECS_COMPONENT_TYPEDEF(MvNpcUnit);
HZ_REFLECT()
NET_COMPONENT()
typedef struct MvNpcUnit {
  u32 id;    // index into mv_npcs
  u32 state; // MV_STATE_*: an emote state the server set
} MvNpcUnit;

// a corpse's loot as a value
typedef struct MvLoot {
  u16 item[MV_LOOT_SLOTS];
  u8 count[MV_LOOT_SLOTS];
  u32 copper;
} MvLoot;

// the avatar: owner-predicted movement, casting and bag; unit and feed for every viewer
NET_GHOST(.mode = NET_GHOST_OWNER_PREDICTED, .input = MvInput, .position = motion.position)
typedef struct MvAvatarGhost {
  CharacterNet motion;
  MvBody body;
  NET_FIELD MvLook look;
  MultiplayerName name;
  MvUnit unit;
  MvCaster caster;
  MvPurse purse;
  MvFeed feed;
  NET_LOCAL MvPending pending;
} MvAvatarGhost;

// a server-owned walker of the crowd: a body and a four-byte look, no connection and no combat
NET_GHOST(.mode = NET_GHOST_INTERPOLATED, .position = motion.position)
typedef struct MvWalkerGhost {
  CharacterNet motion;
  MvBody body;
  NET_FIELD MvLook look;
} MvWalkerGhost;

NET_GHOST(.mode = NET_GHOST_INTERPOLATED, .position = path.from)
typedef struct MvMobGhost {
  MvMobPath path;
  MvMobUnit unit;
  MvFeed feed;
} MvMobGhost;

NET_GHOST(.mode = NET_GHOST_INTERPOLATED, .position = path.from)
typedef struct MvNpcGhost {
  MvMobPath path;
  MvNpcUnit unit;
} MvNpcGhost;

// a box a person bumps into but never stands on (furniture, dressing, fences): the NPC floor rays look through it
typedef struct MvObb {
  v3 c, half;
  quat rot;
} MvObb;
// the collide pass's furniture boxes, a resource on each world
typedef struct MvFurniture {
  MvObb *items;
  u32 n;
} MvFurniture;
ECS_COMPONENT_TYPEDEF(MvFurniture);
#define MV_FURN_MAX 4096u
