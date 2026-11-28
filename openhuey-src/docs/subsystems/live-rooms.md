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
  **The chase's target through the opening**: `live-door-target` retargets a plan whose goal lies
  beyond a live doorway to a point 4 units inside on the owner floor - even when Fiona's proxy
  triangle is still valid - and `live-door-exit` names the owner-side exit. `toward-her` plans
  there, refreshes the after-her clock while she is beyond a door and calls `cross-here` at the
  path's end, which enters through `through`. When the played room changes while he is live,
  `room-changed` clears his path and goal, so he re-plans through the new doorway instead of
  running at the old spot.
  **Base door placements are off for a seam**: `seam-between?` says when two rooms are the sides
  of a live seam pair. `place-at-exit`, `come-through`, `walk-in`, `enter-her-room`,
  `back-on-floor`, `placed-anywhere`, `stop-at-door`, `leave-door` and `barge-in` skip their
  exit-spot / random placement for such a pair while the seamless layer is on; the body stays
  where it is and the state goes on to `come-into-play`. Original mode and loading doors (not a
  seam pair) take the old paths unchanged. `seam-came` marks a room reached on foot through a
  seam; `came-by-seam?` also checks the room pair, so a stale/unset flag cannot re-enable a base
  placement. A random `placed-anywhere` is never taken in a live room while the layer is on.
  **Jump trace**: every `body-place` / `body-place-at` placement (and the cast's own) reports
  through `live_move_note`. A move over 2 units or into another owner room logs
  `live-jump: frame=... id=... name=... why=... owner=ST_...->ST_... before=(...) after=(...)
  dist=... tri=...`; the body's own walk and the seam conversion (`why=seam-convert`) are not
  logged.
  **Legs at a straddle**: `fit-legs` asks C for the floor the body is on (`live-leg-tri`). While
  its own triangle is valid that is it; once the body centre is past the opening and its triangle
  is gone, it returns the last owner-side floor the legs stood on, so the legs stay on the room
  its feet are still over rather than folding off the mesh. After C converts, the body's target
  triangle is returned first and the legs fit the target floor.
  **After the crossing**: `cross-done` sets `seam-came` and `seam-floor-t` (120 frames).
  `keep-on-floor` then calls `seam-floor!` instead of its usual nearest-triangle search: that
  clamps the body onto the triangle the crossing gave it and sets its target-floor height. The
  converted triangle is valid by construction (`navmesh_find` made it), but its doorway flags are
  blocked for the body's mask - the old `keep-on-floor` treated that as "find the nearest free
  triangle" and could snap the body a room away. The seam room never takes that search. The
  conversion also resets the human-leg height easing (`actor_cut`: new height, `fitted` cleared),
  so a local floor height change (e.g. 50 in one room, 0 in the next) cannot fold the legs across
  rooms.
  **Hewie on a handover**: `hewie.fs`'s `on arrived` calls `seamless-hewie-here?` for a nearby
  Hewie; C's `roomseamless_hewie_here` converts him with the handover matrix. The swap log now
  names that move `Hewie came with the handover (S4)` instead of `UNEXPECTED`, so it is no longer
  counted as an unexplained local-position change.
  **The Fiona read after a crossing**: the live body proxy converts not only the room and position
  but the nav triangle too (`navmesh_find` under the converted point in the owner room); the old
  room's triangle index was being used against the owner room's mesh, so the chase's path planning
  saw her as unreachable and the AI stood still. A converted point in the doorway's undrawn
  black-box void has no owner-side triangle; it is moved to the nearest owner floor as a read-only
  place instead of leaving `tri=-1`. In a live seamless room `foot-dist` falls back to the
  converted direct distance when the path cannot cross the doorway, and `senses` measures both
  Fiona and Hewie every frame instead of alternating. `cross-read-reset` clears the path, goal,
  target, Fiona distance and sight flag on a crossing or player room change. If he was after her,
  `room-changed` sets `repath-her`; the next owner-context frame runs `chase-start` instead of
  leaving him in `waiting-about`/wandering. The owner-context senses accept a live read in
  another drawn room (`live-read?`, not just the same owner room), so `foot-dist` is not `-1`
  merely because she is on the played side of the seam. `toward-her` writes her live read to
  `goal-tri`/`goal-at` on every replan, so after a crossing the target follows Fiona instead of
  staying at `cross-done`'s landing point; the same aim is refreshed while a chase runs.
  `round-to-her` is skipped inside a neighbour owner context (the proxy read is authoritative).
  A crossing into a neighbour always sets `repath-her`; the frame runs that repath after
  `modes`, so no other step can replace it before it plans. `cross-start` saves the step,
  `step-t`, `chase-act`, `act-xt`, `hold-off`, `took` and wanted motion; `cross-done`
  restores them, keeps an already-running chase step (`chase-run`/`chase-step`) instead of
  replacing it with a fresh follow, and re-applies the saved walk/attack animation after
  `actor_cut`. While after her and more than 15 away, a zero `anim` is repaired to `mode-walk`.
  A live seam doorway is not a base door for `door-watch`/`backing-from-door`; `door-passed`
  also clears `push-exit`, so the `$404` step-back cannot replace the chase step after a crossing.
  The body proxy clamps a converted point to the owner floor only while that current point is
  inside a live doorway void (depth/width/height), never from a remembered point; a point still
  in the other room keeps moving even if it has no owner-side triangle.
  **Seam doorway floors**: when an active seam's line is made, every blocking flag on the nav
  triangles within the doorway's depth and width, on both sides, is cleared in both the played
  room and its loaded neighbour. Only active seam pairs are cleared; other doors keep the base
  game's blocked doorway triangles. This is what lets the A* planner and `navmesh_find`/slide
  see the doorway as floor instead of a wall.
  **Stuck fallback**: if a chase makes no progress for 20 frames within 15 units of an active
  seam doorway, `stuck-check` logs `live-stuck` with his position, triangle and doorway, then
  starts the normal doorway crossing instead of standing. `live-stuck-count`/`live-stuck-reset`
  expose the count for headless checks.
  **Legs**: every owner conversion/teleport-sized move calls `actor_cut`, which now resets the
  full leg-fit state (nav, tri, asked, fitted, plant, height/last, keep) as well as the easing.
  `live-cross-state` logs, for 90 frames after each crossing, the owner, the Fiona place the AI
  read (room, triangle, local), her real place, both distances, the AI mode, the path target,
  `anim`, `step`, `step_t`, `step_kind`, the wanted motion, chase/attack/combo state, path state
  and live-door exit. It reports the real played room (`played-room`) rather than the context
  room, and computes `dist` from the converted read and his owner-local body.
  **Trace**: every crossing logs `live-trace: cross-start|cross-done|cross-offscreen|
  cross-offscreen-done id= name= owner=ST_... tri= pos=(...) goal=ST_... local=(...) fade=...
  alpha=... doorway-fade=...`; `cross-start`'s local is the owner-side approach, `cross-done`'s is
  the converted body place, and `goal` is the room he is crossing into. The `inv: cross` and
  `inv: player-cross` lines add the frame, order, owner before/after, position before/after,
  Fiona's target in the owner frame, the floor room and the epoch.
  Checked headless (`rooms_test_live_stalker`, `HGA_SEAM_FLAT=1`): the story stalker walks
  ST_011 exit 1 -> ST_012 (the `inv: cross` line above) and back ST_012 exit 1 -> ST_011; the
  same doorway is then crossed **ten times in a row** with every end in the room beyond, the body
  drawn, and one `inv: cross` per trip. A real chase crosses the door with `mode=0`, a valid
  `read_tri`/`ai_dist`, `goal-at` at Fiona's read and the chase step intact (the test also ran
  five times headless with `live-cross-state`); its trace records the step, wanted walk and path
  so a held or standing step is visible. The headless chase also checks that the body triangle
  changes across the crossing, that 30 frames later `anim` equals the wanted motion, and that
  no `live-stuck` event is counted. Headless `--test` windows are created hidden, non-focusable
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
  its owner frame, logged `inv: cross`, never a swap. The old off-screen doorway/exit teleports
  remain for rooms that are not drawn, Original mode and Hewie (L9).
- L9 Hewie's cross-room follow.
- L10 drop-out, saves and performance measurement.

The per-room stores in the inventory are **not yet swapped** for loot, vases, levers, mirror,
spots, things, triggers, particles, messages, obstacles, camera sets or `e->blockers`; L3 only
swaps the `Room` struct and the body read proxy. That is the next work.
