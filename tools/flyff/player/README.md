# Layered FlyFF player

One player that plays FlyFF scenarios on either parity side: the original on the Windows laptop (SOER-7) or the
Kaigen web build on the Mac (SOER-2). Each layer runs on the cheapest thing that can do its job.

| Layer | Runs on | When | Owns |
|---|---|---|---|
| Reflexes | Code (`player.py` Engine) | Every tick, 4 Hz | Eating below `eat_hp`, retreating below `flee_hp`, keeping the current target under attack, picking the next target by policy, halting a walk when a dialog opens, walking in bounded steps, replaying recorded inputs for a step already solved, the standing obligations (re-inserting "get buffs" and "restock food") |
| Decision | Capy agent (Sol, low reasoning, fast mode) or a direct provider | On events only: a sub-goal starts or ends, HP crosses `eat_hp` twice in a minute, an unknown monster kind comes in range, a buff expires, a walk stalls, no target is in reach | The **policy record**: target priority, avoid list, eat/flee thresholds, restock and rebuff triggers, escalation to sight |
| Sight | Capy agent on Terra (computer use, fast mode) | Only for an unrecognised window, a `ui` step with no recorded replay, a replay that failed, a walk stalled six times, or an escalation from the decision layer | Solving the step on screen. Its inputs are recorded and become the replay for that step |
| Planner | Capy agent (Sol, medium reasoning) | At start, when a sub-goal ends or fails, when the queue empties, and every 5 minutes | The goal, split into sub-goals (`travel`, `hunt`, `ui`), each with a code check that ends it; which standing obligations apply; abandoning and retrying |

The rule for who acts: while sight holds a trigger, only emergency eating sends input. Otherwise the first reflex that
fires acts. If none does, the current sub-goal's aid takes one bounded step. Model layers never send game input,
except sight, which acts through a recording proxy. Between events no model is called.
Scripts are never written ahead of sight: a replay exists only after sight solved the step and the sub-goal's check
passed.

## The interface

`interface.py` is the written interface. A side answers `state` with
`{"state": <trace-schema section 3 record>, "movers": [...], "events": [...]}` and takes the core actions
`begin end look state click double drag key hold type wait`. The optional aids are `walkto X Z STOP`, `attack I`
and `replay`. The player uses an aid when the side declares it and falls back to core input when it does not.
Adapters only move bytes and rename fields:

- `KaigenSide` is SOER-2's `tools/flyff/parity/pilot.py` over HTTP. It needs `state`, `walkto` and `attack` from
  `feat/pilot-state`. Movers arrive as numeric ids (`id:20`); pass `--names FILE` with a local id→`MI_*` map to use
  symbols. Never commit that file.
- `HttpSide` and `CliSide` take any pilot that speaks the same JSON, over HTTP or one command line per call (the
  laptop). Declare its aids with `--aids walkto,attack`.
- `FeedSide` is the dry run: it plays a recorded state feed (a trace JSONL or a list of replies), records every
  action and attaches no game.

Each input goes through the side's pilot, so it lands in the open trace session as before, and scoring is unchanged.
Each layer's work (wakes, policy versions, plans, obligations, inputs by layer) is also written to `RUN/log.jsonl`.
At the end, `RUN/summary.json` holds model calls per layer, reflex counts, deaths and latencies.

## Running it

On the host (SOER-2's Mac, or the laptop):

```sh
python3 tools/flyff/parity/pilot.py serve URL scenarios.json OUT --build X --run-id Y --port 8765 &
python3 tools/flyff/player/player.py run --side kaigen --port 8765 --run RUN \
    --scenarios scenarios.json --scenario S390-TOWN-BUFF-PANG --budget 1800
```

Then start three subagents of the host thread, on the host's machine, with the briefs in `briefs/` plus the run
directory, the side and the port:

- the decision layer on `openai/gpt-6.2-sol` at low reasoning in fast mode, with `briefs/decision.md`
- the planner on `openai/gpt-6.2-sol` at medium reasoning, with `briefs/planner.md`
- sight on `openai/gpt-6.1-terra` at low reasoning in fast mode, with `briefs/sight.md`

Each one loops on `player.py wait RUN --layer L` and answers with `player.py policy`, `plan`, or `act` plus `sight`.
`player.py status RUN` shows the policy, plan, owner and latest triggers.

For a goal that is not a scenario (for example "reach level 8"), pass `--goal` instead of `--scenario`.

`--decision typesafe` runs the decision layer on TypeSafe System One (Jev) instead of an agent. It asks typed
choice/noul questions, which code assembles into a policy. Its key comes from `TYPESAFE_API_KEY` in the environment,
and `--budget-usd` meters every call. `--decision direct:MODEL` calls any chat-completions endpoint with
`PLAYER_MODEL_API_KEY` and `PLAYER_MODEL_BASE_URL`. Keys are read from the environment only and are never written
to the run directory, logs or traces.

**Tactical check (optional).** When `TYPESAFE_API_KEY` is set, `run` adds a once-a-second check on Jev. It asks three typed questions only: retreat now, eat now, and which mover to attack. Code applies an answer only while it is fresh (1.5 s) and above its threshold: retreat 0.5, eat 0.45, switch confidence 0.7. These were set from `bench.py --tactical`, where positives scored 0.42–0.8 against negatives of at most 0.18. Otherwise the reflex rules stand. Spend is metered per machine in `~/.flyff-player/typesafe-spend.json` (dollars and call counts only) and logged to `RUN/log.jsonl` every 30 calls. The check stops for good at `--tactics-cap-usd` (default 4), and play continues on policy alone. `--no-tactics` turns it off. Separately, the reflex code always retreats when there is no food, `swarm_flee` or more monsters are chasing, and HP is below `eat_hp`.

Dry run, no game:

```sh
python3 tools/flyff/player/player.py dry-run TRACE.jsonl --run RUN --plan plan.json   # stub models
python3 -m unittest discover -s tools/flyff/player/tests
```

`bench.py` measures a decision provider on authored events: the time from trigger to policy write, and wrong
policies against code checks.

## Travel over the walkability grid

`grid.py build PACK SELECTION.json OUT.grid` bakes a 1 m grid for the selected tiles from a private pack. It uses:
- terrain heights, with the NOWALK, NOMOVE and DIE attributes from each tile's `flags.png`
- authored static collision between knee height (0.4 m, where the original's ground move probes) and head height
- slope cost (the original has no slope angle limit; `--max-slope-deg` adds one)
- water deeper than `--wade-m`, from the tile water maps
- respawn regions from `rgn.json`, with levels from the movers sheet and aggression from `attack_count`

The grid is derived game data. Keep it out of Git and Drive, and move it between machines by private transfer. Both sides use the original's coordinates, so one grid serves both.

With `run --grid OUT.grid`, the travel reflex runs A* from the player to the goal. The cost of outclassed spawn ground depends on the character's level, and live hostile movers add cost around them. The reflex follows the path as waypoints at most 12 m apart, through the side's `walkto`. It replans when a waypoint stalls (and learns that spot as blocked) or when a hostile mover enters the next three legs. Sight is woken only when there is no path, or when the path's last step keeps failing. `grid.py check OUT.grid checks/s700_stalls.json` routes the stall points logged on S700.

## Adding a reflex

Add a branch to `Engine.reflex` in `player.py` that returns `(name, cmd, args)` (or `(name, None, ())` for
bookkeeping only) and reads only the State and `self.policy`. If it needs a tunable, add the field to
`DEFAULT_POLICY` in `policy.py` and describe it in `briefs/decision.md`, so the decision layer can steer it. Then add
a test in `tests/test_player.py` that shows it firing with no model call.

## Adding a standing obligation

Add a check to `Queue.oblige` in `layers.py` that inserts a sub-goal at the front when the obligation lapses, gated
on a name in `plan["obligations"]`. Name it in `briefs/planner.md` and add a test like
`test_get_buffs_reinserted_when_the_buff_list_empties`. Obligations are code, so they hold even when no planner
call happens for an hour.
