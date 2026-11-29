\ S4: a stalker chases Fiona through a seam doorway on foot (docs/subsystems/live-rooms.md): twenty
\ chases through each doorway between ST_019, ST_01A and ST_01B, each way - her in the room beyond,
\ and her leaving the room he is chasing her in - and a no-door chase in the same room for what a
\ chase is without one. Every chase is watched frame by frame, and fails if:
\   - he never gets through, or his body's triangle is not one of the room beyond's;
\   - he walks (his walking animation, far from her, not attacking) without moving for over 20 frames;
\   - his animation is not what his step and action ask for (`want-motion`) for over 20 frames, or
\     30 frames after his crossing;
\   - a frame begins with her well within his reach (under 14, within 10 degrees of his heading, the
\     floor the same, nothing holding him off, his chase on a walking or watching action) and ends
\     with no attack picked from his tables;
\   - he is never offered the attack at all in the time he has.
\ Needs the seamless layer on: HGA_SEAM_FLAT=1 (CTest sets it for this file). Headless: the window
\ the test runs in is hidden and not focusable.
\   build/openhuey-src/openhuey --test openhuey-src/tests/rooms/test_live_chase.fs [--full]
IN: test-live-chase
USING: stalker-names tester engine game-state actors messages room-names game debug doors paths flag-names facts vectors stalker stalker.state stalker.anims stalker.moving stalker.travel stalker.search stalker.senses stalker.chase stalker.attack stalker.names fiona.state ;

: his ( xt -- x )  game:debilitas enter  execute  leave-actor ;
: blind ( on -- )  if  stalkers-blind state-flag-set  else  stalkers-blind state-flag-clear  then ;

\ ---- where things go: a spot `d` inside a doorway, in the frame of the room being run ----
fvariable face-deg  fvariable lat
create spot /vec allot
: inside-of ( exit F: d -- ok? )   \ (the opening's middle less its normal times d; face-deg: toward the opening)
    {: e F: d :}
    e live-door-line 0= if  fdrop fdrop fdrop fdrop fdrop fdrop  false exit  then
    {: F: cx cy cz nx nz half :}
    cx nx d f* f-  nz lat f@ f* f-  cy  cz nz d f* f-  nx lat f@ f* f+  spot vec!
    nx nz fatan2 pi f/ 180e f* face-deg f!  true ;
$2C020068 constant his-floor   \ (the floor that stops him: the Pursuer's mask)
: spot-tri ( -- tri | -1 )   \ (the triangle under the spot if he may stand on it, else -1)
    spot vec@ nav-tri dup 0< if  exit  then
    dup nav-flags his-floor and if  drop -1  then ;
create tries  0 , -5 , 5 , -10 , 10 , -15 , 15 , -20 , 20 , -25 , -30 , -35 , -40 , -45 , -50 , -55 ,
: find-spot ( exit F: d -- ok? )   \ (spot and face-deg set where he may stand: d inside, else nearer or farther by 5s)
    {: e F: d :}
    5 0 do
        i 1+ 2/ s>f 8e f*  i 1 and if  fnegate  then  lat f!
        16 0 do
            e  d  i cells tries + @ s>f  f+  inside-of if
                spot-tri 0< 0= if  true unloop unloop exit  then
            then
        loop
    loop  false ;
: place-her ( exit -- ok? )   \ (in the room played, 45 in, facing the opening)
    45e find-spot if  spot vec@ face-deg f@ tp-facing  true  else  false  then ;
: ctx-run ( xt -- )   \ (as him, in his own room's context when it is not the one played)
    game:debilitas enter
    my-room room-id = if  execute
    else  my-room live-ctx-enter if  execute  live-ctx-leave  else  drop  then  then
    leave-actor ;
variable put-room  variable put-exit  variable put-tri
: fresh-chase ( -- )   \ (his state as a chase's start: nothing under way)
    0 in-attack !  -1 combo !  0 took !  0 hold-off !  0 plan-stale !  0 crossing !
    0 out-going !  -1 making-for !  no-search search-phase !  0 stuck-t !  0 sent !  0 freeze-t !
    my-path path-clear ;
: placed-him ( -- )   \ (as him, in his room's context)
    fresh-chase  put-room @ put-tri @ spot vec@ body-place  face-deg f@ deg>rad body-turn ;
variable put-ctx
: put-him ( room exit F: d -- ok? )   \ (him there facing the opening, in that room's own context)
    put-exit !  put-room !
    put-room @ room-id = 0= put-ctx !
    put-ctx @ if
        put-room @ live-ctx-enter 0= if  fdrop false exit  then
    then
    stalkers-stay state-flag-clear
    put-exit @ find-spot  if  spot-tri put-tri !  ['] placed-him his  true  else  false  then
    put-ctx @ if  live-ctx-leave  then ;
: start-chase ( -- )  [: after-her mode!  chase-start ;] ctx-run ;

\ ---- watching a chase ----
variable x-room0  variable x-tri0  variable x-frame  variable x-tri1  variable x-room1  variable tri-moved
variable a-frame  variable mis-run  variable mis-max  variable still-run  variable still-max
variable bad-offer  variable offered  variable bad-tri  variable frame#  variable w-pre  variable last-at
fvariable px  fvariable pz
: reset-watch ( -- )
    game:debilitas body-room x-room0 !  game:debilitas body-tri x-tri0 !  game:debilitas body-room last-at !
    -1 x-frame !  -1 a-frame !  0 mis-run !  0 mis-max !  0 still-run !  0 still-max !
    0 bad-offer !  0 offered !  0 bad-tri !  0 frame# !  0 w-pre !  0 tri-moved !
    game:debilitas body-pos pz f!  fdrop px f! ;
: walking? ( -- flag )   \ (his own walking step, on a walking animation: walking at her or stalking her, or after her not yet seeing her)
    anim @ $FF00 and walk-anim = 0= if  false exit  then
    chasing? if  chase-act @ walk-at-act =  chase-act @ stalk-act =  or exit  then
    step-kind 1 = if  my-path path-left? exit  then
    step-kind 2 = ;
: well-in-reach? ( -- flag )   \ (before the frame: the table must be asked in it)
    chasing? 0= if  false exit  then
    moving-act? 0= if  false exit  then
    in-attack @ 0<>  hold-off @ 0<>  or if  false exit  then
    self body-room fiona body-room <> if  false exit  then
    d-fiona f@ f0< if  false exit  then
    d-fiona f@ 14e f< 0= if  false exit  then
    attack-angle 0.17e f< 0= if  false exit  then
    same-floor? ;
: sample-before ( -- )  [: well-in-reach? w-pre ! ;] his ;
: note-cross ( -- )
    x-frame @ 0< 0= if  game:debilitas body-tri x-tri0 @ <> if  -1 tri-moved !  then  exit  then
    game:debilitas body-room x-room0 @ = if  exit  then
    frame# @ x-frame !  game:debilitas body-tri x-tri1 !  game:debilitas body-room x-room1 ! ;
variable was-atk  variable is-door
: note-attack ( -- )   \ (an attack picked - a fresh one, and after the doorway when there is one)
    in-attack @ 0<>  combo @ 0< 0= or  was-atk @ 0=  and  a-frame @ 0< and
    is-door @ 0=  x-frame @ 0< 0= or  and if  frame# @ a-frame !  then
    in-attack @ 0<>  combo @ 0< 0= or  was-atk ! ;
: note-offer ( -- )
    w-pre @ 0= if  exit  then
    1 offered +!
    in-attack @ 0=  combo @ 0< and  chasing? and  moving-act? and if  1 bad-offer +!  then ;
: note-anim ( -- )
    anim @ want-motion <> if  1 mis-run +!  mis-run @ mis-max @ max mis-max !  else  0 mis-run !  then
    mis-run @ 21 = if  ." MIS " frame# @ . anim @ . want-motion . chase-act @ . step-kind . in-attack @ . combo @ . my-mode @ . d-fiona f@ f. chasing? . crossing? . cr  then
    x-frame @ 0< if  exit  then
    frame# @ x-frame @ -  30 =  mis-run @ 0<> and if  100 mis-max !  then
    game:debilitas body-tri 0< if  1 bad-tri +!  then ;
: far-from-her? ( -- flag )  d-fiona f@ f0<  d-fiona f@ 25e f>  or ;
: note-still ( -- )
    game:debilitas body-pos {: F: x y z :}
    x px f@ f- fdup f*  z pz f@ f- fdup f* f+ fsqrt  {: F: moved :}
    x px f!  z pz f!
    game:debilitas body-room last-at @ <> if  game:debilitas body-room last-at !  0 still-run !  exit  then
    frame# @ 45 < if  0 still-run !  exit  then   \ (a chase just begun: his walk fades in)
    still-run @ 21 = if  ." STILL " frame# @ . anim @ . chase-act @ . step-kind . in-attack @ . d-fiona f@ f. cr  then
    moved 0.02e f<  walking? and  in-attack @ 0= and  far-from-her? and if
        1 still-run +!  still-run @ still-max @ max still-max !
    else  0 still-run !  then ;
: sample-after ( -- )
    [: note-cross  note-attack  note-offer  note-anim  note-still ;] his
    1 frame# +! ;
variable verbose
: show ( -- )  frame# @ 20 mod 0= if  frame# @ . game:debilitas body-room . [: d-fiona f@ f. anim @ . want-motion . in-attack @ . chase-act @ . step-kind . still-run @ . ;] his  cr  then ;
variable w-door
: watch ( frames door? -- )   \ (until an attack is picked and 40 frames more, or the frames are up)
    is-door !  reset-watch  0 was-atk !
    0 ?do
        sample-before  1 run-frames  sample-after  verbose @ if  show  then
        a-frame @ 0< 0=  frame# @ a-frame @ - 40 >  and if  leave  then
    loop ;

variable pair-i  variable chase-kind
: chase-fail ( addr len -- )   \ (said with which chase it was: its number and kind)
    ." [chase " pair-i @ 1- . chase-kind @ . ." frame " frame# @ . ." still " still-max @ . ." mis " mis-max @ . ." ] "
    [:
        ." state " self body-room . room-id . d-fiona f@ f. anim @ . chase-act @ . step-kind . in-attack @ . hold-off @ . attack-angle f. same-floor? . my-mode @ . combo @ . chasing? . x-frame @ . cr
    ;] his
    t-fail ;
\ ---- what a chase must have been ----
: judge ( door? -- )
    if
        x-frame @ 0< if  s" S4: he never got through the doorway"  chase-fail  exit  then
        x-room1 @ x-room0 @ = if  s" S4: his owner room did not change"  chase-fail  then
        x-tri1 @ 0< if  s" S4: his triangle after the crossing is none"  chase-fail  then
        x-tri1 @ x-tri0 @ =  tri-moved @ 0=  and if  s" S4: his triangle did not change"  chase-fail  then
        bad-tri @ if  s" S4: he stood on no triangle after crossing"  chase-fail  then
    then
    still-max @ 20 > if  s" S4: he walked in place for over 20 frames"  chase-fail  then
    mis-max @ 20 > if  s" S4: his animation was not what his step asked for"  chase-fail  then
    bad-offer @ if  s" S4: in reach, facing her, and no attack was picked"  chase-fail  then
    a-frame @ 0< if  s" S4: he was never offered the attack"  chase-fail  then ;

\ ---- the chases ----
\ played room Y, X beside it, both doors open: one in which she stands in Y and he chases her from X;
\ one in which both are in X and she goes through into Y with him after her; and one with no door
: wait-room ( room frames -- )
    {: r n :}  n 0 do  room-id r = if  unloop exit  then  1 run-frames  loop ;
\ she goes through exit e into room r of her own accord if its door stood open as she came, else asked to
: go-through ( exit room -- )
    {: e r :}
    e -10e inside-of drop  spot vec@ face-deg f@ tp-facing   \ (just past the opening, as tp-exit puts her)
    40 run-frames  room-id r = 0= if  e -1 -90e door-swing  r 30 wait-room  then
    room-id r = 0= if  e seamless-go drop  r 150 wait-room  then ;
: chase-beyond ( X eX Y eY -- )   \ (she stands in Y, 45 in; he starts in X, 35 in)
    {: x ex y ey :}
    1 #tests +!
    0 chase-kind !
    ey place-her 0= if  s" S4: no floor to put her on"  t-fail  exit  then
    10 run-frames
    x ex 35e put-him 0= if  s" S4: no floor to put him on"  t-fail  exit  then
    start-chase
    1800 true watch  true judge ;
: chase-leaves ( X eX Y eY -- )   \ (both in X, she by the doorway; she leaves through it as he comes)
    {: x ex y ey :}
    1 #tests +!
    1 chase-kind !  ey x go-through  3 run-frames     \ (played: X)
    ex 12e find-spot 0= if  s" S4: no floor to put her on"  t-fail  exit  then   \ (not the exit's own area: ST_019's hole is offered there, and the stalkers stay)
    spot vec@ face-deg f@ tp-facing  10 run-frames
    x ex 60e put-him 0= if  s" S4: no floor to put him on"  t-fail  exit  then
    start-chase  6 run-frames
    ex seamless-go drop  4 run-frames
    ey place-her drop   \ (she runs on into the room, well past his reach)
    1800 true watch  true judge ;
: chase-nodoor ( X eX Y eY -- )   \ (the same room, no doorway between them)
    {: x ex y ey :}
    1 #tests +!
    2 chase-kind !
    ey place-her 0= if  s" S4: no floor to put her on"  t-fail  exit  then
    10 run-frames
    y ey 6e put-him 0= if  s" S4: no floor to put him on"  t-fail  exit  then
    start-chase
    1800 false watch  false judge ;
: chase-seeds ( -- )  pair-i @ 7919 * 13 + common:seed !  1 pair-i +! ;
\ (X exit eX) beside (Y exit eY), the played room being Y: n chases, half of each kind, then three
\ with no door
: chases ( X eX Y eY n -- )
    {: x ex y ey n :}
    n 0 ?do
        chase-seeds
        i 1 and if  x ex y ey chase-leaves  else  x ex y ey chase-beyond  then
        room-id y = 0= if  s" S4: the played room is not Y after a chase"  t-fail  then
    loop
    3 0 do  chase-seeds  x ex y ey chase-nodoor  loop ;

\ rooms P and Q, their exits eP and eQ, the doors open, Q played, a stalker in P
: setup-pair ( P eP Q eQ -- )
    {: p ep q eq :}
    free-play  true blind
    p room!  20 run-frames
    s" fiona" actor-named body-tri debug:debilitas-tri  3 run-frames
    ep q go-through  40 run-frames
    eq -1 -90e door-swing  2 run-frames
    room-id q = 0= if  s" S4: the handover into the second room did not happen"  t-fail  then ;
\ from the played room `cur` by its exit `ecur` into `new`, whose exit `enew` is opened
: swap-to ( cur ecur new enew -- )
    {: cur ecur new enew :}
    ecur new go-through  3 run-frames
    enew -1 -90e door-swing  2 run-frames
    room-id new = 0= if  s" S4: the handover back did not happen"  t-fail  then ;
: doorway ( P eP Q eQ n -- )   \ both ways, n chases each
    {: p ep q eq n :}
    ." he from the room " p . ." to her in " q . cr
    p ep q eq setup-pair
    p ep q eq n chases
    ." and back, he from " q . ." to her in " p . cr
    q eq p ep swap-to
    q eq p ep n chases ;

: smoke ( -- )
    castle-1f-15 2 castle-1f-16 0 2 doorway
    castle-1f-15 0 castle-1f-17 1 2 doorway ;
testing the seamless layer is on, so the chases below are counted
T{ seamless-on? -> -1 }T
testing chases through the seam doorways of ST_019 with ST_01A and ST_01B
smoke
full-suite
: twenty ( -- )
    castle-1f-15 2 castle-1f-16 0 20 doorway
    castle-1f-15 0 castle-1f-17 1 20 doorway ;
twenty
test-summary