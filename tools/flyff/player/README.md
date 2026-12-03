# FlyFF player: a skill library for a brain that plays

You are the brain. You set the goal and the intent, and `player.py run` is the nervous system: a loop that reads the
state feed 4 times a second and runs the skills in `skills/` with no model call. Whenever you have to think your way
through the same thing twice, or a skill fails, write or fix a skill. Test it at once in the live game and keep it if
it works. Then go back to setting intent.

## Models

The brain runs on `openai/gpt-6.2-sol` or `anthropic/claude-opus-5-5`; either is fine for writing skills. Step it down once few needs reach it and progress per hour holds, and step it back up when it is stuck on something new. Hand on-screen work to a `openai/gpt-6.1-terra` subagent in fast mode: an `unsolved_step`, an `unknown_window`, or anything that needs eyes and clicks. Give it the run directory and these instructions: take the hands, `look`, `act` until the sub-goal's check holds, then `hands give --save NAME`. Once saved, the replay plays without any model from then on.

## Goals from a guide

Take the high-level goals and the quest order from a well-researched public FlyFF guide rather than inventing them, then turn each step into sub-goals with `plan --set`. For a vagrant that is roughly: the tutorial and starter quests first, then the early quest chains in Flaris as their level ranges open, hunting the monster that fits the current level between quests (stat points into STR until the job change), then the job quest at 15. Check every step against the scenario list and the state feed before planning it, because these guides mostly describe other versions than US v15 and their levels and NPCs can differ. Sources:

- Level 1-15 guide: https://flyff-wiki.gpotato.com.br/wiki/Level_1-15_Guide
- Levelling overview: https://flyff-wiki.gpotato.com.br/wiki/Leveling
- Quest database: https://madrigalinside.com/game-data/quests/
- Quest list by town: https://www.tapatalk.com/groups/flyffforums/guide-to-all-quests-aside-from-scenario-t342.html
- Office quests: http://flyffguide.pbworks.com/w/page/7287784/OfficeQuests
- General guides: https://www.flyff-legacy.com/en/guide/

## Run it

Start the pilot first. Kaigen: `tools/flyff/parity/pilot.py serve ...`. Original: SOER-7's `side_http.py`. Then:

```sh
python3 tools/flyff/player/player.py run --side kaigen --port 8765 --run RUN \
    --scenarios scenarios.json --scenario S700-QUEST-QUEST_NEWPETYORN --grid ~/flyff-player/flaris.grid --budget 3600
# original side: --side http --port 8790 --aids walkto,attack --grid C:\flyff-ref\grid\flaris.grid
```

`--goal TEXT` replaces `--scenario` for goals that aren't scenarios, such as "reach level 8". `RUN` is a directory outside any checkout. The trace, the scenario checks, the progress file and the scoring work exactly as before, because every input still goes through the side's pilot.

## Steer it

| You want to | Command |
|---|---|
| Set the sub-goals | `player.py plan RUN --set '{"subgoals": [...], "obligations": ["buffs", "food"]}'` (replaces the queue) |
| Change what the skills do | `player.py policy RUN --set '{"targets": ["MI_BURUDENG1"], "eat_hp": 0.55}'` |
| Wait until the loop needs you | `player.py watch RUN --timeout 25` (blocks, then prints the needs and a status) |
| Carry on after fixing something | `player.py resume RUN`, or `player.py complete RUN` to mark the current sub-goal done |
| Do a step by hand once | `player.py hands RUN take`, then `player.py act RUN --lease N click X Y` and so on, then `player.py hands RUN give --save NAME` |
| Look | `tools/flyff/parity/pilot.py PORT look` (Kaigen), `pilot.py look` (laptop) |
| End | `player.py done RUN completed` or `gave_up` |

A sub-goal is `{"key", "do", "args", "until"}`, where `do` is `travel` (`x`, `z`), `hunt` (`kind`, optional spawn `x`, `z`) or `ui` (`at: [x, z]`, `replay: NAME`). `until` is the code check that ends it: `buffs`, `bag`, `taskbar`, `near`, `kills` (counted from the sub-goal's start), `level`, `quest_active`, `quest_completed`, `window_open`, `dialog_npc` or `alive` (see `goals.holds`). A check on a field the side does not report is dropped when the plan loads.

The obligations are code. With `"buffs"` listed, "get buffs" goes back on the front of the queue whenever buffs run low; with `"food"`, "restock food" does the same when bread runs low.

A **need** is the loop telling you it is stuck. It stops driving the sub-goal and keeps the reflexes (eat, flee) running until you answer. The reasons are:
- `unsolved_step`: a ui step with no replay. Do it by hand with the hands and `--save` it.
- `replay_failed`
- `unknown_window`
- `walk_stall`, `no_path`, `last_step_failed`, `unreachable_goal`
- `no_target`
- `queue_empty`
- `skill_import_failed`: your last edit broke a skill; the previous version keeps running.

While you hold the hands, the loop sends nothing but emergency eating.

## What the state feed holds

`interface.State` wraps one `state` reply: `{"state": <trace-schema state record>, "movers": [...], "events": [...]}`.

| Read | Gives |
|---|---|
| `s.pos`, `s.dist(x, z)`, `s.level`, `s.hp`, `s.hp_frac`, `s.dead`, `s.motion` | The player |
| `s.buffs`, `s.buff_ms` | Active buffs and the ms left on each |
| `s.bag`, `s.bag_known`, `s.taskbar` | Items by symbol, and hotkey slots (`{"F2": "item:II_..."}`) |
| `s.target` | `{"kind", "key", "i", "hp_pct"}` |
| `s.movers` | Monsters within 60 m: `key` (`MI_*`, or `id:N` on Kaigen without a names map), `i` (the handle `attack` takes), `level`, `pos`, `hp_pct`, `screen`, `targeting` (chasing you) |
| `s.windows`, `s.dialog_npc` | Open windows and the NPC in dialog |
| `s.kills`, `s.quests_active`, `s.quests_completed` | Progress |
| `s.events` | What happened since the last read: kill, hit_taken, hit_dealt, death, level_up, item_gained, windows |
| `s.raw` | Everything else the side sent |

## Add a skill

1. Write a function in a module under `skills/`. A **reflex** is `fn(eng, s, g)` returning `None` when it doesn't fire, or `(cmd, args)` to send, where `cmd` is a pilot command such as `key`, `attack`, `walkto`, `click` or `hold` (or `None` for bookkeeping only). A **driver** is `fn(eng, s, g)` returning `None` or `(name, cmd, args)` for one bounded step of a sub-goal kind.
2. Register it in `skills/__init__.py`. Reflexes go in priority order; the first that fires acts. Drivers are keyed by the `do` they serve.
3. Use `eng.policy` for anything tunable (add the field to `DEFAULT_POLICY` in `policy.py`), `eng.last` for cooldowns, `eng.need(reason, g, ...)` when it is stuck, `eng.verdict` for Jev's fresh tactical answer, and `eng.grid` / `eng.skills.travel.walk` to move.
4. **Test it live:** save the file while `run` is going. The loop reloads `skills/` within 2 s and logs `skills_reloaded`; a broken edit becomes a `skill_import_failed` need, and the old version keeps playing. Watch `RUN/log.jsonl` for your skill's name.
5. **Keep it:** add a test in `tests/` that plays an authored state feed through the loop (`tests/test_player.py` shows how), run `python3 -m unittest discover -s tools/flyff/player/tests`, and commit the skill on a branch for the librarian (SOER-10) to review. Skills are code only: no replays, grids, screenshots or anything derived from game data go into Git or Drive.

## What is already here

- `skills/survive.py`: death, Jev retreat, eat, flee (including no food with three or more chasers), halt when a dialog opens mid-walk
- `skills/fight.py`: keep attacking, Jev target switch, and the hunt driver
- `skills/travel.py`: the travel driver, A* over the walk grid with replanning on stalls and hostiles, or straight legs with detours when there is no grid
- `skills/ui.py`: the ui driver, which plays a recorded replay or asks for the hands
- `skills/grid.py`: builds the walk grid from a private pack (`build`) and routes checks (`check`); the grid stays local
- `skills/tactics.py`: Jev typed checks (retreat, eat, switch) above thresholds set by `calibrate`. It runs only when `TYPESAFE_API_KEY` is set, spend is metered machine-wide, and it stops at $4.

## Measure

`RUN/summary.json` holds deaths, skill counts, inputs, needs, and `per_hour` (levels, kills, quests, needs). `RUN/log.jsonl` gets a `progress` line every minute. Your own model calls per hour come from the host's subagent record. Report the two together at each model step-down.
