# Copilot Instructions for Grave Bot Reviews (grave-bot-src)

These instructions guide Copilot reviews for this repository: the Grave Bot DLL (`grave_bot.dll` / `gravebot.so`) used by Cold Ice Remastered.

## Context
- This repo is the `workspace/grave-bot-src` submodule of the parent `hl-mods` repo. The game DLLs live in the `workspace/src` submodule (`coldice-remastered`). Bot, server and client ship together in one release.
- Bot code lives in `dlls/`, mainly `bot.cpp` (think loop), `bot_navigate.cpp`, `bot_combat.cpp`, `bot_weapons*.cpp` and the per-mode files `bot_shidden.cpp` and `bot_prophunt.cpp`. Waypoints are in `waypoint.cpp`.
- The reference docs are in the parent repo: `workspace/ai/gravebot.md` (lifecycle, navigation, items, runes, cvars) and `workspace/ai/gravebot_combat.md` (combat). Behavior changes should update them in the same release.

## Review Priorities

1. Crash safety (most bot crashes are intermittent, Linux-first, at spawn or map change)
- Engine-hook callbacks (`BotListenForSound`, `BotListenForFakeSound` and other `pfn*` hooks) can run while an entity is still spawning or being torn down. Flag any new hook body that uses an edict without an `FNullEnt` check first.
- Edict pointers cached in `bot_t` (pickup item, enemy, user and others) can go stale between frames. Flag a read of a cached edict that is not re-validated (`FNullEnt`, `->free`), and a stale pointer that is not cleared.
- Combat entry points (`BotFindEnemy`, `BotShouldEngageEnemy`, `BotBodyTarget`, `BotFireWeapon`, `BotShootAtEnemy`) must refuse to act when an edict is null.
- Route matrices (`from_to`, `shortest_path`) are sized by `route_num_waypoints`, which is fixed in `WaypointRouteInit`. `num_waypoints` can grow at runtime. Flag any matrix index that is bounded by `num_waypoints`, or is not checked against `route_num_waypoints` and a NULL table.

2. Navigation regressions
- Ladders, lifts and jumps only work when the bot follows the waypoint route into the trigger brush. Code that steers, jumps, stops or re-aims the bot toward a world point (`v_goal`, an item, an enemy) must yield while the current waypoint has `W_FL_LADDER | W_FL_LIFT | W_FL_JUMP | W_FL_DUCKJUMP | W_FL_DOUBLEJUMP`. The paths to check are: direct-steer in `BotThink`, goal-snap in `BotHeadTowardWaypoint`, forced jump helpers (`BotGoalElevatedJump`), the `f_goal_proximity` stop, and gamemode skips of the waypoint-facing override. Check the waypoint flag, not `movetype == MOVETYPE_FLY` (the stall happens before the climb starts).
- Direct-steer that turns on from loose line-of-sight checks needs hysteresis (CtC `f_ctc_direct_chase_until`) so it doesn't flip every frame.
- Every new gamemode chase or think path needs this review, because FFA never exercises these paths.

3. Parity with the game DLLs
- `common/const.h` mirrors `workspace/src/common/const.h` for `MUTATOR_*` IDs and must match it 1:1. IDs are renumbered alphabetically on purpose when a mutator is inserted; do not flag the shift. Flag a mismatch with the game repo's list instead.
- `dlls/linkfunc.cpp` needs a `LINK_ENTITY_TO_FUNC` for every server `LINK_ENTITY_TO_CLASS`. A missing one makes bot-side `CreateNamedEntity` fail silently.
- The bot reads game state the server writes. For example, Shidden freeze is mirrored in player `pev->iuser4` (`> 0` frozen, `-1` clear) by the server's `Freeze()` / `Thaw()` / `ClearFreeze()`. The bot only reads such fields; flag bot code that writes them.

4. Mode-specific rules (Shidden)
- `i_shidden_role` only updates in `BotShiddenThink` (no-enemy branch), so combat code must derive "finisher" from the live `pBotEnemy->v.iuser4 > 0`.
- A frozen target can only be finished by a primary-fire `WEAPON_KNIFE` hit. The Shidden gate at the top of `BotFireWeapon` must run before the global weapon-priority loop.
- Dealters must never press `IN_ATTACK2` (knife throw) or `IN_RELOAD`. Both are stripped just before `pfnRunPlayerMove` in `bot.cpp`.
- `BotGoalElevatedJump` is `static` in `bot_combat.cpp`. Other files set `v_goal` and `f_move_speed` instead of calling it.

5. Build files
- A new or renamed `.cpp` must be added to `dlls/grave_bot.vcxproj` (and `.filters`), `dlls/makefile`, `dlls/makefile_linux` and `dlls/makefile_mm`. The parent's `build-linux.sh` uses `dlls/makefile`. `grave_bot.mak`, `.dsp` and `.dsw` are legacy and not maintained; do not request updates to them.
- Keep `-Wl,--no-undefined -Wl,-z,defs` in the makefiles. They turn a missing object into a build error instead of an `undefined symbol` when the server loads `gravebot.so`.
- Code must compile under both MSVC and GCC (case-sensitive includes, no MSVC-only extensions).

## Validation Expectations
- Build the bot on Windows (the parent's `workspace/Build-Windows.ps1 -ConfigFile steam` builds bot, server and client) and Linux (`build-linux.yml`, or the parent's `build-linux.sh`).
- For navigation or combat changes, smoke-test with bots on a map with ladders and lifts, in FFA and in each gamemode the change touches.
- If a build or bot smoke test was not run, state that as a risk.

## Review Output Format
- Report findings first, ordered by severity: Critical, High, Medium, Low.
- For each finding include: the issue, why it matters (crash, stall, desync), the affected file(s), and a concrete fix.
- If no major issues are found, say so and list untested modes or platforms.

## Scope
- Prioritize `dlls/` and `common/`. Treat `engine/`, `metamod/` and `pm_shared/` as vendored SDK code; flag changes there but do not request refactors.
- Avoid broad refactors unless they are needed for crash safety, navigation correctness or parity.
