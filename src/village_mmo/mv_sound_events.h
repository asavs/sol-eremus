// What the client's parallel trackers hear this frame, for the main lane's mixer (mv_audio.c): a lane reserves its slot with an atomic add
#pragma once

typedef enum MvSoundEv {
  MV_SEV_STEP = 0, // arg: 1 running, 0 walking
  MV_SEV_LAND,     // a jump's landing: both feet
  MV_SEV_SWING,    // arg: 0 a sword, 1 a fire spell let go, 2 a frost one; | MV_SEV_SPAR for a walker sparring at the mob edge
  MV_SEV_CAST,     // arg: 1 fire, 2 frost: a cast begins
  MV_SEV_MOB_VOICE, // arg: the family
  MV_SEV_MOB_DIE,  // arg: the family
} MvSoundEv;

#define MV_SEV_SPAR 4u

typedef struct MvSoundEvent {
  v3 pos;
  u16 kind, arg;
} MvSoundEvent;

#define MV_SEV_CAP 1024u

typedef struct MvSoundEvents {
  u32 n; // may pass MV_SEV_CAP: the events past it are dropped
  MvSoundEvent *ev;
} MvSoundEvents;

// any lane
force_inline void mv_sev_push(MvSoundEvents *s, u32 kind, u32 arg, v3 pos) {
  if (!s)
    return;
  u32 k = atomic_u32_add_eval(&s->n, 1u) - 1u;
  if (k < MV_SEV_CAP)
    s->ev[k] = (MvSoundEvent){.pos = pos, .kind = (u16)kind, .arg = (u16)arg};
}
