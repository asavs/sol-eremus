#include "mv_ff_combat.c"

// The tick's systems: the server's world runs all of them, a client's the ones it predicts with

hz_internal void mv_schedule_tick(EcsWorld *w, b32 server) {
  if (server)
    ecs_schedule_single(w, mv_join); // avatars are created in connection order, so entity ids and the batch order match at any lane count
  if (server)
    multiplayer_schedule_server(w); // each avatar's name, before chat reads it
  ecs_physics_schedule(w);
  if (server) {
    ecs_navigation_schedule(w); // the walkers' paths
    ecs_schedule_single(w, mv_crowd_spawn);    // owns the crowd counter and emits the spawn block
    ecs_schedule_unsafe_resource_access(w, mv_walker_move); // reserves spots with compare-and-swap, so no place overfills
    ecs_schedule(w, mv_walk);
    ecs_schedule(w, mv_views);
    ecs_schedule_single(w, mv_players_clear);
    ecs_schedule_single(w, mv_players_gather); // one list of the avatars for every wolf
    ecs_schedule_single(w, mv_mob_callers);    // one list of the callers for every wolf
    ecs_schedule(w, mv_mob_ai);
    ecs_schedule_single(w, mv_ff_actions);
    ecs_schedule_single(w, mv_ff_bites);
    ecs_schedule_single(w, mv_mob_swings);     // the shared fight list has one writer
    ecs_schedule(w, mv_npc_floor);
    ecs_schedule(w, mv_npc_ai);
    ecs_schedule(w, mv_combat);
    ecs_schedule(w, mv_social);
    ecs_schedule_single(w, mv_chat);           // the shared chat state, and the server's RPC queues have one writer
    ecs_schedule_single(w, mv_gm);             // same
    ecs_schedule_single(w, mv_collect);        // the window's list is shared
    ecs_schedule_single(w, mv_resolve_mobs);    // the batch resolves in ghost order against the shared fight list
    ecs_schedule_single(w, mv_resolve_avatars); // same list, same order
    ecs_schedule_single(w, mv_fight_end);       // clears the shared list
  } else {
    ecs_schedule(w, mv_walk);
    ecs_schedule(w, mv_combat);
    ecs_schedule(w, mv_social);
  }
}
