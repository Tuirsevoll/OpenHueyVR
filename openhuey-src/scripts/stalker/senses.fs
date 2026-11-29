\ stalker/senses.fs - what a stalker knows of Fiona and Hewie (src/game/pursuer.c: Npc_Senses,
\ Npc_WhoAround, Npc_SeesChar, NPC_FionaInReach, NPC_HewieInReach, NPC_HearNoise), in the room
\ being played only. Each frame: how far one of them is on foot (Fiona and Hewie in turn), whom
\ he sees or can reach, whether he heard a noise (the acoustics actor tells him).
IN: stalker.senses
USING: engine game-state actors messages common facts flag-names paths vectors doors stalker.state ;

: my-at ( -- v )  self body-at ;
: fiona ( -- id )  fiona-cached @ ;
: hewie ( -- id )  hewie-cached @ ;
: here? ( id -- flag )   \ in the game and in my room
    dup 0< if  drop false exit  then  dup body? 0= if  drop false exit  then  body-room self body-room = ;
: target-live? ( id -- flag )   \ S4: a freed/undrawn room is not a valid target
    dup 0< if  drop false exit  then  dup body? 0= if  drop false exit  then
    body-room room-live? ;
\ walking straight from him to someone over the mask reaches their triangle (one off the floor:
\ never - the walk's -1 is a wall)
: live-read? ( id -- flag )   \ S4: in his owner context she may be in the played room, still a live read
    dup here? if  drop true exit  then
    live-ctx? if  drop true exit  then   \ (the owner context converts both reads)
    seamless-on? self body-room room-live? and
    swap body-room room-live? and ;
: straight? ( id mask -- flag )
    {: who mask :}  who body-tri 0< if  false exit  then
    self body-tri my-at who body-at mask v-walk  who body-tri = ;
\ S4: that body's read, in my owner room's frame, lies through one of its live doorways: a plan to it
\ ends at the opening (stalker/moving.fs `plan`), and over its plane when the way is open. The
\ copy is retargeted, never the body's own read.
create beyond-at /vec allot
: beyond-door? ( id -- flag )
    dup 0< if  drop false exit  then  dup body? 0= if  drop false exit  then
    body-at vec@ beyond-at vec!  -1 beyond-at live-door-target drop  live-door-exit 0>= ;

\ ---- on foot (Npc_DistanceTo): straight there if nothing's in the way, else along a way
\ planned over the floor; -1 no way ----
: foot-dist ( id -- ) ( F: -- d )
    {: who :}  who 0< if  -1e exit  then  who body? 0= if  -1e exit  then
    who live-read? 0= if  -1e exit  then
    who self body-mask straight? if  my-at who body-at vec-dist exit  then
    probe-path self body-tri my-at who body-tri who body-at self body-mask path-plan 0> if
        probe-path my-at path-rest
    else
        \ through a live doorway the plan ends at the opening and the rest is the straight way on;
        \ anything else unreachable stays so (-1: no way - the original's)
        who beyond-door? if  my-at who body-at vec-dist  else  -1e  then
    then ;

\ ---- sight: within his range and half an angle either side of where he looks, and nothing
\ in the way - to its middle, or to one of 9 points round its far side (its radius out, 22.5
\ degrees apart). Walls are the floor's triangles flagged so (more of them while she's hidden) ----
$40080 constant sight-walls   $40088 constant hidden-walls
: sight-mask ( -- mask )  fiona-hidden state-flag? fiona-half-hidden state-flag? or if  hidden-walls  else  sight-walls  then ;
: in-view? ( v -- flag )   \ (Eye_CanSee)
    my-at over vec-dist-xz f0= if  drop false exit  then
    my-at over vec-dist view-range f@ f> if  drop false exit  then
    my-at swap vec-heading view-heading f@ f- angle-wrap fabs view-half f@ f<= ;
create round-pt /vec allot
: round-in-view? ( who F: a r -- flag )   \ (that point round them: round a wall from them, in his sight)
    {: who F: a r :}
    a r round-pt who body-at vec-ahead
    round-pt 0 v-tri-in dup 0< if  drop false exit  then  {: t :}
    who body-tri who body-at round-pt sight-mask v-walk 0<
    self body-tri my-at round-pt sight-mask v-walk t =  and ;
: sees? ( id -- flag )   \ (Npc_SeesChar)
    {: who :}  who here? 0= if  false exit  then
    who body-at in-view? 0= if  false exit  then
    who sight-mask straight? if  true exit  then
    my-at who body-at vec-heading pi f2/ f+  who body-dims fdrop  {: F: a r :}
    9 0 do
        who a r round-in-view? if  true unloop exit  then
        a 22.5e deg>rad f+ to a
    loop  false ;
\ S4: a live follower is in its owner room's context while Fiona is in the played room. Her
\ proxy read is in his room's frame, so the same-room sight can miss her at the opening. An
\ open seam is the base game's "she went through that door": use its actual rooms and opening.
: fiona-real-away? ( -- flag )
    live-ctx? 0= if  false exit  then
    fiona body-room-real played-room <> if  false exit  then
    self body-room-real played-room <> ;
: door-open-to? ( room -- flag )
    {: target | F: | :}
    8 0 do
        room-id i room-exit-leads {: r e :}
        r target = if  e door-open? if  true unloop exit  then  then
    loop
    8 0 do
        target i room-exit-leads {: r2 e2 :}
        r2 room-id = if  e2 door-open? if  true unloop exit  then  then
    loop  false ;
\ seam-between? consumes both rooms, so the room door-open-to? needs is kept beside it.
: live-seam-to? ( room -- flag )
    dup live-seam-open? if
        drop true
    else dup room-live? 0= if
        drop false
    else room-id room-live? 0= if
        drop false
    else
        dup room-id swap seam-between? if
            door-open-to?
        else
            drop false
        then
    then then then ;
: fiona-live-detect? ( -- flag )   \ (S5: idle/patrol notice through the open seam)
    live-detect-on @ 0= if  false exit  then
    stalkers-blind state-flag? if  false exit  then
    base-chase @ own-chase @ or if  false exit  then
    my-mode @ searching =  my-mode @ waiting-about =  or
    fiona-real-away? and ;
: fiona-heard-through-seam? ( -- flag )
    did-hear @ 0= if  false exit  then
    heard-source @ fiona-noise = 0= if  false exit  then
    heard-room @ fiona body-room-real = 0= if  false exit  then
    fiona body-room-real live-seam-to? ;
: fiona-seam-sees? ( -- flag )
    fiona-real-away? 0= if  false exit  then
    fiona-hidden state-flag? if  false exit  then
    fiona body-room-real live-seam-open? 0= if  false exit  then
    fiona body-at in-view? ;
: fiona-seam-open? ( -- flag )
    fiona-real-away? 0= if  false exit  then
    fiona body-room-real live-seam-open? 0<> ;
: fiona-seam-near? ( -- flag )
    fiona-seam-open? 0= if  false exit  then
    d-fiona f@ fdup f0> 0= if  fdrop false exit  then
    20e f< ;
: fiona-seam-sees-s5? ( -- flag )
    fiona-real-away? 0= if  false exit  then
    fiona-hidden state-flag? if  false exit  then
    fiona body-room-real live-seam-to? 0= if  false exit  then
    fiona body-at in-view? ;
: fiona-seam-near-s5? ( -- flag )
    fiona-real-away? 0= if  false exit  then
    fiona body-room-real live-seam-to? 0= if  false exit  then
    d-fiona f@ fdup f0> 0= if  fdrop false exit  then
    40e f< ;

: near-straight? ( id F: d reach -- flag )   \ (within reach on foot, and straight there; not
    f< 0=  noclipped @ or if  drop false exit  then          \ while through blocked floor: +0x2B)
    sight-walls straight? ;
: fiona-in-reach? ( -- flag )   \ NPC_FionaInReach
    her-unseen @ if  false exit  then   \ (camouflaged and still: not there to him)
    fiona sees? if  true exit  then
    fiona-live-detect? if  fiona-seam-sees-s5? if  true exit  then  then
    fiona-live-detect? if  fiona-heard-through-seam? if  true exit  then  then
    fiona-hidden state-flag? if  false exit  then
    d-fiona f@ f0> 0= if  false exit  then
    fiona-live-detect? if  fiona-seam-near-s5? if  true exit  then  then
    fiona  d-fiona f@  fiona-half-hidden state-flag? if  10e  else  20e  then  near-straight? ;
: hewie-in-reach? ( -- flag )   \ NPC_HewieInReach
    hewie sees? if  true exit  then
    hewie-hidden state-flag? if  false exit  then
    d-hewie f@ f0> 0= if  false exit  then
    hewie  d-hewie f@ 20e near-straight? ;

\ ---- each frame, in the room being played (Npc_Senses' sense mode 0: one of them measured a
\ frame, in turn; then Npc_WhoAround) ----
: senses ( -- )
    self body-room room-id <> if
        -1e d-fiona f!  -1e d-hewie f!  0 sees-fiona !  0 sees-hewie !  exit
    then
    seamless-on? self body-room room-live? and if
        fiona foot-dist d-fiona f!
        hewie target-live? if  hewie foot-dist d-hewie f!
        else  -1e d-hewie f!  0 at-dog !  then
    else
        sense-turn @ if  fiona foot-dist d-fiona f!  else  hewie foot-dist d-hewie f!  then
        sense-turn @ 0= sense-turn !
    then
    self body-yaw head-yaw f@ f+ angle-wrap view-heading f!   \ (his head's turn added: Npc_WhoAround; stalker/head.fs)
    fiona here? fiona-real-away? or if  fiona-in-reach?  else  false  then  sees-fiona !
    hewie target-live? if  hewie here? if  hewie-in-reach?  else  false  then  else  false  then  sees-hewie !
    hewie target-live? 0= if  0 hunting-dog !  then ;
\ a noise heard this frame (the acoustics actor: its heard / heard-nothing) - NPC_HearNoise
: hear ( loud room tri source -- )  heard-source !  heard-tri !  heard-room !  heard-loud !  -1 did-hear ! ;
: heard-none ( -- )  0 did-hear ! ;
