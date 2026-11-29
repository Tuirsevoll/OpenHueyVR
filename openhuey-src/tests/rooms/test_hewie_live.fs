\ S6: Hewie follows Fiona through a live seam, and comes when called from the next room.
\ Headless and hidden; the test window never takes focus.
IN: test-hewie-live
USING: stalker-names tester engine game-state actors messages room-names game debug doors paths flag-names facts vectors stalker.moving stalker.travel hewie-names hewie hewie.state hewie.body hewie.moving hewie.states hewie.model hewie.anims hewie.offscreen hewie.commands fiona.state fiona.commands ;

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
: go-through ( exit room -- )
    {: e r :}
    e -10e inside-of drop  spot vec@ face-deg f@ tp-facing
    40 run-frames  room-id r = 0= if  e -1 -90e door-swing  r 30 run-frames  then
    room-id r = 0= if  e seamless-go drop  r 150 run-frames  then ;
: setup-pair ( p ep q eq -- )
    {: p ep q eq :}
    free-play
    p room!  20 run-frames
    s" fiona" actor-named body-tri debug:debilitas-tri  3 run-frames
    ep q go-through  40 run-frames
    eq -1 -90e door-swing  2 run-frames ;
: swap-to ( cur ecur new enew -- )
    {: cur ecur new enew :}
    ecur new go-through  3 run-frames
    enew -1 -90e door-swing  2 run-frames ;
: dog-ctx ( xt -- )   \ (as Hewie, in his owner room's context when it is not played)
    game:hewie enter
    my-room room-id = if  execute
    else  my-room live-ctx-enter if  execute  live-ctx-leave  else  drop  then  then
    leave-actor ;
variable put-room  variable put-exit  variable put-tri  variable put-ctx
: dog-place ( -- )
    put-room @ put-tri @ spot vec@ body-place  face-deg f@ deg>rad body-turn ;
: put-dog ( room exit F: d -- ok? )
    put-exit !  put-room !  put-room @ room-id = 0= put-ctx !
    game:hewie enter
    put-ctx @ if  put-room @ live-ctx-enter 0= if  fdrop leave-actor false exit  then  then
    \ (quiet, and not already following: Fiona leaving is what must start the walk)
    free-mode his-mode !  0 away!  0 his-hide !  0 hewie-live-follow !  0 his-pending !  0 his-cmd !
    ['] noop his-act !  stand-anim play
    put-exit @ find-spot if  spot-tri put-tri !  dog-place  true  else  false  then
    put-ctx @ if  live-ctx-leave  then  leave-actor ;
: open-at ( room exit -- )
    {: r e :}  r live-ctx-enter if  e -1 -90e door-swing  e -1 door-set-opened drop  live-ctx-leave  then ;
: dog-room ( -- room )  game:hewie body-room ;
: dog-visible? ( -- flag )  [: his-away @ 0=  his-hide @ 0=  and ;] dog-ctx ;
: dog-hidden? ( -- flag )  game:hewie enter his-hide @ 0<> leave-actor ;
: join-dog ( -- )
    \ (no hewie-live-on and no live-hewie-cross: a normal join must walk the seam by itself)
    game:hewie enter  0 join drop  1 his-model @ cast-as  leave-actor ;
\ ---- one frame at a time, once he is in the house ----
variable stopped  variable from-room  variable from-exit  variable prev-room
fvariable prev-x  fvariable prev-y  fvariable prev-z  fvariable was-depth
create dog-pos /vec allot  create her-pos /vec allot
: bail ( addr len -- )  stopped @ if  2drop exit  then  -1 stopped !  t-fail ;
: line-depth ( e -- ) ( F: -- d )   \ signed distance past the owner-room opening (inside is negative)
    e live-door-line 0= if  fdrop fdrop fdrop fdrop fdrop fdrop  1000e exit  then
    {: F: cx cy cz nx nz half :}
    game:hewie body-pos {: F: x y z :}
    x cx f- nx f*  z cz f- nz f* f+ ;
: plane-depth ( -- ) ( F: -- d )
    game:hewie body-room {: r :}
    r room-id = if  from-exit @ line-depth exit  then
    r live-ctx-enter if  from-exit @ line-depth  live-ctx-leave  else  1000e  then ;
: come-in-anim? ( -- flag )   \ the base entrance: through-act, or come-in's trot then dash
    [: his-action @ through-act =
       his-action @ dash-act =  anim@ trot-anim =  and  or ;] dog-ctx ;
: shown-live? ( -- flag )
    [: his-away @ 0=  his-hide @ 0=  and  him-model act.visible l@ 0<>  and ;] dog-ctx ;
: gesture-anim? ( id -- flag )
    dup $C00 =  over $C02 = or  over $C03 = or  over $C04 = or  swap $C06 = or ;
: her-motion ( -- id )  fiona enter  her-model @ motion@  leave-actor ;
: snap-dog ( -- )
    game:hewie body-pos {: F: x y z :}  x prev-x f!  y prev-y f!  z prev-z f!
    game:hewie body-room prev-room !  plane-depth was-depth f! ;
: sample-dog ( -- )
    stopped @ if  exit  then
    game:hewie body-pos dog-pos vec!
    game:hewie body-room prev-room @ = if
        dog-pos v.x sf@ prev-x f@ f- fdup f*
        dog-pos v.y sf@ prev-y f@ f- fdup f* f+
        dog-pos v.z sf@ prev-z f@ f- fdup f* f+  fsqrt
        3e f> if  s" S6: Hewie jumped more than 3 units in one frame" bail  then
    else
        \ owner changed: the previous frame must already have been at the doorway plane
        prev-room @ from-room @ = if
            was-depth f@ -8e f< if  s" S6: his owner changed before his body reached the doorway" bail  then
            was-depth f@ 100e f> if  s" S6: his owner changed with no seam line to measure" bail  then
        then
    then
    come-in-anim? if  s" S6: the come-in walk played for a seam crossing" bail  then
    game:hewie body-room room-live? if
        shown-live? 0= if  s" S6: Hewie was hidden while his room was live" bail  then
        game:hewie body-tri 0< if  s" S6: his triangle was cleared while his room was live" bail  then
    then
    her-motion gesture-anim? if  s" S6: the voice path played a gesture" bail  then
    dog-pos v.x sf@ prev-x f!  dog-pos v.y sf@ prev-y f!  dog-pos v.z sf@ prev-z f!
    game:hewie body-room prev-room !  plane-depth was-depth f! ;
: step ( -- )  sample-dog  1 run-frames  sample-dog ;
: steps ( n -- )  0 ?do  stopped @ if  unloop exit  then  step  loop ;
\ Fiona to just past exit e, sampled every frame so a pop during the handover is seen
: approach ( exit room -- )
    {: e r :}
    e -10e inside-of drop  spot vec@ face-deg f@ tp-facing
    80 steps
    room-id r = if  exit  then
    e -1 -90e door-swing
    40 steps
    room-id r = if  exit  then
    e seamless-go drop
    80 steps ;
: arm-watch ( room exit -- )  from-exit !  from-room !  0 stopped !  snap-dog ;
: near-her? ( -- flag )
    game:hewie body-room game:fiona body-room <> if  false exit  then
    game:hewie body-pos dog-pos vec!  game:fiona body-pos her-pos vec!
    dog-pos her-pos vec-dist 30e f< ;
\ both in P, she crosses into Q. `back` is how far inside P's doorway he starts (8 close, 50 = 5 m).
: dog-follow ( p ep q eq -- ) ( F: back -- )
    {: p ep q eq F: back :}
    1 #tests +!
    p ep q eq setup-pair
    q eq p ep swap-to
    ep place-her 0= if  s" S6: no floor for Fiona" t-fail  exit  then
    p ep open-at  q eq open-at
    join-dog
    p ep back put-dog 0= if  s" S6: no floor for Hewie" t-fail  exit  then
    p ep arm-watch
    ep q approach
    1500 0 do
        stopped @ if  leave  then
        dog-room q = if  leave  then
        step
    loop
    stopped @ if  exit  then
    dog-room q <> if  s" S6: Hewie did not follow through the seam" t-fail  then ;
\ she stands in Q. He is 5 m inside P. The voice phrase (no gesture) calls him through.
: dog-call ( p ep q eq -- )
    {: p ep q eq :}
    1 #tests +!
    p ep q eq setup-pair
    eq place-her 0= if  s" S6: no floor for Fiona in Q" t-fail  exit  then
    p ep open-at  q eq open-at
    join-dog
    p ep 50e put-dog 0= if  s" S6: no floor for Hewie" t-fail  exit  then
    p ep arm-watch
    hewie-commandable state-flag-set
    fiona enter  voice-come spoken-order  leave-actor
    1800 0 do
        stopped @ if  leave  then
        near-her? if  leave  then
        step
    loop
    stopped @ if  exit  then
    near-her? 0= if  s" S6: Hewie did not reach her when called" t-fail  then ;
\ ST_019 exit 2 <-> ST_01A exit 0, and ST_019 exit 0 <-> ST_01B exit 1. 8 is beside her, 50 is 5 m.
testing S6: Hewie close, Fiona crosses ST_019 into ST_01A
castle-1f-15 2 castle-1f-16 0  8e dog-follow
testing S6: Hewie 5 m back, Fiona crosses ST_019 into ST_01A
castle-1f-15 2 castle-1f-16 0  50e dog-follow
testing S6: Hewie close, Fiona crosses ST_01A into ST_019
castle-1f-16 0 castle-1f-15 2  8e dog-follow
testing S6: Hewie 5 m back, Fiona crosses ST_01A into ST_019
castle-1f-16 0 castle-1f-15 2  50e dog-follow
testing S6: Hewie close, Fiona crosses ST_019 into ST_01B
castle-1f-15 0 castle-1f-17 1  8e dog-follow
testing S6: Hewie 5 m back, Fiona crosses ST_019 into ST_01B
castle-1f-15 0 castle-1f-17 1  50e dog-follow
testing S6: Hewie close, Fiona crosses ST_01B into ST_019
castle-1f-17 1 castle-1f-15 0  8e dog-follow
testing S6: Hewie 5 m back, Fiona crosses ST_01B into ST_019
castle-1f-17 1 castle-1f-15 0  50e dog-follow
testing S6: Hewie comes from ST_01A when called by voice from ST_019
castle-1f-16 0 castle-1f-15 2 dog-call
testing S6: Hewie comes from ST_01B when called by voice from ST_019
castle-1f-17 1 castle-1f-15 0 dog-call
test-summary
