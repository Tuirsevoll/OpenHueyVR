/* Physical collectibles. A sparkle (or a vase's sparkle, once the vase breaks) gets the item's
 * mesh. Grip holds it; letting go runs the room's pickup. The action button is unchanged. */
#ifndef LOOT_H
#define LOOT_H

#include "../core/mathx.h"
#include "room.h"

struct Forth;

void loot_reset(void);
/* the place's effect k at this point (the sparkle's). No second copy if one is already there. */
void loot_sparkle(int fx, float x, float y, float z);
/* the same item, at a point the sparkle moved to (a key falling off a ladder). */
void loot_at(int item, float x, float y, float z);
void loot_move(int item, float x, float y, float z);
/* the garden key's own part, and the bisque doll's placed model. */
void loot_part(int item, int fact, int fx, int part);
void loot_doll(int item, int fact, int fx);
/* the room's pickup word, remembered on the prop just made or the one she is standing at. */
void loot_script(void *xt);
void loot_offer(struct Forth *f, void *xt);

int loot_spark_pop(int *fx);
int loot_waiting(void);
int loot_take(int *item, int *fact, int *fx, int *mode, void **xt);
void loot_idle(void);
int loot_fact(void); /* the prop the script just ran for; -2 already settled, -1 none */
void loot_consume(void);
/* back on its sparkle. 1: light the sparkle again (fx, and x y z). */
int loot_keep(float *x, float *y, float *z, int *fx);
void loot_got(int item);
/* room parts that are picked up with the action button (no sparkle of their own). */
void loot_maintain(void);
/* an equipped item, in the hand (`side` 0 the left, 1 the right): its model, or the thrown sprite
 * when that is its art. */
void loot_draw_held(int item, int side, const Mat4 *world, const Mat4 *view_proj);
/* the item's own model lying at a point (a treat on the floor: the rest draw's upright placement,
 * its floor side on the point). 1 when it drew; its model must be preloaded (loot_preload_held). */
int loot_item_rest_draw(int item, Vec3 at, const Mat4 *view_proj);
/* 1 when the item's own held model is loaded in its private, by-file cache (a check; not the
 * shared props) */
int loot_item_prop_loaded(int item, int side);
/* the cache slot that model is in (a check of the by-file cache): -1 none */
int loot_item_prop_slot(int item, int side);
/* load the model a hand will hold (and the debug axes) off the render pass; the cache makes it
 * cheap once done. Called by a grab and by the equipped item's tick. */
void loot_preload_held(int item, int side);

/* a room drawn beside the played one: its loot / sparkles from the catalog and the facts (its
 * room scripts do not run). Draw only: a fact already set puts no sparkle there. */
void loot_spawn_room(int room, const Room *r);
/* how many props / sparkles it has now (neighbour-info) */
int loot_room_count(int room);
/* the neighbour-log switch, set by roomseamless.c (this file must not link it: loot-frame-check) */
void loot_set_log(int on);

int loot_nearest(Vec3 hand, int skip, float *d2);
/* a hand takes the prop at `index` (side 0 the left, 1 the right): 1 when it is held there, 0 when
 * there is no such prop. The room's pickup it was offered for (loot_offer's `xt`) runs when that
 * hand lets go (loot_let_go) - the item put away, or her action button's taking. */
int loot_grab(int index, int side);
void loot_follow(int index, Vec3 at, Vec3 right, Vec3 up, Vec3 fwd);
void loot_let_go(int index, int side);
int loot_claims_placed(int placed_index);
void loot_draw(const Mat4 *view_proj, int layer);
/* a room drawn beside the played one: its loot / sparkles, with that room's own view-projection
 * and textures. Draw only: no pickup can be offered or taken for it (loot_offer, loot_nearest
 * and loot_got all stay in the played room). `room` must be the loaded Room of `room->id`. */
void loot_draw_room(const Room *room, const Mat4 *view_proj, int layer);
/* A thing a hand holds is drawn from that hand's own frame as each draw has it (the frame the arm
 * is posed from: vrhands_hand_frame), so it sits in the hand on every drawn frame and does not step
 * at the ticks (docs/subsystems/hands.md, "A held thing is drawn with the hand"). Asked by main.c's
 * draw_frame once a frame, before an eye or an arm is drawn. */
void loot_draw_from_hands(void);
/* 1 when the item at `index` is in a hand: its holders' bits (bit 0 the left, 1 the right) */
int loot_held(int index, int *holders);
/* where a hand item's model sits in the room: her wrist and the item's grip line, the matrix
 * item_prop_draw draws it from (its origin). 0 when her hand is not posed yet. */
int loot_held_origin(int item, int side, Vec3 *out);
/* the item id of the prop at `index` (a check, and the hand's grip pose): -1 when there is no
 * such prop */
int loot_item_of(int index);
/* the frame the item at `index` is drawn with now - the world's, or the hand's when this draw took
 * it - and 0 when there is no such item. For a check of the drawing. */
int loot_drawn_frame(int index, Vec3 *pos, Vec3 *right, Vec3 *up, Vec3 *fwd);

#endif
