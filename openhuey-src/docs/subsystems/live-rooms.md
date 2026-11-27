# Live rooms (L0 inventory)

This is the working inventory for the live-room change. It is deliberately explicit about what is
still global: L2/L3 must turn the *swapped* entries into per-room stores, and L4/L5 must run the
place and actor ticks in the owner room's context. Until those steps exist this file is a map, not
a claim that the implementation is complete.

## Terms

- **Played room**: the room Fiona's body is in; `gEngine.room` outside a live tick. Input, camera,
  saves and story entry beats belong to it.
- **Live room**: the played room plus every room the seamless layer has loaded beside it. A live
  room needs its own mesh, nav, doors, placed objects, exits, areas, loot, vases, levers, mirror,
  spots and things.
- **Room context**: `live_ctx_enter(R)` makes `gEngine.room` (or a context pointer) be R, swaps the
  room-scoped stores, and presents Fiona / other bodies converted into R's coordinates for reads.
  Nothing writes a real body from a live tick.

## Inventory

`swapped` = per-room state that must move to a per-room store. `global` = story/engine state that
must not be swapped. `played-only` = no live-room copy is needed.

| State | Where | Kind | Notes |
|---|---|---|---|
| `Room` (`id`, `pac`, `mesh`, `gpu`, `textures`, `nav`, `groups`, `doors`, `placed`, `lights`, `vases`, `moving*`) | `gEngine.room`, `room.h` | swapped | The whole struct is already copied by `roomseamless_swap_in`; a context pointer may replace the copy for speed. |
| room look (`gRoomLook`, `sLookRaw[4]`, `sLookN[4]`) | `room.c` | swapped | `room_look_parse` already decodes a neighbour's look; `sLookRaw/sLookN` are still one global. |
| neighbour rooms, frozen `Room` copies, saved placed/doors/groups/vases | `roomseamless.c` `sNb[]`, `sNbLook[]`, `sNbState[]` | swapped/live | N1–N3 object snapshots stay; the live layer must not re-use the Prompt 3 actor/follower fields. |
| active seam set and layout placement | `roomseamless.c` `sAct[]`, `sActN`, `sActRoom`, `sPair*` | played-only | Fiona's handover and the portal draw use these; live rooms read the same adjacency. |
| loot: `sProp[]`, `sCat[]`, `sSpark[]`, `sQn`, `sArmed`, `sSettle`, parsed names/kinds/icons | `loot.c` | swapped | The parsed catalog (`sNames/sCat`) is global; the live props/sparkles and armed/settle state are per-room. |
| vases: `sVase[]`, `sVaseN`, `sVaseScale`, `sVaseKnown[]` | `room.c` | swapped | Vase growth is room-local; `sVaseKnown` is a session cache. |
| levers: `sLever[]`, `sNLevers`, `sRoom`, `sDebug` | `vrlevers.c` | swapped | `cur_set()` is `gEngine.room.placed`; `sRoom` invalidates the room's list. |
| mirror: `sMirror[]`, `sNMirrors`, `sRoom`, `sDebug` | `vrmirror.c` | swapped | Same `cur_set()` rule. |
| hiding spots: `sSpots[]`, `sNSpots`, `sActive`, `sRoom`, `sReleased`, `sHere*`, `sWas*` | `vrspots.c` | swapped | Spot state and the active spot are room-scoped. |
| spot probe debug: `sRoom`, `sFeetTick`, `sHere*` | `vrspotprobe.c` | played-only | Debug only. |
| things: `sThings[]`, `sSeed`, `sBall`, `sPowder`, `sGfm*`, `sModels[]` | `things.c` | swapped | Things are the room's lying objects; the model cache can stay global. |
| triggers: `sBox[]`, `sN`, `sLoaded`, `sRoom`, `sInside` | `triggers.c` | swapped | Trigger boxes are the room's areas; `sLoaded` is per room. |
| particles: `sSys[]`, `sSeed`, `sLast`, `sSlot0`, `sCamera` | `particles.c` | swapped | Effects belong to their room; the camera fade distance is played-only. |
| messages: `sRoom`, `sLayout`, page/frame state; tables `sBase/sSub/sExtra` | `messages.c` | swapped | The MSG tables and language serial are global; the loaded room table and page are room-scoped. |
| obstacles: `sObst[]` | `obstacles.c` | swapped | The room's nav blockers. |
| camera sets: `sSets`, `sNsets` | `camdirector.c` | swapped | A room's camera set is room-local; the current camera is played-only. |
| lights' blockers: `e->blockers[]`, `e->nblockers` | `engine.h`, `bind_engine.c` | swapped | Cleared and filled by the room's scripts each tick. |
| story facts/progress/chapter/items | `progress.c`, `facts`, `items` | global | Never swapped. |
| story slots 2 (stalker in play), 3..5 (figures) | `story/base.fs` `slot2*`, `slot-actors`, `slot-chars` | global pointer, per-place ownership | Slot 2 is the single chapter stalker. A figure's slot belongs to the place that loaded it; slot 3..5 storage is global but must not be cleared or reloaded by another live room. |
| place instances: `places`, `this-room`, `desc`, `own`, activities, `acting`, hold state | `story/kit.fs` | per live room | One `placing` instance per live room (L4); `this-room` is that instance's room, not the played room. |
| actor array (`gEngine.actors[]`) and bodies (`hactor`) | `engine.h`, `hactor.c` | global, owner-room indexed | Actors are global objects; their **AI tick** is partitioned by body owner (L5). Their `pos` is always owner-room coordinates. |
| Fiona / Hewie / stalker status, trust, HP | behaviours | global | Story state, not room state. |
| camera, input, saves, movies, music, cutscene director, rumble | `main.c`, `camera`, `cutscene`, `camdirector`, `sound3d` | played-only/global | Story beats from a live room are deferred/dropped by `live-quiet?` (L4). |
| render passes, VR hands, screen effects | `main.c`, `vrhands.c`, `vrspotprobe.c` | played-only | Live ticks never draw. |


| Prompt 3 N4/N5: `sFollow[]`, `sLiveHold[]`, `sLiveHoldAt[]`, `live_tick`, `followers_tick`, `live_follow_start`, `live_can_see`, `roomseamless_hear`, `roomseamless_live_come`, `roomseamless_in_neighbour`, `roomseamless_follow_mark`, `roomseamless_hewie_here` | `roomseamless.c`/`.h`, scripts | remove in L1 | Replaced by owner-context ticks and `live_body_cross()`. |
| Prompt 3 ghost: `sNbGhost`, `neighbour-ghost` | `roomseamless.c`, `bind_engine.c` | remove | No ghost/fade/budget fallback. |
| Prompt 3/fix script guards: `room-live?`, `room-neighbour?`, `seam-neighbour?` tick exits, `seam-follower?`, `seam-live?`, `neighbour-hide-actor`, `slot-clear` live branch | scripts | remove/rework | Keep only the guards that are still meaningful after owner-context ticking; L1 removes the demotion guards. |

## L0 trace

- `live-trace` / `HGA_LIVE_TRACE=1` (and the temporary `neighbour-trace` alias):
  `ltrace t= id= name= owner= body.room= tri= pos= yaw= drawT= vis= alpha= motion= frame= why=`,
  for 30 ticks after a room-role change.
- `live: gone-from-view`, `live: after-her-gone`, `live: back-on-floor`, `live: place-at-exit`,
  `live: placed-anywhere`, `live: come-through`, `live: fiona-left`, `live: anim-reset`,
  `live: body-tri-reset`, `live: slot-clear`, `live: figure-at` are emitted by the Forth guards in
  `stalker/travel.fs`, `hewie/offscreen.fs`, `story/base.fs` and `story/kit.fs`.
- `live: JUMP` / `live: OUTSIDE` log a >20-unit move or an owner-mesh bounds failure; the actor is
  not moved and is skipped for that draw frame.
- `live-stats` (L10) is not implemented yet; `neighbour stats` remains the temporary timing line.

## Story beats at L4

The proposed default while `live-quiet?` is true:

- **Defer** until the room becomes played: scene/movie loads and keyed movies, music/track changes,
  `room-starts` visited bits, `say`/markers/offers, fades, camera starts (`cam-room-start`, `cam-on`),
  and entry placements (`room-enter`, `d.came-in`, `people-in`).
- **Drop with a log**: rumble/haptics, a held Fiona/forced move/follow from a room she is not in.
  Those are not meaningful without her body there; the room's own actor state stays untouched.

L4 may refine this list when the place instance can record deferred beats.

## Implemented so far

- **L0**: `live-trace`, `HGA_LIVE_TRACE`, `ltrace`, `live:` action/jump lines, and this inventory.
- **L1**: the Prompt 3 live/follower draw and script demotion are removed. Actors are drawn only
  for their owner room == the played room; a neighbour's actors are not drawn. The base scripts
  again run their ordinary off-screen behaviour. No ghost/fade.
- **L2**: `room_load_live` (currently a full-load wrapper over `room_load_view`) loads mesh, nav,
  lights, doors and placed objects without touching the played look or the global loot/vase
  resets. `live-info` prints each live room's nav/placed/doors/loot counts. ST_011 loading ST_012
  gave `nav=577 placed=1 doors=2` at the checkpoint.
- **L3**: `live_ctx_enter`/`live_ctx_leave` swaps `gEngine.room` with a live room and writes its
  room-local changes back; `live-quiet?`, `played-room`, `live-room?`, `live-probe`; Forth body
  read words use a converted proxy while a context is active (writes still use the real body).
  The probe on ST_011→ST_012 printed `room-id=ST_012`, Fiona `tri=397 pos=(56,0,-0.5)`, and exit
  0's spot, then restored ST_011.

## Still open

- L4 place instances per live room and the story-moment gate.
- L5 partitioning the actor frame/message delivery by owner context.
- L6 stalker/figure story-state guards.
- L7 cross-room paths and two-segment senses.
- L8 `live_body_cross` and removal of live-room doorway/exit teleports.
- L9 Hewie's cross-room follow.
- L10 drop-out, saves and performance measurement.

The per-room stores in the inventory are **not yet swapped** for loot, vases, levers, mirror,
spots, things, triggers, particles, messages, obstacles, camera sets or `e->blockers`; L3 only
swaps the `Room` struct and the body read proxy. That is the next work.
