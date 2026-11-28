/* Seamless room loading: a doorway whose two rooms are drawn together and walked through with no
 * fade, no door and no jump (the VR option "Room loading: Seamless (test)").
 *
 * PROPS/seamless.txt names the doorways, one a line: `<room> <exit> <room> <exit>` with the rooms'
 * PAC base names ("ST_001 2 ST_002 2"). Both rooms must be in PROPS/room_layout.txt (and not a
 * `check` line). The pair is the base rooms'; a story version of either (variant-of) uses the same
 * pair because the layout puts it in the base's place.
 *
 * The played room is the room the engine holds (room.c). In Seamless mode, while it is part of a
 * pair, the other room is loaded draw-only into a second Room and drawn with the current room's
 * view-projection times T(other -> current). Crossing the doorway's line (the exit's spots and
 * its event area/gate, or its door) hands the played room over to the other: the normal
 * `go-through` runs (leaving-room, the load, arrived, entered-room), but Fiona and a nearby Hewie
 * are put where they were in the old room's space converted by T(from -> to), so nothing jumps.
 * Original mode does none of it: the old walk-out and its fade are today's.
 *
 * Everything is in each room's own coordinates; only the layout's placement is added on top. */
#ifndef ROOMSEAMLESS_H
#define ROOMSEAMLESS_H

#include "../hactor/hactor.h"

#include "room.h"

#include <stdint.h>

struct Engine;

/* a new game (bind_engine_reset): forget the handover in progress and let the neighbour go. The
 * layout and the pairs are files, read once and kept. */
void roomseamless_reset(void);
/* S4: a player handover queued while a handler was delivering is delivered at the start of the
 * next tick, before any actor's frame (so the room changes between frames, never inside one). */
void roomseamless_pre_frame(struct Engine *e);
/* one game tick, after the actors' frame (their moves and messages delivered): keep the
 * neighbour in step with the played room, and hand over when Fiona is through the doorway. */
void roomseamless_tick(struct Engine *e);
/* the `room` word's load: time a seamless handover's load (and take her exact place just before
 * it). Called by forth/bind_engine.c's p_room. */
void roomseamless_load_begin(int id);
void roomseamless_load_end(void);
/* 1 if `exit` of the played room is a seamless doorway now: the scripts' old way out (kit.fs
 * exit-out: take-exit, the walk-out and its fade) is suppressed for it. */
int roomseamless_exit(int exit);
/* `seamless-go ( exit -- ok? )`: begin the handover by that exit, if it is the played room's
 * seamless one. The go-through itself is held for the tick's crossing point (after every body's
 * crossing), then delivered there; 1 if the handover was begun. */
int roomseamless_go(int exit);
/* the arrival's place, from the old room's captured place by T(from -> to): 1 and x y z yaw when
 * this arrival is the seamless one (once). fiona.fs's on arrived uses it instead of arrive. */
int roomseamless_take_arrival(Vec3 *at, float *yaw);
/* 1 while a seamless handover's arrival is the one just made (until that tick ends): the story's
 * own arrival placement (kit.fs way-in -> at-exit) must not put her at the exit spot again. */
int roomseamless_arrived(void);
/* whether actor `id`'s body was within 40 units of Fiona before the load; if so it is put at the
 * converted place (its room and triangle too) and this is 1, once. hewie.fs's on arrived uses it
 * instead of his off-screen arrival. */
int roomseamless_hewie_here(int id);
/* the neighbour's moving batches for this eye, its eye converted into its space: 1 if it has
 * one. Draw the eye's layers after the played room's (main.c draw_scene/draw_layer). */
int roomseamless_view_begin(struct Engine *e, Vec3 eye, Vec3 forward);
/* The portals: a neighbour seen through each seam's opening (main.c draw_scene does the drawing
 * with render_portal_*; this says where and how). Per eye: `vp` the eye's view-projection, `eye`
 * its place in the played room. mode 1: the eye is on the played room's side - the opening's quad
 * (`mark`, a little beyond the plane; `plane`, on it) is a window the neighbour is drawn into,
 * clipped at the plane (clip_b); mode 2: the eye is past the plane (a head through the doorway) -
 * the played room's own draws are clipped to its side (clip_a) and the neighbour drawn whole,
 * clipped to its own. Planes are in clip space (dot(plane, gl_Position) >= 0 is kept). The
 * neighbour is drawn with vp x t_ba, in renderer layer 1 and `see_layer`. */
typedef struct SeamPortal {
    int mode;                 /* 0: no portal now */
    Vec3 mark[4], plane[4];   /* quad corners 0 1 2 3: top left, top right, bottom left, bottom right */
    float clip_b[4], clip_a[4];
    Mat4 t_ba;
    Room *room;
    int skip_door, see_layer, tint;
} SeamPortal;
/* the played room's portals for this eye (up to max, one a seam whose neighbour is loaded and
 * whose door is not shut): how many */
#define SEAM_PORTALS_MAX 8
int roomseamless_portals(struct Engine *e, const Mat4 *vp, Vec3 eye, SeamPortal *out, int max);
/* The fog, tint and bloom across a doorway: look (the played room's, in and out) is blended with the
 * neighbour's by the eye's distance from the plane - half and half on it, the same on both sides, so a
 * handover does not show. 1 if it was changed (the caller puts the original back after the post pass). */
int roomseamless_look(struct Engine *e, Vec3 eye, RoomLook *look);
/* The room the handover is for, if it is already loaded beside the played one: it is swapped in as
 * the played room (room_promote finishes it) and the room just left stays beside it as the scripts
 * left it. Called by the `room` word in the tick of the crossing; 1 if swapped (no load needed). */
int roomseamless_swap_in(Room *played, int id);
/* the debug outline of the opening (seam-outline), drawn near the end of the picture */
void roomseamless_outline(struct Engine *e, const Mat4 *vp);
/* the debug words: what is SEAM_DBG_*, on or off */
enum { SEAM_DBG_PORTAL, SEAM_DBG_OUTLINE, SEAM_DBG_TINT, SEAM_DBG_LOG };
void roomseamless_debug(int what, int on);
/* one game tick's time in ms (main.c), for the log: the slow ones */
void roomseamless_note_tick(long tick, double ms);
/* seam-info's text: the played room's seam, T, the gate, the neighbour, Fiona's distance */
void roomseamless_info(char *buf, size_t n);
/* 1: this draw is one of the pair's gateway void boxes (the black cube shells the original uses
 * to hide what is beyond the doorway). Seamless mode does not draw them; room.c asks for every
 * solid room draw. Original mode always answers 0. */
int roomseamless_hide_draw(const Room *r, const MeshDraw *d);

/* ---- the room's state, kept across a seamless handover (N1..N3) ---- */

/* Store what a room was left as: its visibility groups (a broken vase's parts, the gate's own),
 * its doors' swings and shown bits, and each placed object's shown flag, pose, animation frame,
 * morph and the words its scripts wrote. Called as the played room is left and as a draw-only
 * room is freed; no room script runs. */
void roomseamless_room_state_save(const Room *r);
/* Put that state back into a room just loaded as a neighbour (matched by object name). A room
 * this session has not been in is left at its asset defaults, and the caller is told so in the
 * log; facts are not guessed from the room script. */
void roomseamless_room_state_restore(Room *r);
/* The neighbour Room with this id, if it is loaded beside the played room; NULL otherwise. */
Room *roomseamless_room(int id);
/* 1 if `id` is one of the rooms drawn beside the played room now. */
int roomseamless_is_neighbour(int id);

/* ---- followers and the live set (N4, N5) ---- */

/* Mark the actor being run (`hactor_self`) as a follower of the handover now in progress: his
 * path to the doorway is taken in the played room's nav before it is swapped, and after it he is
 * moved along it and drawn beside the played room. Called by scripts/stalker/travel.fs and
 * scripts/hewie.fs from their leaving-room handlers while `seam-handover?` is true. 1 if marked. */
int roomseamless_follow_mark(void);
/* 1 while actor `id` is a follower: its scripts' tick must not run its own frame (the seam code
 * moves it). `seam-follower?` asks for the actor being run. */
int roomseamless_following(int id);
#define SEAM_FOLLOW_SLOTS 4
/* follower slot `i` (0..3): the drawn Actor index it moves, and the room it is coming from; -1
 * when the slot is free. main.c draws it in that room's portal pass. */
int roomseamless_follower_actor(int i, int *room);
/* 1 while the handover is in progress (a script's leaving-room runs inside it): the scripts use
 * it to tell a seamless crossing from an ordinary room change. */
int roomseamless_handover(void);
/* the drawn Actor of a hactor: the model its behaviour last loaded for it (bound by
 * `figure-model!`), else by its name's model; -1 if it is not one the live set knows */
int roomseamless_actor_model(int id);
/* S1: the drawn model a hactor's own `model` field holds (-1: none). The behaviours that load a
 * model say so (`figure-model!`, bind_engine.c), so a scene's figure - `cast3`, not one of the
 * seven named characters the name table knows - is found like any other: its owner room, the
 * neighbour draw and the figure logs all read it through roomseamless_actor_model. */
void roomseamless_bind_model(int hactor, int model);
int roomseamless_live_room(int room);
/* 1 if `room` is a drawn neighbour (not the played room) */
int roomseamless_room_neighbour(int room);
/* the owner room of a drawn Actor (its body's room), -1 if it has none */
int roomseamless_actor_owner_room(int model);
/* the room of its body if that is a drawn neighbour (it is drawn though the scripts hid it off
 * screen); -1 otherwise */
int roomseamless_actor_room_of_model(int model);
int roomseamless_actor_hidden(int model);
void roomseamless_actor_hide(int id, int on);
/* one frame's draw skip after live: JUMP / OUTSIDE; never moves the actor */
int roomseamless_live_skip(int model);
/* S1 - the figures a drawn neighbour has to draw: every drawn Actor whose owner is `room` and
 * which its own room left shown (`actor_shown`). `models` gets the drawn-Actor indices, up to
 * `max`; the count is the return. Nothing here is moved, ticked or re-owned: the caller draws
 * them with T(owner -> played) (I2); S3's story stalker is ticked by its own behaviour in its
 * owner room, and the other figures are the S2 animation-only ones. What the room has is said
 * once a room in the console - a room never entered has no figure at all (its own room script
 * spawns them, and none is run here). */
int roomseamless_figures(int room, int *models, int max);

/* S1: `room` is a seamless neighbour of the played room by the *layout* - the other side of one of
 * its doorway pairs - whether or not it is in the drawn set just now. A crossing can leave the room
 * just left out of that set for a tick or two (the normal-load fallback, the one-at-a-time
 * neighbour gap), and a figure kept for it must not be hidden by its own room's leave rule in that
 * window. Not adjacent: the room really dropped out, and the hide happens as it always did. 0 when
 * the seamless layer is off (Original mode, --flat, the title). */
int roomseamless_room_adjacent(int room);

/* S1: a figure's room stopped being the played room but is still drawn beside it. cast.fs's own
 * hide on leaving (`pose`: visible while its body's room is the played one) is skipped for exactly
 * that case - the figure keeps the visibility, pose and place it had on the last frame she was in
 * its room - and this says so, once a leave (the script calls it at the edge). When the room really
 * drops out (no longer adjacent) the hide happens as it always did. */
void roomseamless_figure_kept(int model);

/* S1: a figure was placed with a body in a room being played: its body is that room's (its position
 * room-local), so the neighbour draw and its own room's leave rule both find it. Said when the
 * placement gives it a new owner - the line the S1 checkpoint asks for on entry. */
void roomseamless_figure_placed(int model);
/* L0 diagnostics: a named base-game path (gone-from-view, place-at-exit, fiona-left, ...) */
void roomseamless_live_note(const char *what);
/* L2: the loaded live rooms' nav/placed/doors/loot counts */
void roomseamless_live_info(void);
/* L3/S3: enter/leave a live room's context; 0 if not live, nested, or (S3) with no seam
 * transform that puts Fiona's read-only place in that room. */
int roomseamless_live_ctx_enter(int id);
void roomseamless_live_ctx_leave(void);
int roomseamless_live_ctx_active(void);
int roomseamless_live_ctx_played(void);
int roomseamless_live_quiet(void);
/* S3/I5: a point in the context room converted into the played room (for a sound, a particle or
 * anything else expressed in the played room's frame). 1 if converted; 0 outside a context. */
int roomseamless_live_point(Vec3 p, Vec3 *out);
/* S3: the story's stalker's path led out through a door while its owner room is live. It stops
 * on that room's side (the script moves it there); this logs it once a room/exit, and 1 says
 * this was the logged attempt. */
int roomseamless_live_door_stop(int exit);
/* S4: the exact line of a live doorway `exit` in the room being run now - the played room, or the
 * neighbour whose context is active (its owner's side) - for a body's own step through it. 1 and
 * the opening's middle and its outward normal (owner room -> the other room); 0 if `exit` is not
 * a live doorway of that room. The scripts walk the body through this line; the C tick converts
 * it once the step's segment crosses the opening (see live_body_cross_tick). */
int roomseamless_live_door_line(int exit, Vec3 *centre, Vec3 *normal, float *halfwidth);
/* 1 if the seamless layer is on (not Original / --flat / the title), and if two rooms are the
 * sides of a seam pair it can hand over between. The base door placements are skipped only for
 * the latter. */
int roomseamless_on(void);
int roomseamless_seam_between(int from, int to);
/* S4 post-crossing trace: owner, the Fiona place the AI read (and her real place), the distance,
 * its mode, the current path target, and its walk step, one line a frame. */
/* S4: put a body on the triangle its seam crossing gave it: clamp x/z into that triangle and set
 * its floor height there. 1 if it moved. */
int roomseamless_seam_floor(void);
/* S4 legs: the floor triangle a live body's legs are fitted to. Its current triangle while that is
 * valid; while it straddles a live doorway (its own triangle gone) the last owner-side floor it
 * stood on, so the legs stay on the room its feet are still over instead of folding off the mesh.
 * -1: no floor at all. */
int roomseamless_live_leg_tri(void);
/* S4/S5: when a path target is outside the context room (Fiona is through a live doorway), the
 * owner room's path is retargeted to a point four units inside that doorway on the owner's side;
 * 1 and the point updated in place, the doorway's owner-side exit kept for the script. A tri >= 0
 * or no context leaves the target as it is. */
int roomseamless_live_door_target(int tri, Vec3 *v);
/* the owner-side exit the last `live-door-target` retargeted to, or -1 */
int roomseamless_live_door_exit(void);
/* 1 if the doorway the last live plan retargeted to can be walked through now (the plan then ends past\r\n * its plane); 0 if its leaf or gate is shut (the plan ends short of it) */
int roomseamless_live_door_open(void);
/* S4 diagnostics on a crossing: owner, tri, place, the script's goal (room + local point), the
 * doorway fade it is drawn with, its alpha and its own doorway-fade flag. */
void roomseamless_live_trace_cross(const char *event, int goal_room, Vec3 goal, float fade,
                                   float alpha, int fade_flag);
/* S4: the close-range attack inputs, beside a chase that never crossed a door */
int roomseamless_live_seam_open(int target_room);
void roomseamless_live_detection(int room, int ctx, int sight, int hearing, float dist, float angle);
void roomseamless_live_cry(int room, int ctx, float dist, float angle);
void roomseamless_live_hewie_cross(int on);
void roomseamless_live_attack_state(int tri, int here, int in_reach, int fiona_in_reach, int sees,
                                    int same_floor, int hold_off, int stage, int plight,
                                    float dist, float strike, float ground, float angle);
/* S4: a stall at a seam doorway, with where he is, his triangle and the doorway */
void roomseamless_live_stuck(int tri, int exit, Vec3 pos);
int roomseamless_live_stuck_count(void);
void roomseamless_live_stuck_reset(void);
/* the live AI trace: owner, Fiona's read, distances, mode, target, and the walk step */
void roomseamless_live_trace_state(int owner, int read_room, int read_tri, Vec3 read, float ai_dist,
                                   int mode, int goal_room, Vec3 target, int anim,
                                   unsigned long long step, int step_t, int step_kind, int chasing,
                                   int chase_act, int attack, int combo, int want, int path,
                                   int exit);
/* Forth body reads: convert a body into the active live room; never write the real body */
int roomseamless_live_body_proxy(int id, HBody *out);
void roomseamless_live_probe(int id);
/* the epoch of the played room: bumped by every real played-room load/swap (C and Forth use it
 * to say whether a crossing belongs to the room it started in) */
unsigned long roomseamless_room_epoch(void);
/* I5: a real played-room change. `begin` takes the before picture of the actors within two
 * rooms of Fiona (inv: swap ... when=before), `commit` bumps the epoch and prints the header,
 * and the next tick's `swap_after` prints the after picture and what changed. The context leave
 * checks the epoch, so a real swap inside a context wins over the restore. */
void roomseamless_swap_begin(int from, int to, const char *why);
void roomseamless_swap_commit(int to);
void roomseamless_swap_after(void);
/* Convert an actor and its body from its owner room into `to_room` with T, in one step. Fails
 * (0, nothing changed) when the converted point has no triangle on the target nav: the actor must
 * stay in its owner room. Also cuts the leg/cloth/shadow caches. */
int roomseamless_actor_convert(int id, const Mat4 *T, int to_room);
/* Cut the drawn interpolation/caches after an owner or room-role change (the position does not
 * change, only which transform draws it). */
void roomseamless_actor_cut(int model);
/* a noise in the played room reaching the actor being run in a drawn neighbour through its
 * opening; `door` -1 any. 1 if it reaches him. */
int roomseamless_hear(int loud, int room, int door);
/* the actor being run in a drawn neighbour starts through its opening (the N4 follower) */
int roomseamless_live_come(void);
/* its own tick is held from the crossing until `seam-through` has settled it */
int roomseamless_live_hold(int id);
void roomseamless_live_done(void);
/* the actor being run has a body in a drawn neighbour (a second stalker-in must not move him) */
int roomseamless_in_neighbour(void);
void roomseamless_refuse_stalker_in(void);
/* the debug words: SEAM_NB_*. */
enum { SEAM_NB_OBJECTS, SEAM_NB_NPCS, SEAM_NB_AI, SEAM_NB_GHOST, SEAM_NB_TINT, SEAM_NB_LOG };
void roomseamless_neighbour_debug(int what, int on);
int roomseamless_neighbour_debug_on(int what);
/* neighbour-info's text: the live set, the drawn rooms, their contents, last handover and sight */
void roomseamless_neighbour_info(char *buf, size_t n);
/* the neighbour pass's time for this eye (main.c, around portal_room) and one AI tick's */
void roomseamless_note_draw(double ms);
void roomseamless_note_ai(double ms);
/* neighbour-trace / HGA_NEIGHBOUR_TRACE: one line per actor for 30 ticks after a role change */
void roomseamless_trace(int on);
int roomseamless_trace_on(void);
#endif
