\ S3: the story's stalker ticks in his own room's context while it is a drawn neighbour of the
\ played one. Run with seamless on: HGA_SEAM_FLAT=1 (CTest sets it for this file).
\   build/openhuey-src/openhuey --test openhuey-src/tests/rooms/test_live_stalker.fs
IN: test-live-stalker
USING: stalker-names tester engine game-state actors messages room-names game debug doors paths stalker stalker.state stalker.moving stalker.travel stalker.search fiona.state ;

: his ( xt -- x )  game:debilitas enter  execute  leave-actor ;
: drawn? ( -- flag )  [: him act.visible l@ 0<> ;] his ;
fvariable px0  fvariable py0  fvariable pz0  fvariable fx0  fvariable fy0  fvariable fz0
: his-pos ( -- )  game:debilitas body-pos  pz0 f!  py0 f!  px0 f! ;
: her-pos ( -- )  game:fiona body-pos  fz0 f!  fy0 f!  fx0 f! ;
: his-moved? ( -- flag )
    game:debilitas body-pos  {: F: x y z :}
    x px0 f@ f- fdup f*  y py0 f@ f- fdup f* f+  z pz0 f@ f- fdup f* f+  0.01e f> ;
: her-moved? ( -- flag )
    game:fiona body-pos  {: F: x y z :}
    x fx0 f@ f- fdup f*  y fy0 f@ f- fdup f* f+  z fz0 f@ f- fdup f* f+  0.01e f> ;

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
T{ her-moved? -> 0 }T
T{ game:debilitas body-room -> castle-1f-6 }T
T{ room-id -> castle-b1-1 }T
testing a path out through a door stops on the room's own side, with no swap
T{ [: my-room live-ctx-enter if  0 through  live-ctx-leave  then  self body-room ;] his -> castle-1f-6 }T
T{ room-id  game:fiona body-room  game:debilitas body-room -> castle-b1-1 castle-b1-1 castle-1f-6 }T
testing back through the seam: the room he is in becomes played and he does not vanish
1 -1 -90e door-swing  2 run-frames
1 tp-exit  40 run-frames
T{ room-id -> castle-1f-6 }T
T{ game:debilitas body-room  drawn?  [: played? ;] his -> castle-1f-6 -1 -1 }T
full-suite
test-summary
