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
| neighbour rooms, frozen `Room` copies, saved placed/doors/groups/vases | `roomseamless.c` `sNb[]`, `sNbLook[]`, `sNbState[]` | swapped/live | N1ÃƒÂ¢Ã¢â€šÂ¬Ã¢â‚¬Å“N3 object snapshots stay; the live layer must not re-use the Prompt 3 actor/follower fields. |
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
  for their owner room == the played room (S1 adds the neighbours' figures below). The base scripts
  again run their ordinary off-screen behaviour. No ghost/fade.
- **L2**: `room_load_live` (currently a full-load wrapper over `room_load_view`) loads mesh, nav,
  lights, doors and placed objects without touching the played look or the global loot/vase
  resets. `live-info` prints each live room's nav/placed/doors/loot counts. ST_011 loading ST_012
  gave `nav=577 placed=1 doors=2` at the checkpoint.
- **L3**: `live_ctx_enter`/`live_ctx_leave` swaps `gEngine.room` with a live room and writes its
  room-local changes back; `live-quiet?`, `played-room`, `live-room?`, `live-probe`; Forth body
  read words use a converted proxy while a context is active (writes still use the real body).
  The probe on ST_011ÃƒÂ¢Ã¢â‚¬Â Ã¢â‚¬â„¢ST_012 printed `room-id=ST_012`, Fiona `tri=397 pos=(56,0,-0.5)`, and exit
  0's spot, then restored ST_011.
- **S1 - the neighbours' figures, drawn static**: every drawn Actor whose owner room is a live
  neighbour is drawn inside that neighbour's portal pass with `T(owner -> played)` (the portal's
  `nvp`), in both portal modes - the window at the opening and the neighbour drawn whole once the
  eye is past the plane - and only there: the played room's loops still skip it
  (`actor_drawn_in_neighbour`), so it is drawn once. Its pose, `visible` and `alpha` are the last
  ones its own room left it in: nothing ticks it, re-owns it or moves it (I2 - the transform
  draws it, the stored position is untouched), and there is no fade and no distance gate.
  `roomseamless_figures()` picks them (owner room, `actor_shown`, not force-hidden, not
  this frame's draw skip); `draw_actor_owned()` (main.c) lights it from its own room, prepares its
  skin for the pose it is in and draws it. `doorway_faded()` returns 0 for such a figure behind a
  seam's own doorway (the opening's clip is the hiding); Original mode and a loading door keep the
  fade as it was. `neighbour-npcs` (0) turns the pass off, as it does for the objects.
  What a neighbour has is said once a room in the console - `neighbour: ST_012 draws 1 figure(s)`
  or `neighbour: ST_012 draws no figures: no actor has it as its owner - its room script has not
  run` (and `has N figure(s) - its own room left them hidden` when the room's own script hid them).
  **What hid a figure on leaving** (found in the tree, not guessed): a cast figure's own tick calls
  `pose` (`scripts/cast.fs`), whose last line is `visible = (its body's room == the played room) &&
  shown` - the one write that makes a figure vanish the moment the played room changes. **Which
  behaviour owns her matters**: the kitchen's Daniella is *not* a cast figure. `castle-b1-1.fs`'s
  `at-the-stove` calls `figure-on`/`figure-play`/`figure-at` on the story's figure slot 3, and
  `story.kit`'s `figure-in` prefers the *stalker* actor of the kind (`story.base:stalker-actor`,
  by name): `kind daniella` is loaded as the stalker `daniella` in slot 3 (`in-game` 0 - a scene's
  figure), so it is `scripts/stalker.fs` that shows and hides her - its `pose`, whose
  `played-here?` for a figure is `its body's room == the played room`, written straight to
  `visible`. A trace of every write (below) caught exactly one line on the leave: `visible 1 -> 0`
  at `stalker.fs:pose`, `played-here?` 0, body room ST_012, played ST_011. So the skip is in
  `stalker.fs` too - `figure-drawn-here?` (`self body-room room-id =` or `seam-adjacent?`), used
  by `played-here?` for a figure, with `kept-said` logging it once a leave through the same
  `figure-kept`. `cast.fs`'s `drawn-here?` is the same rule for the *cast* figures (crows, event
  characters). Nothing else hides a figure on leaving: the kitchen's place script does not unload
  her (`figure-out` is a story moment's, not a leave's; its `went` only puts her hands away), and
  `anim` is not reset for figures (the `-1 anim !` is `stalker/travel.fs`'s `gone-from-view` for
  the *stalker*, which also moves his body and clears his path; Hewie's hide is
  `hewie/offscreen.fs`). Adjacency, not the drawn set, is the test on purpose: a crossing can
  leave the room just left out of `sNb` for a tick or two (the normal-load fallback, the
  one-at-a-time neighbour gap), and the figure must not be hidden in that window and then stay
  hidden. When the room really drops out (not adjacent) `seam-adjacent?` is 0 and the same line
  hides it as it always did (and the story frees it as before, or the C side's
  `hide_actors_in_room` does when the room stops being drawn at all). Nothing else in the figure's
  tick changes: `look` is off for a stove figure, `fit-legs` already exits when its room is not the
  played one. `seam-adjacent?` is 0 while the seamless layer is off, so Original mode, `--flat` and
  the title keep the room's own rule untouched.
  **The owner room, and the bridge that was missing**: `body-place` takes the room
  (`( room tri -- )`) and a figure's `place` (cast.fs's and stalker.fs's alike), `to-exit` and
  `on-triangle` all pass `room-id`, so a figure placed while its room is played has that room as
  its owner and its position room-local - what the draw rule and `roomseamless_figures` both read.
  Both behaviours set it explicitly (`body-room!`) after each placement and say so when the owner
  changes (`figure-placed`: `neighbour: daniella: placed in ST_012 - its body is that room's,
  room-local`). The other half is the *bridge* from a hactor to the drawn `Actor`: `actor_of_hactor`
  used to know only the seven named characters by name prefix, so a scene's figure (`cast3`,
  `daniella` in a figure slot, the crows) resolved to nothing - `roomseamless_actor_owner_room` was
  -1, the played room's loops kept drawing it in the wrong room's frame, the neighbour pass never
  listed it, and both logs fell back to their "unknown room" wording. The behaviours that load a
  model now say which (`figure-model!`, bind_engine.c -> `roomseamless_bind_model`: cast.fs's
  `load`/`unload`, stalker.fs's `dressed`/`wear-figure`/`wear-own`, the homunculus's `start`), and
  `actor_of_hactor` takes that first, the name table as the fallback. The `live: figure-at ...
  room=ST_FFFFFFFF` line is about the *place* actor (the caller), not the figure, and is printed
  before the placement - FFFF there is expected.
  A room never entered still has no figures at all: its own script spawns and places them, and
  nothing is run for a neighbour to make one.
- **S2 - the figures live**: a neighbour's figures animate. Nothing in the seamless layer advances,
  resets or re-times them: `engine_tick` runs `actor_advance` over every loaded actor before the
  behaviours' frame (`bind_engine.c`, the tick's order), so a figure whose room is only *drawn* beside
  the played one keeps its motion going at one frame a tick (traced: her O_DNL/DNL_200 `frame` +1.000
  a tick over 800 ticks, `dt=1` throughout, across the leave and the return, no doubling and no gap).
  What *did* jump was the room's own re-issue: entering a room runs its place's `came-in`, and the
  kitchen's `at-the-stove` asks for her animation again (`figure-play` -> `on hold-anim` -> `pose-in`
  -> `motion-play`), which starts a motion from its first frame - correct for a fresh load, a visible
  skip for a figure kept from beside the room (traced: `before frame=12.00` -> frame 0 on the entry
  tick; leaving issues nothing, which is why only entry jumped). Both figure behaviours now keep a
  motion that is already playing and has not ended: `stalker.fs`'s `pose-in` (its figures) and
  `cast.fs`'s `on hold-anim` (cast figures) compare `motion@` with the animation asked for and skip
  `motion-play` when they match, so the frame runs on (traced after: 11 -> 12 -> 13 across the swap,
  and the crow's `before frame=57.00` restart gone). A finished one-shot still plays again from its
  first frame. The pose, place and `visible` are still S1's (the re-issue itself is harmless: the body
  is placed at the same spot and `figure-placed` only speaks when the owner room changes), and when
  the room really drops out and stops being drawn the C side hides the actor as before
  (`neighbour: daniella hidden as ST_012 stops being drawn`).
  **And their props live with them**: a prop that moves with a figure's pose keeps *no animation
  clock at all*. `object-follows ( obj slot )` (`story.kit`) binds a placed object to the figure in a
  scene slot (op 6 of `placed`, `Placed.follow`); from then on its frame is *read* from that figure's
  own motion - its phase (`frame / motion frames`) scaled to the object's track - in the tick
  (`placed_tick`, so its place and turn are right for anything that reads them) **and at the moment
  it is drawn** (`placed_pose_drawn`, used by `placed_draw`). The draw-time read is what makes a
  cutscene harmless: while a scene holds the room's tick the actors go on, and a follower is still
  drawn at the figure's current pose. The kitchen's `at-the-stove` says `ladle daniella-slot
  object-follows`; since no frame of the object's own is used, a cutscene's hold, a swap, an
  unload/reload or a snapshot restore has nothing to leave behind (the snapshot carries the binding,
  not a phase). Checked headless: with its stored frame forced to 7/50 and held, and again with the
  room's tick held (`pause!`), its drawn pose stayed exactly hers (rot -0.1,2.4,-0.2, pos
  14.40,11.98,21.64 at phase 0.96); after two rooms away and back the binding is set again by the
  room's `came-in` and the pose is hers again (phase 0.36, `frame=18/50`). `.placed-pose ( addr len )`
  prints an object's drawn pose and what it follows.
  **Objects with a clock of their own** keep one: `placed_anim` still restarts a fresh or stopped
  track, but one already running goes on (the same animation asked for, its keys loaded and not
  held), so a room's `came-in` re-issuing it does not jump it back. A kept room's objects are stepped
  by `room_tick(&sNb[i])` (`neighbours_update`, the `neighbour-objects` option), one frame a tick.

- **The swap log (I5)**: every played-room change logs `inv: swap ST_a->ST_b when=before ...`
  for each actor whose owner room is within two rooms of Fiona (owner, owner-local position,
  `drawn_in`, `T`), the same actors `when=after` on the next tick (after the frame's messages
  have placed her), and a `changed ... why=` line for each actor whose owner or local position
  changed. A real swap bumps `sRoomEpoch`; `roomseamless_live_ctx_leave` checks it and skips the
  context restore when it changed (or the context room is no longer the room it entered), so the
  real swap wins. Checked at the S3 checkpoint: `ST_011->ST_012` logged Fiona changing owner
  (`why=the player's own crossing`) and Debilitas unchanged (`owner=ST_011` and
  `local=(-18.94 0.00 -26.33)` both before and after; `drawn_in=ST_011 T=ok`).
- **S3 - the story's stalker ticks in his own room**: only the story's current stalker
  (`play-slot`, `figure?` false) gets this; scene figures (slots 3..5) stay S2 animation-only.
  `stalker.fs`'s `on tick` is `owner-tick`: when his owner room is a drawn neighbour (and not the
  played room) `owner-room-tick?` is true and his old tick body (`tick-frame`) runs between
  `live-ctx-enter(owner)` and `live-ctx-leave`. Inside it `gEngine.room` (mesh, nav, floor,
  doors, exits, areas, `room-id`, `light`/`placed` lookups) is the owner room's; the played
  room's lights-blockers list is kept aside and is empty in the context (a neighbour's scripts do
  not run); Fiona's body reads are the `roomseamless_live_body_proxy` copy converted through the
  active seam's T, never her real body. If no seam transform puts her in that room the context
  is refused and the tick frame is skipped rather than run in the wrong frame. A real `room`
  change inside the context bumps the epoch, and the leave skips its restore.
  `played?` for this stalker is `live-owner?` - "my owner room is played or still drawn beside
  it" - not "my body's room == `room-id`". `was-live` (state) is set each tick: true only while
  his room is a drawn neighbour (he ticks in its context); `room-changed` uses it so
  `entered-room` neither `back-on-floor`s him when she comes into the room he was live in (I3:
  no position change on a swap) nor `gone-from-view`s him when she leaves into a neighbouring
  room, and `pose`'s `played-here?` keeps him shown (S1's draw does the rest).
  Sound points made in the context (`sound-at`, `bank-sound-at`, and the engine's own through
  `engine_sound_at`) are converted back to the played room's frame (`roomseamless_live_point`)
  before the camera-relative placement, so his footsteps/growls/door knocks come from the right
  side of the doorway.
  **He cannot leave his room yet**: `stalker/travel.fs`'s `through` sees `no-go-while-live?` (the
  context, or a handler seeing a drawn-neighbour owner) and calls `stop-at-door` instead of
  changing `body-room!`/`came-by`: it logs `live: <name> stops at ST_... exit N ...`, puts him at
  the exit's own side (spot 2, else 0, via `body-place`), clears the out-going/door state and
  starts a fresh search in that room (inside the context; a handler outside it just stands). No
  swap, no `go-through`, no off-screen travel while live.
  Checked headless (`tests/rooms/test_live_stalker.fs`, `HGA_SEAM_FLAT=1`): after the
  ST_011->ST_012 seam he keeps owner `ST_011`, stays shown (`played?` true) and moves on its own
  floor for 90 ticks while the played room remains `ST_012` and Fiona's body does not move; a
  forced `through` of ST_011 exit 0 stops him there with his owner unchanged.

- **S4 - one body crosses a doorway on foot**: a stalker whose step takes him through a live
  doorway or seam carries on into the room beyond; he is not teleported, faded or snapped. The
  **C tick** (`roomseamless.c`'s `live_body_cross_tick`) keeps each body's owner-local place from
  the previous tick (`sLiveStep`). At the frame's **one crossing point** (after every actor frame,
  outside any live context - I5), it tests that segment against the opening in the body's
  **owner** frame: the segment must start on the room's side and end past the plane, and the
  point where it crosses must be inside the opening (across its width and between its floor and
  lintel) - a wall beside the doorway, a shut door or a shut gate never convert. The remembered
  place is reset by a teleport, a placement, an owner change, or a move of more than 25 units;
  it is tagged with the played-room epoch and re-tested in the owner frame after a swap. A valid
  crossing is converted **exactly once per tick** with the pair matrix
  (`roomseamless_actor_convert`: owner, tri, the stored place, the drawn model's place; the
  caches are cut) and logged
  `inv: cross frame=... order=body-before-player id=... name=... owner_before=ST_... owner_after=ST_... pos_before=(...) pos_after=(...) target=(...) target_room=ST_... floor=ST_... tri=... epoch=... player_pending=...`
  (`target` is Fiona's true place converted into the body's owner room; `floor` is the room the
  converted feet are on). **It is not a swap**: the played room does not change (I4), no
  `roomseamless_go` is called for the body and the swap log is not touched. (If a real swap's
  after picture sees an owner change a crossing made in the two ticks before, its `changed ...
  why=` line names `the body's own crossing (S4)` instead of `UNEXPECTED`.) Fiona is excluded
  (her doorway is the handover) and Hewie is left to L9. `roomseamless_live_room` now also counts
  the played room while a neighbour's context has `gEngine.room`, so the script's live-set test
  is right inside a context.
  **One order per frame**: `live_player_cross_tick` runs after `live_body_cross_tick`. A script's
  `seamless-go` (or Fiona's line test) only *begins* the handover; the `go-through` is held until
  that point, then delivered there (`hactor_deliver`). The played-room swap therefore happens
  after every body crossing and before the next actor frame, never in the middle of an actor
  frame. If a handler is still delivering at the point, the handover is queued and completed by
  `roomseamless_pre_frame` at the start of the next tick, before any actor. `room-epoch` gives
  Forth the epoch; `cross-step` re-reads its doorway line when it changes instead of aborting.
  Fiona's log is
  `inv: player-cross frame=... order=player-after-body|player-queued|player-at-pre-frame
  delivered=... owner_before=... owner_after=... pos_before=(...) pos_after=(...) target=... floor=...
  epoch=... exit=...`.
  **The script side** (`stalker/travel.fs`): `through` first asks whether both its own room and
  the target room are live and the room being run is its owner room (the played room, or a
  neighbour whose context is active). If so it starts a crossing instead of the old teleport:
  `cross-go` asks C for the exact opening line in the owner frame (`live-door-line`), walks to a
  point 4 units on the owner side of the line (a normal path; the body's own floor), then
  `cross-door` takes the line's middle, normal and half-width and `cross-step` moves him 1.2 units
  along the normal per frame. That is his own walk, not a teleport; the C tick converts as the
  segment crosses. `crossing` holds the mode and search logic off him while he does it; the
  ordinary `keep-on-floor` snap is skipped too (the doorway floor can be barred to him - it put
  him back on a random triangle otherwise). Once C has put his body in the target room,
  `cross-done` does the route's bookkeeping (`door-i`, `came-by`, the door state), keeps the
  lead/cry state (no `come-in`, so a door does not look like a new detection), resets the
  after-her clock when he is back in her room and hands him to `come-into-play`; into another
  drawn neighbour he searches on. A target that is **not drawn** takes the base game's off-screen
  door path: `through` changes his owner to that room and lets the off-screen route run (the trace
  `cross-offscreen`/`cross-offscreen-done` names the old and new owner); he does not stop in the
  wall or fade out as a figure of the room he left. A live target whose context is not his own
  still stops at S3's `stop-at-door`; Original mode keeps the base path - `--flat` and Original
  are untouched. A crossing that cannot be converted (no floor, a wall, or the 30-frame timer)
  stops him on his own side, again with the S3 stop line; nothing is forced. **No doorway fade**:
  `doorway_faded` now returns 0 for an actor whose owner room is live at a seamless exit (S1's
  neighbour exception extended to the played room), so a body crossing a seam is never half-faded
  and cannot be left half-faded at the door.
  **A crossing changes the body, never the AI** (the one design the S4 fixes follow). A body's owner
  room is a label and a frame. Crossing a seam re-parents it: `roomseamless_actor_convert` sets owner,
  triangle, place and turn, and the drawn model's caches (legs, shadow, cloth); nothing else. His
  mode, step, action, timers, animation and attack state are untouched - that is the whole difference
  from a chase in one room. What belongs to the room he left is not AI but a *read* taken in it: his
  way (points and triangles of that mesh) and goal. `owner-moved` (`stalker/travel.fs`) drops those,
  once, and asks the walking steps to plan afresh now (`plan-stale`) instead of when their own timers
  run out. It runs from `tick-frame` whenever his owner room is not the room his reads were last taken
  in (`owner-check`; `come-in` clears that memory: a fresh place is not a move), and from
  `room-changed` when the room played changes under him. Fiona's distance and sight are measured anew
  every frame from the converted read and are not kept.
  **A chase crosses by walking.** `live-door-target` retargets a plan whose goal lies beyond a live
  doorway of his owner room: to a point `SEAMLESS_THROUGH_DEPTH` (3) past the opening's plane on the
  owner's own doorway floor when the way is open (`live-door-open?`), 4 short of it when the leaf or
  gate is shut. `plan`, `replan` and `toward-her` take that (`her-plannable?`: her floor, or a live
  doorway toward her), the ordinary walking step carries him over the plane at his own speed and
  animation, and `live_body_cross_tick` converts him as the segment crosses the opening. `toward-her`
  does not stand at the end of such a way. There is no `cross-start`/`cross-step` interlude for a
  chase and nothing saved or restored; the interlude (`through`) is kept for a route's own door (a
  patrol leaving by an exit) where nothing is in flight. `foot-dist` falls back to the straight
  distance only for a read through a live doorway (`beyond-door?`); any other unreachable Fiona is -1,
  as in the original, and `senses` measures her and Hewie in turn as the original does.
  **Why the chase did not attack** (found by running a chase with a door beside the same chase without
  one, the same seeds): (1) `hactor.c`'s `bodied` kept one converted copy of a body for every live-room
  read, and `body-at` hands out a pointer into it, so `fiona body-at my-at vec-dist` compared his place
  with itself: in every neighbour-owner tick distance, facing and the reach test were garbage. Each
  actor now has its own copy. (2) A patch in `frame` played the walk animation whenever `anim` was 0
  in a chase, so every stand to watch her became a glide along the walk's root motion, never turning
  her way, and the 20-degree reach test never held. (3) The same-floor test was bypassed in a context
  to hide (1). All removed; `in-reach?` is the original's.
  **Freeze and stuck**: the interlude's stop (`stop-at-door` on a 30-frame timer or a lateral miss)
  left a body standing, step `noop`, anim 0, until its mode clock ran out; a chase no longer enters it.
  `stuck-check` (a walking step on a walking animation, a way ahead, no attack under way, no move for
  20 frames) was dead code - it counted down, then tested for up - and, once counting, fell over a
  float-stack slip in `nearest-seam-door`; it now drops the way and plans afresh, and logs
  `live-stuck` when a live doorway is within 15.
  **Legs**: `humanlegs_fit` kept a pointer to `gEngine.room.nav`, which is a *slot*: the played room
  now, a live neighbour's copy during a context. The feet were planted at draw time on the played
  room's triangles with the owner's triangle number. The leg state now keeps the header of the mesh
  it was fitted on.
  **The swap log** no longer calls a body's own walking step between its two pictures `UNEXPECTED`
  (only a script placement, an owner change not explained by a crossing, or a move longer than a walk
  can be); a body's first placement is not a jump from the origin; `come-in` into a room drawn beside
  the played one puts him on its floor instead of at (0, 0, 0) with no triangle.
  **Seam doorway floors**: when an active seam's line is made, every blocking flag on the nav
  triangles within the doorway's depth and width, on both sides, is cleared in both the played
  room and its loaded neighbour. Only active seam pairs are cleared; other doors keep the base
  game's blocked doorway triangles. This is what lets the A* planner and `navmesh_find`/slide
  see the doorway as floor instead of a wall.
  **Legs at a straddle** (the route interlude): `fit-legs` asks C for the floor the body is on
  (`live-leg-tri`): its own triangle while valid, else the last owner-side floor the legs stood on.
  `live-cross-state` logs, for 90 frames after a crossing, the owner, the Fiona read, both distances,
  mode, path target, `anim`, step, the wanted motion (`want-motion`: what his step and action ask
  for), chase/attack/combo state and the attack inputs (`live-attack-state`). The trace is **on by
  default** - `owner-moved` and `cross-done` arm it, `cross-done` also writes one
  `live-attack-state` line at the conversion itself, and `tick-frame` runs the trace before its
  cast/panic early exits. It needs no `seam-log`, setting or environment variable; `slog` writes it
  to `stderr`, so a desktop launch must capture stderr (`openhuey.exe 2> trace.log`). `seam-log`
  only switches the older seam portal/draw traces.
  **Fiona through an open live seam**: in a live owner context (`live-ctx?`) the AI's usual
  same-room sight walks only the owner room's triangles. If Fiona's actual room
  (`body-room-real`) is the played room and his is its live neighbour, `modes` treats an open
  active seam as the base game's "she went through that door": `fiona-seam-sees?` (his view
  range/angle at the converted read) or `fiona-seam-near?` (under 20), and the follow step calls
  `chase-begin` again. The sight persists in `seam-seen` through the chase step until their actual
  rooms are the same; a shut door, or a step other than `chase-step` before it is seen, keeps the
  old result.
  **Stale crossing flag**: an owner conversion clears `crossing`/`cross-t` in `owner-moved`. If a
  crossing flag is somehow left set while the step is already `chase-step` (or the chase step),
  `modes` clears it instead of returning early; this was the same-room stare: `sees=-1`,
  `mode=2`, `step_kind=1`, but the mode machine never ran. A real crossing (`cross-step` step)
  still exits `modes` as before.
  **S5 detection from a live neighbour**: while his tick runs in a drawn owner room (`live-ctx?`), a waiting/searching stalker lets the ordinary senses see or hear Fiona in the played room through an open seam: `fiona-live-detect?` admits `fiona-seam-sees-s5?` (view range/angle at the converted read), `fiona-seam-near-s5?` (under 40), or `fiona-heard-through-seam?` (a Fiona noise whose heard room is her real room), resolved by `live-seam-to?` from the seam transform and an open door. The normal `modes` re-entry calls `chase-begin`; there is no detection-only chase path. `fiona-seam-sees?`/`near?` keep the S4 follow-step behaviour and the original 20-unit near check.
  **The "there" cry**: `notice-cry` runs at the head of `chase-seen`, logs one `live-detect: room=... ctx=... d=... angle=... sight=... hearing=...` line and one `live-cry` line, plays `start-cry`, and raises `noticed`/`cries` once. The cry is not replayed by `owner-moved`, `cross-done`, a room load/swap, or another sight in the same detection; `search-again` (a real loss) clears it. The tests count `cries`, so a four-door chase must total one.
  **No snap**: the base place-at-exit / come-through / barge-in / leave-door / stop-at-door paths already refuse a live seam (`seam-between?`), and `placed-anywhere` refuses a live owner room. Only rooms that are not drawn, non-seam doors and Original mode keep the old doorway placement. A crossing is the S4 owner-frame walk; the S5 tests reset the jump sample at an owner change and fail on any same-owner move over 3 units.
  **S6: Hewie on his own feet in a live room**: a live seam is his own walk. The pop at the doorway was two base paths that still ran in a normal game. `hewie-live-on` was armed only while Hewie himself was the played character (the mini-game), so `fiona-left` kept the off-screen route: `1 away!`, `-1 body-tri!`, `through-act`, then `come-in` / `come-through` which place him on the exit spot and play the trot. Independently, `first-door` starts `walk-out` whenever he stands on an open seam's exit area, and `walk-out` is `through-exit` (the same room change and the same come-in). The handover's 40-unit `Hewie came too` placement, and its "no floor, he comes in by himself" report, are skipped for every seam handover (`seam-handover?` / `sPending`), not only when a script flag is set. `fiona-left` takes the walk on that handover. The follow words leave the same stack depth on every branch. `fiona-left` logs `live: hewie-follow reason=fiona-left` and leaves him where he stands. His tick, in that room's context, plans on its floor to the open seam (`live-door-target`, the same retarget Debilitas uses) and steps at most 1.6 a frame. `live_body_cross_tick` converts his body when that step crosses the plane — owner, triangle and place only — and logs `live: hewie-cross reason=body-crossed`. Her come / come-back / help, including the Whisper phrase (it sends the ordinary `command` and plays no gesture), logs `live: hewie-call reason=come` and takes the same walk. If the room is freed under him, `live: hewie-fallback reason=room-freed` and the base off-screen route, so he is not left shown in a room nothing draws. A door that is not a seam, a room that is not drawn, and Original mode keep the old entrance.
  `rooms_test_hewie_live` puts him close and 5 m back, Fiona crosses both ways through ST_019/ST_01A and ST_019/ST_01B, and a call from the next room uses the voice phrase. It fails if a same-owner move is over 3 units, his owner changes while he is still deep inside the room, the come-in trot or `through-act` plays, he is hidden or has no triangle while his room is live, or he does not reach her. The test window is the headless one: hidden, not focusable, no foreground call.
  `rooms_test_seam_chase` reproduces the desktop case: she crosses first, he is left 100 back in
  the neighbour context (over 40 away), action 24 starts, and he must return to the chase and
  pick an attack without a hit. It also drives S5 detection in both directions through the
  ST_019/ST_01A and ST_019/ST_01B doorways, checks one cry and no same-owner jump, and runs a
  four-door chase whose total cry count must stay one.


  **Trace**: every crossing logs `live-trace: cross-start|cross-done|cross-offscreen|
  cross-offscreen-done id= name= owner=ST_... tri= pos=(...) goal=ST_... local=(...) fade=...
  alpha=... doorway-fade=...`; `cross-start`'s local is the owner-side approach, `cross-done`'s is
  the converted body place, and `goal` is the room he is crossing into. The `inv: cross` and
  `inv: player-cross` lines add the frame, order, owner before/after, position before/after,
  Fiona's target in the owner frame, the floor room and the epoch.
  Checked headless (`rooms_test_live_stalker`, `HGA_SEAM_FLAT=1`): the story stalker walks
  ST_011 exit 1 -> ST_012 (the `inv: cross` line above) and back ST_012 exit 1 -> ST_011; the
  same doorway is then crossed **ten times in a row** with every end in the room beyond, the body
  drawn, and one `inv: cross` per trip. `rooms_test_live_chase` (`HGA_SEAM_FLAT=1`; 2 chases a doorway in the quick run, 20 below
  `full-suite`) chases Fiona through each seam doorway between ST_019, ST_01A and ST_01B, each way, with
  her in the room beyond and with her leaving the room he is in, plus no-door chases in the same
  rooms, and fails if he never gets through, his triangle is none, he walks in place over 20 frames,
  his `anim` is not `want-motion` for over 20 frames or 30 frames after the crossing, a frame that
  begins well within reach, facing her, ends with no attack picked, or he is never offered the attack.
  Headless `--test` windows are created hidden, non-focusable
  and as utility windows, with `SDL_SetWindowFocusable(false)`; no foreground/focus API is used.
  A player handover (`seamless-go`) during his crossing ends
  with both in ST_012 and him still drawn. The played room changes only at the crossing point;
  every crossing trace shows `fade=0.00`. The room, seam and layout checks are green on the same
  build. **Sean's checkpoint**: let Debilitas wander through a door between two rooms you can see
  - no pop, teleport or fade; watch 2 minutes (never scattered or lost); a chase through a
  doorway; R1-R6.


## Still open

- **S1's answer, for the decision**: a drawn neighbour has a figure only if its own room's script
  placed one. The kitchen casts Daniella when it is entered, but her body comes from her scene's
  `figure-at`; until that scene has run she has no owner room, so no neighbour draws her. Whether a
  neighbour should run its own figure placement (and what that would cost) is the next part's
  decision, not S1's: S1 draws what exists and says so.
- L4 place instances per live room and the story-moment gate.
- L5 partitioning the actor frame and message delivery by owner context (S3 is the narrow case:
  only the story stalker's tick, never its messages or the other actors).
- L6 stalker/figure story-state guards.
- L7 cross-room paths and two-segment senses. **S4's part is in**: a live body's path is retargeted
  to the owner side of a live doorway (`live-door-target`/`live-door-exit`) and `toward-her`
  crosses there; the two-segment senses and the rest of the chase crossing are S5.
- L8 `live_body_cross`: **S4 (done)** for a body's own step through a live doorway - converted in
  its owner frame, logged `inv: cross`, never a swap. Hewie's body uses the same conversion while
  his room is live (S6). The old off-screen doorway/exit teleports remain for rooms that are not
  drawn and for Original mode.
- L9 Hewie's cross-room follow: **S6 (done)** for a live seam (his own walk and body-only owner
  change); rooms that are not drawn and Original mode still use his off-screen path.
- L10 drop-out, saves and performance measurement.

The per-room stores in the inventory are **not yet swapped** for loot, vases, levers, mirror,
spots, things, triggers, particles, messages, obstacles, camera sets or `e->blockers`; L3 only
swaps the `Room` struct and the body read proxy. That is the next work.
