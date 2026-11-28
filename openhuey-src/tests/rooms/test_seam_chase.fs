\ S4: a chase that crosses a seam doorway while Fiona is ahead of him in a live neighbour must
\ get back to the chase, not stay in the follow/search step. This is the case seen in the
\ desktop trace: he is in ST_01A's neighbour context, Fiona is in ST_019 beyond the open
\ doorway, he is over 40 away, and a later attack must be offered without a hit.
\ Headless and hidden: the test window never takes focus.
\   build/openhuey-src/openhuey --test openhuey-src/tests/rooms/test_seam_chase.fs
IN: test-seam-chase
USING: stalker-names tester engine game-state actors messages room-names game debug doors paths flag-names facts vectors stalker stalker.state stalker.anims stalker.moving stalker.travel stalker.search stalker.senses stalker.chase stalker.attack stalker.pursue stalker.names fiona.state hewie.state ;
0 hewie-live-on !

: his ( xt -- x )  game:debilitas enter  execute  leave-actor ;
: ctx-run ( xt -- )   \ (as him, in his own room's context when it is not the one played)
    game:debilitas enter
    my-room room-id = if  execute
    else  my-room live-ctx-enter if  execute  live-ctx-leave  else  drop  then  then
    leave-actor ;

\ ---- placing them: the same helpers as test_live_chase ----
fvariable face-deg  fvariable lat
create spot /vec allot
: inside-of ( exit F: d -- ok? )
    {: e F: d :}
    e live-door-line 0= if  fdrop fdrop fdrop fdrop fdrop fdrop  false exit  then
    {: F: cx cy cz nx nz half :}
    cx nx d f* f-  nz lat f@ f* f-  cy  cz nz d f* f-  nx lat f@ f* f+  spot vec!
    nx nz fatan2 pi f/ 180e f* face-deg f!  true ;
$2C020068 constant his-floor
: spot-tri ( -- tri | -1 )
    spot vec@ nav-tri dup 0< if  exit  then
    dup nav-flags his-floor and if  drop -1  then ;
create tries  0 , -5 , 5 , -10 , 10 , -15 , 15 , -20 , 20 , -25 , -30 , -35 , -40 , -45 , -50 , -55 ,
: find-spot ( exit F: d -- ok? )
    {: e F: d :}
    5 0 do
        i 1+ 2/ s>f 8e f*  i 1 and if  fnegate  then  lat f!
        16 0 do
            e  d  i cells tries + @ s>f  f+  inside-of if
                spot-tri 0< 0= if  true unloop unloop exit  then
            then
        loop
    loop  false ;
: place-her ( exit -- ok? )
    45e find-spot if  spot vec@ face-deg f@ tp-facing  true  else  false  then ;
variable put-room  variable put-exit  variable put-tri
: fresh-chase ( -- )
    0 in-attack !  -1 combo !  0 took !  0 hold-off !  0 plan-stale !  0 crossing !
    0 out-going !  -1 making-for !  no-search search-phase !  0 stuck-t !  0 sent !  0 freeze-t !
    my-path path-clear ;
: placed-him ( -- )
    fresh-chase  put-room @ put-tri @ spot vec@ body-place  face-deg f@ deg>rad body-turn ;
variable put-ctx
: put-him ( room exit F: d -- ok? )
    put-exit !  put-room !
    put-room @ room-id = 0= put-ctx !
    put-ctx @ if  put-room @ live-ctx-enter 0= if  fdrop false exit  then  then
    stalkers-stay state-flag-clear
    put-exit @ find-spot if  spot-tri put-tri !  ['] placed-him his  true  else  false  then
    put-ctx @ if  live-ctx-leave  then ;
: start-chase ( -- )  [: after-her mode!  chase-start ;] ctx-run ;

\ ---- the two rooms: P is ST_019, its exit 2 leads to Q (ST_01A, exit 0) ----
: go-through ( exit room -- )
    {: e r :}
    e -10e inside-of drop  spot vec@ face-deg f@ tp-facing
    40 run-frames  room-id r = 0= if  e -1 -90e door-swing  r 30 run-frames  then
    room-id r = 0= if  e seamless-go drop  r 150 run-frames  then ;
: setup-pair-at ( p ep q eq -- )
    {: p ep q eq :}
    0 hewie-live-on !  0 live-hewie-cross
    p room!  20 run-frames
    s" fiona" actor-named body-tri debug:debilitas-tri  3 run-frames
    0 hewie-live-on !  0 live-hewie-cross
    ep q go-through  40 run-frames
    eq -1 -90e door-swing  2 run-frames ;
: setup-pair ( -- )
    castle-1f-15 2 castle-1f-16 0 setup-pair-at ;

\ ---- the reproduction ----
variable attack-picked
: watch-attack ( frames -- )
    {: n :}  n 0 do
        [: in-attack @ 0<> combo @ 0< 0= or if  -1 attack-picked !  then ;] ctx-run
        1 run-frames
    loop ;
: seam-chase ( -- )
    1 #tests +!
    free-play  stalkers-blind state-flag-set
    setup-pair
    \ Fiona crosses first: she is in P (the played room), he is left in Q, its live
    \ neighbour. Then he is put well back from the doorway, still in Q, with Fiona 45 in on
    \ the far side - the desktop trace's 40+ gap while he is in the neighbour context.
    0 castle-1f-15 go-through
    2 45e place-her 0= if  s" S4: no floor for Fiona beyond the doorway" t-fail  exit  then
    castle-1f-16 0 100e put-him 0= if  s" S4: no floor for him back from the doorway" t-fail  exit  then
    start-chase
    [: 2 taunt-2-act gesture-as ;] ctx-run   \ (the desktop trace's chase action 24)
    [:
        senses  modes
        ." seam chase: ctx=" live-ctx? . ." real-body=" self body-room-real .
        ." fiona-real=" fiona body-room-real . ." away=" fiona-real-away? .
        ." seam-open=" fiona body-room-real live-seam-open? . ." in-view=" fiona body-at in-view? .
        ." sees=" sees-fiona @ . ." chase=" chasing? . ." d=" d-fiona f@ f. ." mode=" my-mode @ . cr

        live-ctx? 0= if  s" S4: the sight reproduction left his neighbour context" t-fail  then
        fiona-real-away? 0= if  s" S4: Fiona did not cross out of his room" t-fail  then
        sees-fiona @ 0= if  s" S4: Fiona beyond the open doorway was not seen" t-fail  then
        chasing? 0= if  s" S4: the follow step did not return to the chase" t-fail  then
    ;] ctx-run
    \ two more crossings with no hit: P -> Q, then Q -> P
    2 castle-1f-16 go-through
    0 castle-1f-15 go-through

    0 attack-picked !
    1800 watch-attack

    [:
        ." seam chase result: real-body=" self body-room-real . ." fiona-real=" fiona body-room-real .

        ." d=" d-fiona f@ f. ." sees=" sees-fiona @ . ." mode=" my-mode @ .
        ." chasing=" chasing? . ." attack-picked=" attack-picked @ . cr
    ;] ctx-run
    attack-picked @ 0= if  s" S4: no attack was picked after the crossings" t-fail  then ;

fvariable max-jump  fvariable prev-x  fvariable prev-z  variable prev-room
: snap-pos ( -- )  game:debilitas body-pos {: F: x y z :}  x prev-x f!  z prev-z f! ;
: sample-jump ( -- )
    game:debilitas body-room prev-room @ <> if  snap-pos  prev-room !  exit  then
    game:debilitas body-pos {: F: x y z :}
    x prev-x f@ f- fdup f*  z prev-z f@ f- fdup f*  f+ fsqrt
    max-jump f@ fmax max-jump f!
    x prev-x f!  z prev-z f! ;
: s5-detect ( p ep q eq -- )
    {: p ep q eq :}
    1 #tests +!
    free-play
    0 hewie-live-on !
    p ep q eq setup-pair-at
    0 hewie-live-on !  0 live-hewie-cross
    p live-ctx-enter if  ep -1 -90e door-swing  ep -1 door-set-opened drop  live-ctx-leave  then
    eq 5e place-her 0= if  s" S5: no floor for Fiona" t-fail  exit  then
    p ep 5e put-him 0= if  s" S5: no floor for him" t-fail  exit  then
    [: -1 live-detect-on !  0 noticed !  0 cries !
       stalkers-blind state-flag-clear
       waiting-about mode!  ['] walking step! ;] ctx-run


    0e max-jump f!
    snap-pos  game:debilitas body-room prev-room !
    900 0 do
        sample-jump
        game:debilitas body-room q = if  leave  then
        1 run-frames
    loop
    game:debilitas body-room q <> if  s" S5: he never crossed after detection" t-fail  exit  then
    120 0 do
        [: chasing? ;] ctx-run if  leave  then
        1 run-frames
    loop
    [: chasing? 0= if  s" S5: detection did not start the chase" t-fail  then ;] ctx-run
    [: cries @ 1 <> if  s" S5: the noticed cry did not play exactly once" t-fail  then ;] ctx-run
    max-jump f@ 3e f> if  s" S5: a position jump over 3 units" t-fail  then ;

: same-room-recover ( -- )
    1 #tests +!
    free-play  stalkers-blind state-flag-set
    setup-pair
    0 castle-1f-15 go-through
    2 20e place-her 0= if  s" S4: no floor for her in the same room" t-fail  exit  then
    castle-1f-15 2 10e put-him 0= if  s" S4: no floor for him in the same room" t-fail  exit  then
    start-chase
    \ the desktop trace's state: the follow step, searching mode, a stale crossing flag
    [: 0 base-chase !  0 own-chase !  7 lead-alarm !  searching mode!  0 in-attack !  -1 crossing ! ;] ctx-run
    [:
        senses  modes



        chasing? 0= if  s" S4: the same-room follow step did not call chase-begin" t-fail  then
    ;] ctx-run
    0 attack-picked !
    60 watch-attack
    attack-picked @ 0= if  s" S4: no attack was picked within 60 frames in the same room" t-fail  then ;
testing S4: a stale crossing flag cannot freeze the follow step
same-room-recover

testing S4: a chase survives Fiona crossing a live seam doorway ahead of him
seam-chase
testing S5: detection through the open seam starts a foot chase
castle-1f-15 2 castle-1f-16 0 s5-detect
castle-1f-16 0 castle-1f-15 2 s5-detect
castle-1f-15 0 castle-1f-17 1 s5-detect
: s5-four ( -- )
    1 #tests +!
    castle-1f-15 2 castle-1f-16 0 s5-detect
    0 hewie-live-on !  0 live-hewie-cross
    4 0 do
        room-id castle-1f-16 = if  0 castle-1f-15 go-through  else  2 castle-1f-16 go-through  then
    loop
    [: cries @ 1 <> if  s" S5: the cry replayed across a four-door chase" t-fail  then ;] ctx-run ;
testing S5: one cry across a four-door chase
s5-four

test-summary
