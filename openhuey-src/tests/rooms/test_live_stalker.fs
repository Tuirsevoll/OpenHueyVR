\ S3/S4: the story's stalker ticks in his own room's context while it is a drawn neighbour of the
\ played one, and walks through the seam on foot (S4: the C tick converts his owner once the step
\ crosses the opening; the played room stays Fiona's). The chase's plan is retargeted to the
\ owner side of the live doorway, and the crossing trace shows the owner, goal, local target and
\ fade. Run with seamless on: HGA_SEAM_FLAT=1 (CTest sets it for this file).
\   build/openhuey-src/openhuey --test openhuey-src/tests/rooms/test_live_stalker.fs
IN: test-live-stalker
USING: stalker-names tester engine game-state actors messages room-names game debug doors paths stalker stalker.state stalker.moving stalker.travel stalker.search stalker.senses fiona.state ;
: body-now ( -- room )  game:debilitas body-room ;

: his ( xt -- x )  game:debilitas enter  execute  leave-actor ;
: drawn? ( -- flag )  [: him act.visible l@ 0<> ;] his ;
: check-back-cross ( -- )
    body-now 17 = 0= if  s" S4: the body did not cross back into ST_011" t-fail  then ;
: check-room ( room -- )  room-id = 0= if  s" S4: the played room changed" t-fail  then ;
: check-her-room ( room -- )  game:fiona body-room = 0= if  s" S4: Fiona's room changed" t-fail  then ;
: check-in-11 ( -- )  body-now 17 = 0= if  s" S4: he left ST_011 during the live search" t-fail  then ;
fvariable px0  fvariable py0  fvariable pz0  fvariable fx0  fvariable fy0  fvariable fz0
: his-pos ( -- )  game:debilitas body-pos  pz0 f!  py0 f!  px0 f! ;
: her-pos ( -- )  game:fiona body-pos  fz0 f!  fy0 f!  fx0 f! ;
: his-moved? ( -- flag )
    game:debilitas body-pos  {: F: x y z :}
    x px0 f@ f- fdup f*  y py0 f@ f- fdup f* f+  z pz0 f@ f- fdup f* f+  0.01e f> ;
: her-moved? ( -- flag )
    game:fiona body-pos  {: F: x y z :}
    x fx0 f@ f- fdup f*  y fy0 f@ f- fdup f* f+  z fz0 f@ f- fdup f* f+  0.01e f> ;
: check-drawn ( -- )  drawn? 0= if  s" S4: the crossed-to figure is not drawn" t-fail  then ;
\ the test's own hold: after a forced crossing the AI would otherwise chase straight back
: hold-him ( -- )  [: 0 out-going !  -1 making-for !  ['] noop step !  0 repath-her !  no-search search-phase !  -1 entering ! ;] his ;
\ S4: run until his body's owner is `room` (the crossing is complete), at most `frames`.
: until-room ( room frames -- )
    {: room n :}
    begin  n 0>  game:debilitas body-room room <>  and  while
        1 run-frames  n 1- to n
    repeat ;

free-play
castle-1f-6 room!  20 run-frames
s" fiona" actor-named body-tri debug:debilitas-tri  3 run-frames
testing the kitchen is played and Debilitas stands in it, shown
T{ room-id  game:debilitas body-room  drawn? -> castle-1f-6 castle-1f-6 -1 }T
testing the seam's exit reached, so the room beyond is loaded beside it
1 tp-exit  40 run-frames
1 -1 -90e door-swing  2 run-frames
T{ room-id  game:debilitas body-room -> castle-1f-6 castle-1f-6 }T
testing the seamless handover into the room beyond
T{ 1 seamless-go -> -1 }T
40 run-frames
T{ room-id -> castle-b1-1 }T
testing his owner room is the room she left, still his, and he is still shown
T{ game:debilitas body-room  drawn?  [: played? ;] his -> castle-1f-6 -1 -1 }T
testing his tick keeps the played room (the context is entered and left)
T{ room-id -> castle-b1-1 }T
testing he keeps ticking there: a live room's search moves him on its own floor
-1 broadcast fiona-unseen  deliver
[: my-room live-ctx-enter if  search-again  live-ctx-leave  then ;] his
his-pos  her-pos
90 run-frames
0 broadcast fiona-unseen  deliver
T{ his-moved? -> -1 }T
castle-b1-1 check-her-room
check-in-11
T{ room-id -> castle-b1-1 }T
testing the chase plans through the live doorway to her room
T{ [: my-room live-ctx-enter if  fiona body-tri fiona body-at stalker.moving:plan 0>  live-ctx-leave then ;] his -> -1 }T
T{ [: my-room live-ctx-enter if  fiona body-tri fiona body-at stalker.moving:plan drop  live-door-exit  live-ctx-leave then ;] his -> 1 }T
testing a live doorway: he walks ST_011 exit 1 into the room she is in, on foot
T{ [: my-room live-ctx-enter if  1 through  live-ctx-leave  then  self body-room ;] his -> castle-1f-6 }T
her-pos
castle-b1-1 1200 until-room
1 run-frames
hold-him
[: pose ;] his
T{ game:debilitas body-room  room-id  game:fiona body-room -> castle-b1-1 castle-b1-1 castle-b1-1 }T
castle-b1-1 check-her-room
check-drawn
testing back through the seam on foot: her room unchanged, he walks into the room beside it
[: 1 through ;] his
her-pos
castle-1f-6 1200 until-room
1 run-frames
hold-him
[: pose ;] his
castle-b1-1 check-room
check-back-cross
castle-b1-1 check-her-room
check-drawn
: ten-crossings ( -- )
    10 0 do
        [: my-room live-ctx-enter if  1 through  live-ctx-leave  then ;] his
        i 1 and if  castle-1f-6  else  castle-b1-1  then  1200 until-room
        1 run-frames
        hold-him
        [: pose ;] his
        i 1 and if  castle-1f-6  else  castle-b1-1  then  body-now = 0= if
            s" S4: a repeated crossing ended in the wrong room" t-fail
        then
        check-drawn
    loop ;
testing the same live doorway ten times headless: every crossing ends in the room beyond, drawn
ten-crossings
\ S4 regression: a real chase starts in ST_011 with Fiona in ST_01A and crosses the same door.
\ His goal afterwards is her live read - not his own landing point - and the step is still the
\ chase's, not the door's backing-away. `cross-state-trace` is on for the crossing (cross-done
\ arms its 90 frames), so the headless log shows read/real/goal/mode.
variable chase-home  variable cross-tri
: chase-crossing-ok? ( -- )
    [: my-room live-ctx-enter if
          my-mode @ after-her <> if
              s" S4: the chase left after-her across the live doorway" t-fail
          then
          goal-at fiona body-at vec-dist 2e f> if
              s" S4: the chase's goal stayed at his landing point" t-fail
          then
          fiona foot-dist 0e f< if
              s" S4: the chase has no reachable Fiona read after crossing" t-fail
          then
          step @ ['] chase-step <>  chasing? 0=  and if
              s" S4: door backing-away replaced the chase step after crossing" t-fail
          then
          live-ctx-leave
       then ;] his ;
: one-chase ( -- )
    [: 1 through ;] his  1 run-frames  hold-him
    game:fiona body-room chase-home !
    game:debilitas body-tri cross-tri !
    body-now chase-home @ = if
        s" S4: the chase's start was already in her room" t-fail
    then
    [: my-room live-ctx-enter if
          after-her mode!  chase-start  live-ctx-leave
       then ;] his
    chase-home @ 1200 until-room
    30 run-frames
    cross-tri @ game:debilitas body-tri <> if
        s" S4: his body triangle did not change across the crossing" t-fail
    then
    [: anim @ want-motion = ;] his 0= if
        s" S4: his animation does not match the wanted chase motion" t-fail
    then
    chase-crossing-ok?
    hold-him ;
testing back through the seam: the room he is in becomes played and he does not vanish
1 -1 -90e door-swing  2 run-frames
1 tp-exit  40 run-frames
T{ room-id -> castle-1f-6 }T
T{ game:debilitas body-room  drawn?  [: played? ;] his -> castle-1f-6 -1 -1 }T
testing her handover while he is crossing the same doorway: one owner change, he stays drawn
[: 1 through ;] his
1 seamless-go
castle-b1-1 1200 until-room
1 run-frames
hold-him
[: pose ;] his
T{ room-id -> castle-b1-1 }T
T{ game:debilitas body-room -> castle-b1-1 }T
hold-him
[: pose ;] his
check-drawn
testing a base follow-through call in a seam room does not place him
his-pos
[: back-on-floor ;] his
1 run-frames
T{ his-moved? -> 0 }T
testing a chase through the live doorway: her read is its goal, the chase step carries it on
his-pos
one-chase
T{ his-moved? -> -1 }T
full-suite
test-summary
