\ S6: Hewie follows Fiona through a live seam, and comes when called from the next room.
\ Headless and hidden; the test window never takes focus.
IN: test-hewie-live
USING: stalker-names tester engine game-state actors messages room-names game debug doors paths flag-names facts vectors stalker.moving stalker.travel hewie-names hewie hewie.state hewie.body hewie.moving hewie.states hewie.model hewie.offscreen hewie.commands fiona.state ;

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
    free-mode his-mode !  0 away!  0 his-hide !  1 hewie-live-follow !
    put-exit @ find-spot if  spot-tri put-tri !  dog-place  true  else  false  then
    put-ctx @ if  live-ctx-leave  then  leave-actor ;
: open-at ( room exit -- )
    {: r e :}  r live-ctx-enter if  e -1 -90e door-swing  e -1 door-set-opened drop  live-ctx-leave  then ;
: dog-room ( -- room )  game:hewie body-room ;
: dog-visible? ( -- flag )  [: his-away @ 0=  his-hide @ 0=  and ;] dog-ctx ;
: dog-hidden? ( -- flag )  game:hewie enter his-hide @ 0<> leave-actor ;
: join-dog ( -- )
    -1 hewie-live-on !  1 live-hewie-cross
    game:hewie enter  0 join drop  1 his-model @ cast-as  leave-actor ;
fvariable max-jump  fvariable prev-x  fvariable prev-z  variable prev-room
: snap-dog ( -- )  game:hewie body-pos {: F: x y z :}  x prev-x f!  z prev-z f! ;
create dog-pos /vec allot
: sample-dog ( -- )
    game:hewie body-pos dog-pos vec!
    game:hewie body-room prev-room @ = if
        dog-pos v.x sf@ prev-x f@ f- fdup f*  dog-pos v.z sf@ prev-z f@ f- fdup f*  f+ fsqrt
        fdup max-jump f@ fmax max-jump f!  fdrop
    then
    dog-pos v.x sf@ prev-x f!  dog-pos v.z sf@ prev-z f!
    game:hewie body-room prev-room ! ;
: dog-follow ( p ep q eq -- )
    {: p ep q eq :}
    1 #tests +!
    p ep q eq setup-pair
    q eq p ep swap-to
    0 5e place-her 0= if  s" S6: no floor for Fiona" t-fail  exit  then
    p ep open-at
    join-dog
    p ep 10e put-dog 0= if  s" S6: no floor for Hewie" t-fail  exit  then
    0e max-jump f!  snap-dog  game:hewie body-room prev-room !
    ep q go-through
    1200 0 do
        sample-dog
        dog-room q = if  leave  then
        1 run-frames
    loop
    dog-room q <> if  s" S6: Hewie did not follow through the seam" t-fail  exit  then
    dog-hidden? if  s" S6: Hewie was hidden while his room was live" t-fail  then ;
: dog-call ( p ep q eq -- )
    {: p ep q eq :}
    1 #tests +!
    p ep q eq setup-pair
    eq place-her 0= if  s" S6: no floor for Fiona in Q" t-fail  exit  then
    p ep open-at
    join-dog
    p ep 20e put-dog 0= if  s" S6: no floor for Hewie" t-fail  exit  then
    0e max-jump f!  snap-dog  game:hewie body-room prev-room !
    1200 0 do
        sample-dog
        dog-room q = if  leave  then
        i 0= if  [: come-cmd act-on-command drop ;] dog-ctx
        then
        1 run-frames

    loop

    dog-room q <> if  s" S6: Hewie did not come through the seam" t-fail  exit  then
    dog-hidden? if  s" S6: Hewie hid instead of coming" t-fail  then ;
testing S6: Hewie walks through the ST_019/ST_01A seam behind Fiona
castle-1f-15 2 castle-1f-16 0 dog-follow
testing S6: Hewie walks through the ST_019/ST_01B seam behind Fiona
castle-1f-15 0 castle-1f-17 1 dog-follow
testing S6: Hewie comes through the ST_019/ST_01A seam when called from ST_019
castle-1f-15 2 castle-1f-16 0 dog-call
test-summary
