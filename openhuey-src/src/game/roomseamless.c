/* Seamless room loading: see roomseamless.h. */
#include "roomseamless.h"
#include "engine.h"
#include "roomlayout.h"
#include "seam.h"
#include "exits.h"
#include "areas.h"
#include "camdirector.h"
#include "loot.h"
#include "progress.h"
#include "props.h"
#include "things.h"
#include "../core/files.h"
#include "../hactor/hactor.h"
#include "../platform/vr.h"
#include "../render/render.h"

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SEAMLESS_PAIRS_MAX 256
#define SEAMLESS_PAST 3.0f        /* units past the doorway's line: hand over */
#define SEAMLESS_PAST_FRAME -0.1f /* ... for a measured seam: the floor ends at its line */
#define SEAMLESS_PAST_MAX 20.0f   /* ... and no further past it (a save load's place is not a crossing) */
#define SEAMLESS_LOAD_REACH 350.0f /* a neighbour is loaded once she is this near its doorway */
#define SEAMLESS_LOAD_GAP 8        /* ticks between neighbour loads */
#define SEAMLESS_LOAD_AFTER 20     /* ... and before the first after a crossing or a new room */
#define SEAMLESS_LEVEL 30.0f      /* the most she may be above or below a doorway's floor to cross it */
#define SEAMLESS_MARGIN 8.0f      /* across the doorway, past its width */
#define SEAMLESS_HEWIE_NEAR 40.0f /* how near Hewie comes too */
#define SEAMLESS_COOLDOWN 15      /* ticks (0.5 s) between handovers */
#define SEAMLESS_TIMEOUT 120      /* ticks a handover may take before it is forgotten */
#define SEAMLESS_DOOR_SHUT 4.0f   /* a door swung less than this (degrees) is shut: no portal */
#define SEAMLESS_DOOR_OPEN 20.0f  /* ... and one swung less than this is not open enough to walk through */
#define SEAMLESS_THROUGH_DEPTH 3.0f /* a walk through an open way aims this far past the opening's plane */

typedef struct SeamlessPair {
    int a, exit_a, b, exit_b;
    const Seam *seam;   /* its frames (seams.txt; NULL: the layout's matrices are the transform) */
} SeamlessPair;

static SeamlessPair sPair[SEAMLESS_PAIRS_MAX];
static int sPairN;
static int sPairsLoaded;

/* the doorway's line in the played room's space: its middle, its normal (out of the played room,
 * toward the other room) and its width. An open passage has no door, so the line comes from its
 * spots (0 out, 1 in: their middle is the point both rooms agree on when the layout places them)
 * and its event area or gate (the line's direction and width: the box's edge most square across
 * the way through, a gate's own line). A door's line is the door: where it stands and its turn. A
 * seam's own measured frame is used as it is. */
typedef struct Doorway {
    Vec3 centre, normal, tangent;
    float halfwidth;
    float height;    /* the opening's, up from the floor (the room data's y is up) */
    int frame;       /* 1: from seams.txt's own frame, not worked out from the exit's data */
} Doorway;

#define DOORWAY_HEIGHT 60.0f   /* (an opening with no frame of its own: taller than any gate) */

/* the played room's seams: each doorway of it that a pair joins to another room */
#define SEAM_ACT_MAX 8
typedef struct ActiveSeam {
    const SeamlessPair *pair;
    int is_a;
    int my_exit, other, other_exit;
    Doorway line;
    int t_ok;
    Mat4 t_ab, t_ba;          /* played -> other, other -> played */
    float prev_past;          /* the previous tick's side of the line: a handover is a crossing, not */
    int prev_had;             /* merely being past it (a save's place or a door's arrival can be) */
} ActiveSeam;

static ActiveSeam sAct[SEAM_ACT_MAX];
/* the played room's doorways a pair names but that are not used, and why (seam-info) */
static struct { int exit; char why[120]; } sDrop[16];
static int sDropN;

static void drop_note(int exit, const char *fmt, ...) {
    va_list ap;

    if (sDropN >= 16) {
        return;
    }
    sDrop[sDropN].exit = exit;
    va_start(ap, fmt);
    vsnprintf(sDrop[sDropN].why, sizeof(sDrop[sDropN].why), fmt, ap);
    va_end(ap);
    sDropN++;
}
static int sActN;
static int sActRoom = -1;
static Room sNb[SEAM_ACT_MAX];   /* the other rooms, drawn only (id -1: free) */
static RoomLook sNbLook[SEAM_ACT_MAX];   /* each one's own fog / tint / bloom, for the blend */
static int sInit;

static void nb_ensure(void) {
    int i;

    if (sInit) {
        return;
    }
    for (i = 0; i < SEAM_ACT_MAX; i++) {
        sNb[i].id = -1;
    }
    sInit = 1;
}
static long sNbNextLoad;       /* no neighbour is loaded before this tick (one at a time, not at a crossing) */
static int sTrace;               /* frames still to trace after a handover (seam-log) */
/* the handover in progress */
static int sPending;
static int sFrom, sTo, sExitTo;
static Vec3 sFromPos;            /* Fiona's place in the old room, at the load */
static float sFromYaw;
static Mat4 sWFrom, sWTo, sTFromTo;
static int sArrivalTaken, sHewieTaken;
static long sStartTick;
static long sCooldownUntil;
static Uint64 sLoadT0, sLoadNs;
static int sLoadTimed;
static int sSuppressedRoom = -1;
static unsigned sSuppressedMask;   /* (the exits already logged for this room) */

/* the debug words (seam-portal, seam-outline, seam-tint, seam-log) */
static int sDbgPortal = 1, sDbgOutline, sDbgTint, sDbgLog;
/* the neighbour's parts (N6): objects (placed, doors, loot, things, props, VR props), NPCs,
 * full AI (no ghost fallback), the blue tint and its log */
static int sNbObjects = 1, sNbNpcs = 1, sNbAi = 1, sNbTint, sNbLog;
static unsigned char sForceHide[MAX_ACTORS];   /* a slot handed to the played room: not drawn */
/* L3/S3 room context: a live room is gEngine.room for the duration of its tick, then put back.
 * S3 also records the room epoch: a real played-room change inside the context wins. */
static int sCtxDepth;
static int sCtxPlayed;
static Room *sCtxRoom;
static Room sCtxSaved;
static unsigned long sRoomEpoch;   /* (bumped by a real played-room load/swap) */
static unsigned long sCtxEpoch;
static int sCtxAnnounced = -1;     /* (the room whose context was last said) */
static int sCtxRefusedRoom = -1;   /* (a refused context said once a room) */
static long sCtxRefusedAt;
static RoomBlocker sCtxBlockers[ROOM_MAX_BLOCKERS];   /* (the played room's, kept over the tick) */
static int sCtxBlockersN;
static int sCtxBlockersHeld;
static long sDoorStopAt[HACTOR_MAX];   /* (a stalker's door stop said once a while) */
static int sDoorStopExit[HACTOR_MAX];
/* S4: a body's own step through a live doorway. The previous tick's owner-local place, per body;
 * the segment from it to this tick's place is tested against the opening (a segment test, not a
 * side remembered over time): a teleport or a placement resets it. */
typedef struct LiveStep {
    int have, room;
    Vec3 at;
    unsigned long epoch;   /* (the played-room epoch the place belongs to) */
} LiveStep;
static LiveStep sLiveStep[HACTOR_MAX];
static long sCrossTick[HACTOR_MAX];   /* (S4: the tick a body's owner last changed by its own step) */
static int sCrossTo[HACTOR_MAX];
static int sDoorTargetExit = -1;      /* (S4/S5: the doorway the last live plan retargeted to) */
static int sDoorTargetOpen;         /* (... and whether it can be walked through now) */
/* I5 swap log: the actors within two rooms of Fiona before a played-room change, and the same
 * actors after it (flushed after the frame's messages, when she has been placed). */
#define SWAP_LOG_MAX HACTOR_MAX
typedef struct SwapActor {
    int id, model, owner;
    Vec3 pos;
    char name[32];
} SwapActor;
static struct {
    int from, to;
    long tick;             /* (when the before picture was taken) */
    char why[32];
    int n;
    SwapActor a[SWAP_LOG_MAX];
} sSwapBefore;
/* the tick a body was last placed by a script (a jump over 2 units, or into another room): the swap
 * log tells such a move from the body's own walking step between its two pictures */
static long sPlacedTick[HACTOR_MAX];
static int sSwapPending;
static int sGoDeferred;   /* (S4: a player handover queued while a handler was delivering) */
static int sGoStarted;    /* (S4: a script began a handover; the crossing point completes it) */
static int sGoExit = -1;
static int sNbStats = -1;
static double sNbDrawMs, sNbDrawWorst, sNbAiMs, sNbAiWorst;
static int sNbDrawN, sNbAiN;
static long sNbStatsAt;
static char sLastHandover[160], sLastSight[160], sLastRefused[160];
/* live-room trace: one line per actor for 30 ticks after a role change, plus jump/outside checks */
static int sNbTrace = -1;
static long sTraceUntil;
static Vec3 sTraceLast[MAX_ACTORS];
static int sTraceLastRoom[MAX_ACTORS];
static char sTraceWhy[MAX_ACTORS][20];
static unsigned char sTraceSkip[MAX_ACTORS];
static void trace_tick(Engine *e);
static void trace_note(int model, const char *why);
static void actor_cut(Actor *a);
static void nb_stats(Engine *e);
static int seam_on(void);
static void slog(const char *fmt, ...);
static float turn_yaw(const Mat4 *m, float yaw);
static Vec3 turn_vec(const Mat4 *m, Vec3 v);
static int gateway_open(const Room *r, int exit);
static float door_swing(const Room *r, int exit);
static int live_follow_start(int actor, const ActiveSeam *s, Room *nb);
static int base_of(int room);   /* (S1's adjacency test, defined with the pairs) */
static void pairs_load(void);
static void live_body_cross_tick(Engine *e);   /* (S4: the body's own step through an opening) */

/* navmesh_find writes its height unconditionally: a lookup with no height wanted */
static int nav_tri(const NavMesh *n, Vec3 p, float climb) {
    float h;

    return navmesh_find(n, p, climb, &h);
}

/* flag-names.fs $9: she is hidden; a stalker's sight does not find her (his hearing still may) */
static int fiona_hidden_now(void) {
    return (gProgress.state[0x9 >> 5] >> (0x9 & 31)) & 1;
}

/* ---- the follower of a seamless handover (N4) ----
 * An actor who was in the room she leaves (a stalker after her, Hewie following) walks to the
 * doorway on that room's own nav, is drawn beside the played room through the doorway, and is put
 * into the new room at the plane. His scripts' tick is held while he is a follower (his own door
 * logic would take him off screen); the handover resumes them with `seam-through`. */
#define FOLLOW_MAX 4
#define FOLLOW_PATH_MAX 48
typedef struct SeamFollower {
    int used;
    int actor;        /* the hactor id */
    int model;        /* the drawn Actor, -1 if it could not be found */
    int from, to;     /* the rooms */
    int exit_from, exit_to;
    Mat4 t_ab;        /* from -> to, the pair's matrix */
    Vec3 cross_from;  /* the doorway's middle, half a unit on the from side */
    Vec3 cross_to;    /* the same, converted into the to room (the crossing point) */
    Vec3 path[FOLLOW_PATH_MAX];
    int npath, wp;
    Vec3 pos;         /* in `from`'s space (the body and the drawn actor both) */
    int tri;
    float yaw, speed;
    long start;
} SeamFollower;
static SeamFollower sFollow[FOLLOW_MAX];
static int sExitFrom = -1;
/* actors whose own frame is held while the live set moves them (N5): by hactor id */
static unsigned char sLiveHold[HACTOR_MAX];
static long sLiveHoldAt[HACTOR_MAX];
static Actor *actor_of_hactor(int id);

/* A room stops being drawn: hide its actors where they are (no move, no T-pose). The scripts'
 * original off-screen path can take over from there. */
static void hide_actors_in_room(int room, const char *why) {
    int id;

    for (id = 0; id < HACTOR_MAX; id++) {
        HBody *b = hactor_body(id);
        Actor *a;

        if (b == NULL || !b->has || b->room != room) {
            continue;
        }
        a = actor_of_hactor(id);
        if (a != NULL && a->used) {
            a->visible = 0;
            trace_note((int)(a - gEngine.actors), "hidden");
        }
        slog("neighbour: %s hidden as ST_%03X stops being drawn (%s)\n", hactor_name(id), room, why);
    }
}

/* the drawn caches of everyone whose owner room changes role (they stay where they are) */
static void cut_actors_in_room(int room) {
    int id;

    for (id = 0; id < HACTOR_MAX; id++) {
        HBody *b = hactor_body(id);
        Actor *a;

        if (b == NULL || !b->has || b->room != room) {
            continue;
        }
        a = actor_of_hactor(id);
        if (a != NULL && a->used) {
            actor_cut(a);
            trace_note((int)(a - gEngine.actors), "stayed");
        }
    }
}

static void live_hold_set(int actor, int on) {
    if (actor >= 0 && actor < HACTOR_MAX) {
        sLiveHold[actor] = (unsigned char)(on != 0);
        sLiveHoldAt[actor] = on ? gEngine.ticks : 0;
    }
}


/* the drawn Actor of a hactor, for main.c's portal pass */
int roomseamless_actor_model(int id) {
    const Actor *a = actor_of_hactor(id);

    return a != NULL ? (int)(a - gEngine.actors) : -1;
}

int roomseamless_live_room(int room) {
    /* (S4: the played room is live even while a neighbour's context has gEngine.room) */
    return room >= 0 && (room == gEngine.room.id ||
                         (sCtxDepth != 0 && room == sCtxPlayed) ||
                         roomseamless_is_neighbour(room));
}

int roomseamless_room_neighbour(int room) {
    return room >= 0 && roomseamless_is_neighbour(room);
}

/* every drawn model's owner room (its body's room), once a tick: the play room's actor loop and
 * the portal pass both ask, and the answer must agree */
static int owner_room_of(int model) {
    static int room_of[MAX_ACTORS];
    static long at = -1;
    int id, i;

    if (!seam_on() || model < 0 || model >= MAX_ACTORS) {
        return -1;
    }
    if (at != gEngine.ticks) {
        at = gEngine.ticks;
        for (i = 0; i < MAX_ACTORS; i++) {
            room_of[i] = -1;
        }
        for (id = 0; id < HACTOR_MAX; id++) {
            HBody *b = hactor_body(id);
            int m;

            if (b == NULL || !b->has) {
                continue;
            }
            m = roomseamless_actor_model(id);
            if (m >= 0 && m < MAX_ACTORS) {
                room_of[m] = b->room;
            }
        }
    }
    return room_of[model];
}

int roomseamless_actor_owner_room(int model) {
    return owner_room_of(model);
}

/* the drawn model's body is in a drawn neighbour: it must be prepared and drawn there, not in the
 * played room's actor loop */
int roomseamless_actor_room_of_model(int model) {
    (void)model;
    return -1;   /* (L1 base: a room's actors are not drawn beside another room) */
}

int roomseamless_actor_hidden(int model) {
    return model >= 0 && model < MAX_ACTORS && sForceHide[model] != 0;
}

/* a story slot figure is hidden (not moved, not T-posed) when its slot is given to the played room */
void roomseamless_actor_hide(int id, int on) {
    Actor *a = actor_of_hactor(id);
    int model;

    if (a == NULL || !a->used) {
        return;
    }
    model = (int)(a - gEngine.actors);
    if (model < 0 || model >= MAX_ACTORS) {
        return;
    }
    sForceHide[model] = (unsigned char)(on != 0);
    if (on) {
        a->visible = 0;
        trace_note(model, "hidden");
    } else {
        trace_note(model, "shown");
    }
}

/* ---- S1: the figures a drawn neighbour has to draw ----
 * The neighbours are loaded with their objects but no room script runs for them (N1-N3, L2), and
 * the figures a room has (Daniella at the stove and the like) are spawned by that room's own
 * script. So a neighbour that was never entered has none of them: S1 draws what is there and says
 * so once, rather than making a figure up. */
static signed char sNbFigures[WORLD_ROOMS];   /* 0 not asked yet, 1 drawn, 2 hidden, -1 none */

static void figures_note(int room, int owned, int drawn) {
    if (room < 0 || room >= WORLD_ROOMS || sNbFigures[room] != 0) {
        return;   /* (said once: the question is the room's first answer, not every frame's) */
    }
    if (drawn > 0) {
        sNbFigures[room] = 1;
        slog("neighbour: ST_%03X draws %d figure(s) from its owner room (the draw adds T(owner -> "
             "played); it does not change the owner or the place)\n", room, drawn);
    } else if (owned > 0) {
        sNbFigures[room] = 2;
        slog("neighbour: ST_%03X has %d figure(s) - its own room left them hidden, so nothing is "
             "drawn (S1 does not show what that room hid)\n", room, owned);
    } else {
        sNbFigures[room] = -1;
        slog("neighbour: ST_%03X draws no figures: no actor has it as its owner - its room script "
             "has not run (none is run for it here; S1 asks the question, it does not answer it by "
             "force)\n", room);
    }
}

int roomseamless_figures(int room, int *models, int max) {
    int i, n = 0, owned = 0;

    if (room < 0 || models == NULL || max <= 0) {
        return 0;
    }
    for (i = 0; i < MAX_ACTORS; i++) {
        const Actor *a = &gEngine.actors[i];

        if (!a->used || roomseamless_actor_owner_room(i) != room) {
            continue;
        }
        owned++;
        if (roomseamless_actor_hidden(i) || roomseamless_live_skip(i) || !actor_shown(a)) {
            continue;   /* (its own room left it hidden, or this frame's draw skips it) */
        }
        if (n < max) {
            models[n] = i;
        }
        n++;
    }
    figures_note(room, owned, n);
    return n < max ? n : max;
}

/* One line a leave, from cast.fs's edge (see roomseamless.h): the hide that was skipped, by name
 * and by room, so a figure still drawn next door can be told from one the scripts unloaded. */
/* the body's room, read afresh: roomseamless_actor_owner_room's map is made once a tick, and a
 * placement in this tick would not be in it yet */
static int body_room_fresh(int model) {
    int id;

    for (id = 0; id < HACTOR_MAX; id++) {
        if (roomseamless_actor_model(id) == model) {
            HBody *b = hactor_body(id);

            return b != NULL && b->has ? b->room : -1;
        }
    }
    return -1;
}

void roomseamless_figure_kept(int model) {
    const Actor *a = (model >= 0 && model < MAX_ACTORS) ? &gEngine.actors[model] : NULL;
    int room = body_room_fresh(model);

    if (room >= 0) {
        slog("neighbour: %s: the hide on leaving was skipped - ST_%03X is not the played room but is "
             "still one of its seam neighbours (visibility, pose and place kept)\n",
             a != NULL && a->name[0] != 0 ? a->name : "a figure", room);
    } else {
        slog("neighbour: %s: the hide on leaving was skipped - its room is still a seam neighbour of "
             "the played one (visibility, pose and place kept)\n",
             a != NULL && a->name[0] != 0 ? a->name : "a figure");
    }
}

void roomseamless_figure_placed(int model) {
    const Actor *a = (model >= 0 && model < MAX_ACTORS) ? &gEngine.actors[model] : NULL;
    int room = body_room_fresh(model);

    if (room >= 0) {
        slog("neighbour: %s: placed in ST_%03X - its body is that room's, room-local (kept while "
             "that room stops being played but stays a seam neighbour)\n",
             a != NULL && a->name[0] != 0 ? a->name : "a figure", room);
    }
}

int roomseamless_room_adjacent(int room) {
    int i, played, base;

    if (!seam_on() || room < 0 || gEngine.room.id < 0) {
        return 0;   /* (Original mode, --flat, the title: the room's own rule, as it was) */
    }
    played = base_of(gEngine.room.id);
    base = base_of(room);
    if (base == played) {
        return 1;
    }
    pairs_load();
    for (i = 0; i < sPairN; i++) {
        const SeamlessPair *p = &sPair[i];

        if ((p->a == played && p->b == base) || (p->b == played && p->a == base)) {
            return 1;
        }
    }
    return 0;
}

/* The interpolation/caches that hold a place in the room: after an owner change the model is at
 * the same place, but the transform that draws it changed, so all of them start afresh. Motion,
 * frame and the animation hold are deliberately untouched. */
static void actor_cut(Actor *a) {
    if (a == NULL) {
        return;
    }
    a->shadow_room = 0;   /* (the contact shadow's shares are for the room before) */
    if (a->hlegs.on) {
        /* the body's local height can change a lot between rooms (a floor at 50 in one, 0 in the
         * next): no easing across that. The next fit starts at the new floor and the legs are not
         * posed from the old room's floor in between. */
        humanlegs_feet_up(&a->hlegs);
        a->hlegs.has_nav = 0;
        a->hlegs.tri = -1;
        a->hlegs.asked = 0;
        a->hlegs.height = a->pos.y;
        a->hlegs.last = a->pos.y;
        a->hlegs.fitted = 0;
        a->hlegs.plant = -1;
        a->hlegs.keep = 1.0f;
    }
    if (a->legs.on) {
        doglegs_replace(&a->legs);
    }
    if (a->cloth != NULL) {
        cloth_settle(a->cloth);
    }
}

void roomseamless_actor_cut(int model) {
    if (model < 0 || model >= MAX_ACTORS) {
        return;
    }
    actor_cut(&gEngine.actors[model]);
}

/* One actor crosses from its owner room into `to_room`, with the exact T. Nothing is snapped: if
 * there is no floor triangle at the converted point, nothing changes and the caller keeps it in
 * its owner room (the follower retries at the plane). */
int roomseamless_actor_convert(int id, const Mat4 *T, int to_room) {
    Actor *a = actor_of_hactor(id);
    HBody *b = hactor_body(id);
    Room *to = roomseamless_room(to_room);
    Vec3 p, head, point;
    float y;
    int tri, room_before;
    float before[3];

    if (b == NULL || !b->has || to == NULL || T == NULL) {
        return 0;
    }
    room_before = b->room;
    before[0] = b->pos[0];
    before[1] = b->pos[1];
    before[2] = b->pos[2];
    p = mat4_point(T, vec3(b->pos[0], b->pos[1], b->pos[2]));
    tri = nav_tri(&to->nav, p, 8.0f);
    if (tri < 0) {
        slog("neighbour: %s crosses ST_%03X->ST_%03X but has no floor at %.1f %.1f %.1f: stays\n",
             hactor_name(id), b->room, to_room, p.x, p.y, p.z);
        return 0;
    }
    p.y = navmesh_height(&to->nav, tri, p.x, p.z);
    y = turn_yaw(T, b->yaw);
    if (b->has_head) {
        head = mat4_point(T, vec3(b->head[0], b->head[1], b->head[2]));
    }
    if (b->has_point) {
        point = mat4_point(T, vec3(b->point[0], b->point[1], b->point[2]));
    }
    b->pos[0] = p.x;
    b->pos[1] = p.y;
    b->pos[2] = p.z;
    b->yaw = y;
    b->room = to_room;
    b->tri = tri;
    if (b->has_head) {
        b->head[0] = head.x;
        b->head[1] = head.y;
        b->head[2] = head.z;
    }
    if (b->has_point) {
        b->point[0] = point.x;
        b->point[1] = point.y;
        b->point[2] = point.z;
    }
    if (a != NULL) {
        a->pos = p;
        a->yaw = y;
        actor_cut(a);
        trace_note((int)(a - gEngine.actors), "converted");
    }
    hactor_note_move(id, room_before, before, "seam-convert");
    return 1;
}

/* S1: the drawn model a hactor's `model` field holds, as its behaviour loaded it (0: never said;
 * else the model + 1, so -1 "none" is told from "not bound yet") */
static int sBoundModel[HACTOR_MAX];

void roomseamless_bind_model(int hactor, int model) {
    if (hactor >= 0 && hactor < HACTOR_MAX) {
        sBoundModel[hactor] = model + 1;
    }
}

/* the drawn Actor of a hactor (the model a character's scripts loaded): the one it bound, else by
 * its name's model */
static Actor *actor_of_hactor(int id) {
    static const struct {
        const char *hactor, *prefix;
    } kMap[] = {
        {"hewie", "O_HEW"}, {"debilitas", "O_DB0"}, {"daniella", "O_DNL"}, {"riccardo", "O_RCG"},
        {"tintstalker", "O_RCT"}, {"lorenzo2", "O_LRY"}, {"lorenzo", "O_LRO"},
    };
    const char *name = hactor_name(id);
    size_t k;

    if (id >= 0 && id < HACTOR_MAX && sBoundModel[id] != 0) {
        int m = sBoundModel[id] - 1;

        if (m >= 0 && m < MAX_ACTORS && gEngine.actors[m].used) {
            return &gEngine.actors[m];
        }
    }
    if (name == NULL || name[0] == 0) {
        return NULL;
    }
    for (k = 0; k < sizeof(kMap) / sizeof(kMap[0]); k++) {
        if (strncmp(name, kMap[k].hactor, strlen(kMap[k].hactor)) == 0) {
            int i;

            for (i = 0; i < MAX_ACTORS; i++) {
                if (gEngine.actors[i].used && strncmp(gEngine.actors[i].name, kMap[k].prefix, 5) == 0) {
                    return &gEngine.actors[i];
                }
            }
        }
    }
    return NULL;
}

static SeamFollower *follow_free(void) {
    int i;

    for (i = 0; i < FOLLOW_MAX; i++) {
        if (!sFollow[i].used) {
            return &sFollow[i];
        }
    }
    return NULL;
}

static void follow_send(const SeamFollower *f, const char *kind_name) {
    int kind = hactor_kind(kind_name);

    if (kind >= 0) {
        hactor_send(-1, f->actor, kind, NULL, 0);
    }
}

static void follow_drop(SeamFollower *f, const char *why) {
    if (f == NULL || !f->used) {
        return;
    }
    slog("follower: %s dropped (%s)%s\n", hactor_name(f->actor), why,
         sNbLog ? " - his own gone-from-view applies" : "");
    follow_send(f, "seam-follow-lost");
    f->used = 0;
    live_hold_set(f->actor, 0);
}

int roomseamless_handover(void) {
    return sPending;
}

int roomseamless_following(int id) {
    int i;

    for (i = 0; i < FOLLOW_MAX; i++) {
        if (sFollow[i].used && sFollow[i].actor == id) {
            return 1;
        }
    }
    return 0;
}

int roomseamless_live_hold(int id) {
    return id >= 0 && id < HACTOR_MAX && sLiveHold[id] != 0;
}

int roomseamless_in_neighbour(void) {
    HBody *b = hactor_body(hactor_self());

    return b != NULL && b->has && roomseamless_is_neighbour(b->room);
}

void roomseamless_refuse_stalker_in(void) {
    HBody *b = hactor_body(hactor_self());
    int room = b != NULL && b->has ? b->room : -1;

    slog("neighbour: refused second stalker-in of %s in ST_%03X (already in the live set)\n",
         hactor_name(hactor_self()), room);
    snprintf(sLastRefused, sizeof(sLastRefused), "tick %ld %s in ST_%03X", (long)gEngine.ticks,
             hactor_name(hactor_self()), room);
}

void roomseamless_live_done(void) {
    if (roomseamless_live_hold(hactor_self())) {
        slog("live: %s's crossing settled\n", hactor_name(hactor_self()));
    }
    live_hold_set(hactor_self(), 0);
}

static ActiveSeam *act_for_exit(int exit);

int roomseamless_follow_mark(void) {
    Engine *e = &gEngine;
    ActiveSeam *s;
    HBody *b;
    SeamFollower *f;
    Actor *a;
    Vec3 p, target, out;
    int selftri, targettri;
    int n, npoints;

    if (!seam_on() || !sPending || !sNbNpcs || sExitFrom < 0) {
        return 0;
    }
    s = act_for_exit(sExitFrom);
    if (s == NULL || !s->t_ok) {
        return 0;
    }
    b = hactor_body(hactor_self());
    if (b == NULL || !b->has || b->room != sFrom) {
        return 0;
    }
    if (roomseamless_following(hactor_self())) {
        return 1;   /* (already marked: a second leaving-room in the same handover) */
    }
    f = follow_free();
    if (f == NULL) {
        return 0;
    }
    memset(f, 0, sizeof(*f));   /* (before the path is planned: the slot may still hold an old one) */
    p = vec3(b->pos[0], b->pos[1], b->pos[2]);
    selftri = b->tri;
    if (selftri < 0) {
        selftri = nav_tri(&e->room.nav, p, 8.0f);
    }
    /* the doorway's own spot, 4 inside the old room, is the target: the floor there is certain */
    targettri = exit_spot(&e->room, &e->world, sExitFrom, 0, &out);
    target = out;
    if (targettri < 0) {
        target = vec3_sub(s->line.centre, vec3_scale(s->line.normal, 2.0f));
        targettri = nav_tri(&e->room.nav, target, 8.0f);
    }
    if (selftri < 0 || targettri < 0) {
        return 0;
    }
    n = navmesh_path(&e->room.nav, selftri, p, targettri, target, f->path, FOLLOW_PATH_MAX - 1);
    if (n <= 0) {
        float d = vec3_len(vec3_sub(p, target));

        if (d <= 200.0f) {   /* (the same triangle, or a clear short way: straight at the door) */
            f->path[0] = target;
            n = 1;
        } else {
            slog("follower: %s has no path to ST_%03X exit %d (%.0f units away)\n", hactor_name(hactor_self()),
                 sExitFrom, sExitFrom, d);
            return 0;   /* (no path: today's gone-from-view) */
        }
    }
    npoints = n;
    /* a last step just beyond the line, so the crossing is made at the doorway, not 4 inside */
    if (npoints < FOLLOW_PATH_MAX) {
        f->path[npoints] = vec3_sub(s->line.centre, vec3_scale(s->line.normal, 0.5f));
        if (nav_tri(&e->room.nav, f->path[npoints], 8.0f) >= 0) {
            npoints++;
        }
    }
    f->used = 1;
    f->actor = hactor_self();
    a = actor_of_hactor(f->actor);
    f->model = a != NULL ? (int)(a - e->actors) : -1;
    f->from = sFrom;
    f->to = sTo;
    f->exit_from = sExitFrom;
    f->exit_to = sExitTo;
    f->t_ab = s->t_ab;
    f->cross_from = vec3_sub(s->line.centre, vec3_scale(s->line.normal, 0.5f));
    f->cross_to = mat4_point(&s->t_ab, f->cross_from);
    f->npath = npoints;
    f->wp = 0;
    f->pos = p;
    f->tri = selftri;
    f->yaw = b->yaw;
    f->speed = strncmp(hactor_name(f->actor), "hewie", 5) == 0 ? 2.2f : 1.7f;
    f->start = e->ticks;
    slog("follower: %s follows ST_%03X->ST_%03X by exit %d (%d points, %.1f a tick)%s\n",
         hactor_name(f->actor), f->from, f->to, f->exit_from, f->npath, f->speed,
         f->model < 0 ? ", no drawn model" : "");
    return 1;
}

int roomseamless_follower_actor(int i, int *room) {
    if (i < 0 || i >= FOLLOW_MAX || !sFollow[i].used) {
        return -1;
    }
    if (room != NULL) {
        *room = sFollow[i].from;
    }
    return sFollow[i].model;
}

/* A noise made in the played room reaching the actor being run in a drawn neighbour: the path
 * through the opening (his side on his own nav, then the played room's side), not the map's
 * straight line. `door` -1: any; else the doorway it was made at. 1 if it reaches him. */
int roomseamless_hear(int loud, int room, int door) {
    Engine *e = &gEngine;
    HBody *hb = hactor_body(hactor_self());
    HBody *fb = hactor_body(gCamDir.player);
    int k, seam = -1;

    if (sDbgLog && hb != NULL && hb->has && roomseamless_is_neighbour(hb->room)) {
        slog("live: hear check %s body ST_%03X, noise ST_%03X door %d loud %d, gate %d\n",
             hactor_name(hactor_self()), hb->room, room, door, loud, gateway_open(&e->room, door >= 0 ? door : 2));
    }
    if (!sNbNpcs || !sNbAi || hb == NULL || !hb->has || fb == NULL || !fb->has) {
        return 0;
    }
    if (!roomseamless_is_neighbour(hb->room) || room != e->room.id || loud <= 0) {
        return 0;
    }
    for (k = 0; k < sActN; k++) {
        if (sAct[k].other == hb->room) {
            seam = k;
            break;
        }
    }
    if (seam < 0 || (door >= 0 && door != sAct[seam].my_exit) ||
        gateway_open(&e->room, sAct[seam].my_exit) != 1 ||
        door_swing(&e->room, sAct[seam].my_exit) < SEAMLESS_DOOR_OPEN) {
        return 0;
    }
    {
        Vec3 oa = sAct[seam].line.centre;
        Vec3 ob = mat4_point(&sAct[seam].t_ab, oa);
        Vec3 eye = vec3(hb->pos[0], hb->pos[1] + hb->height * 0.7f, hb->pos[2]);
        Vec3 her = vec3(fb->pos[0], fb->pos[1] + fb->height * 0.5f, fb->pos[2]);
        float d = vec3_len(vec3_sub(eye, ob)) + vec3_len(vec3_sub(oa, her));

        if (d > 150.0f + (float)loud * 20.0f) {
            return 0;
        }
    }
    slog("live: %s hears her through ST_%03X exit %d -> ST_%03X (loud %d)\n", hactor_name(hactor_self()),
         e->room.id, sAct[seam].my_exit, hb->room, loud);
    snprintf(sLastSight, sizeof(sLastSight), "tick %ld heard ST_%03X exit %d -> ST_%03X %s", (long)e->ticks,
             e->room.id, sAct[seam].my_exit, hb->room, hactor_name(hactor_self()));
    return 1;
}

/* the actor being run in a drawn neighbour comes through its opening (the same follower the N4
 * handover uses); 1 if it started */
int roomseamless_live_come(void) {
    Engine *e = &gEngine;
    HBody *hb = hactor_body(hactor_self());
    int k;

    if (!sNbNpcs || !sNbAi || hb == NULL || !hb->has || !roomseamless_is_neighbour(hb->room)) {
        return 0;
    }
    for (k = 0; k < sActN; k++) {
        if (sAct[k].other == hb->room) {
            Room *nb = roomseamless_room(hb->room);

            if (nb != NULL && live_follow_start(hactor_self(), &sAct[k], nb)) {
                return 1;
            }
            slog("live: %s could not start through ST_%03X exit %d (nb %p)\n", hactor_name(hactor_self()),
                 e->room.id, sAct[k].my_exit, (void *)nb);
        }
    }
    return 0;
}

/* Start a follower for an actor in a drawn neighbour who has seen Fiona through the doorway:
 * his path to that room's side of the opening, on its own nav, then the crossing into the played
 * room. The same SeamFollower is used, so the draw and the crossing are N4's. */
static int live_follow_start(int actor, const ActiveSeam *s, Room *nb) {
    Engine *e = &gEngine;
    HBody *b = hactor_body(actor);
    SeamFollower *f;
    Vec3 p, target, out, line_b, normal_b;
    int selftri, targettri, n, npoints;

    if (b == NULL || !b->has || nb == NULL || (f = follow_free()) == NULL) {
        return 0;
    }
    memset(f, 0, sizeof(*f));   /* (before the path is planned: the slot may still hold an old one) */
    p = vec3(b->pos[0], b->pos[1], b->pos[2]);
    selftri = b->tri >= 0 ? b->tri : nav_tri(&nb->nav, p, 8.0f);
    targettri = exit_spot(nb, &e->world, s->other_exit, 0, &out);
    line_b = mat4_point(&s->t_ab, s->line.centre);
    normal_b = vec3_norm(turn_vec(&s->t_ab, s->line.normal));
    target = out;
    if (targettri < 0) {
        target = vec3_sub(line_b, vec3_scale(normal_b, 2.0f));
        targettri = nav_tri(&nb->nav, target, 8.0f);
    }
    if (selftri < 0 || targettri < 0) {
        return 0;
    }
    n = navmesh_path(&nb->nav, selftri, p, targettri, target, f->path, FOLLOW_PATH_MAX - 1);
    if (n <= 0) {
        float d = vec3_len(vec3_sub(p, target));

        if (d > 200.0f) {
            slog("live: %s has no path to ST_%03X exit %d (%.0f units away)\n", hactor_name(actor), nb->id,
                 s->other_exit, d);
            return 0;
        }
        f->path[0] = target;   /* (the same triangle, or a clear short way: straight at the door) */
        n = 1;
    }
    npoints = n;
    if (npoints < FOLLOW_PATH_MAX) {
        f->path[npoints] = vec3_sub(line_b, vec3_scale(normal_b, 0.5f));
        if (nav_tri(&nb->nav, f->path[npoints], 8.0f) >= 0) {
            npoints++;
        }
    }
    f->used = 1;
    f->actor = actor;
    f->model = roomseamless_actor_model(actor);
    f->from = nb->id;
    f->to = e->room.id;
    f->exit_from = s->other_exit;
    f->exit_to = s->my_exit;
    f->t_ab = s->t_ba;
    f->cross_from = vec3_sub(line_b, vec3_scale(normal_b, 0.5f));
    f->cross_to = mat4_point(&s->t_ba, f->cross_from);
    f->npath = npoints;
    f->pos = p;
    f->tri = selftri;
    f->yaw = b->yaw;
    f->speed = strncmp(hactor_name(actor), "hewie", 5) == 0 ? 2.2f : 1.7f;
    f->start = e->ticks;
    if (actor >= 0 && actor < HACTOR_MAX) {
        sLiveHold[actor] = 1;   /* (no timeout: he is an active follower until he crosses) */
        sLiveHoldAt[actor] = 0;
    }
    slog("live: %s crosses ST_%03X->ST_%03X by exit %d (%d points)\n", hactor_name(actor), f->from, f->to,
         f->exit_from, f->npath);
    return 1;
}

/* his eyes see her through the opening: his side of it on his own nav (no wall, inside his 60
 * degree cone), then the played room's side to her, the total the path through the door (not the
 * map's straight line between two rooms that may sit far apart). A shut door or gate blocks it. */
static int live_can_see(Engine *e, const ActiveSeam *s, HBody *hb, Room *nb) {
    HBody *fb = hactor_body(gCamDir.player);
    Vec3 eye, oa, ob, fm, to_open;
    float d1, d2, face;
    int tri_his, tri_open_b, tri_open_a, tri_her;

    if (fb == NULL || !fb->has || fb->room != e->room.id || fiona_hidden_now()) {
        return 0;
    }
    if (gateway_open(&e->room, s->my_exit) != 1 || door_swing(&e->room, s->my_exit) < SEAMLESS_DOOR_OPEN) {
        return 0;
    }
    eye = vec3(hb->pos[0], hb->pos[1] + hb->height * 0.7f, hb->pos[2]);
    oa = s->line.centre;
    ob = mat4_point(&s->t_ab, oa);
    fm = fb->has_head ? vec3(fb->head[0], fb->head[1], fb->head[2])
                      : vec3(fb->pos[0], fb->pos[1] + fb->height * 0.5f, fb->pos[2]);
    to_open = vec3_sub(ob, eye);
    to_open.y = 0.0f;
    d1 = vec3_len(vec3_sub(eye, ob));
    d2 = vec3_len(vec3_sub(oa, fm));
    if (d1 + d2 > 150.0f || d1 < 0.1f) {
        return 0;
    }
    face = (to_open.x * sinf(hb->yaw) + to_open.z * cosf(hb->yaw)) / vec3_len(to_open);
    if (face < 0.5f) {
        return 0;   /* (60 degrees either side) */
    }
    tri_his = nav_tri(&nb->nav, eye, 8.0f);
    tri_open_b = nav_tri(&nb->nav, ob, 8.0f);
    if (tri_his < 0 || tri_open_b < 0 || navmesh_wall_masked(&nb->nav, tri_his, eye, ob, NULL, 0x40080u)) {
        return 0;
    }
    tri_open_a = nav_tri(&e->room.nav, oa, 8.0f);
    tri_her = fb->tri >= 0 ? fb->tri : nav_tri(&e->room.nav, fm, 8.0f);
    if (tri_open_a < 0 || tri_her < 0 || navmesh_wall_masked(&e->room.nav, tri_open_a, oa, fm, NULL, 0x40080u)) {
        return 0;
    }
    return 1;
}


/* one tick of the live set: any character drawn in a drawn neighbour may notice her through the
 * opening and come through it (the N4 follower does the movement). Every drawn neighbour runs;
 * `neighbour-ai` off leaves them as a model + animation, with no senses. There is no ghost path. */
static void live_tick(Engine *e) {
    int slot, id;

    if (!sNbNpcs || !sNbAi) {
        return;
    }
    for (slot = 0; slot < SEAM_ACT_MAX; slot++) {
        Room *nb = &sNb[slot];
        int seam = -1, k;

        if (nb->id < 0) {
            continue;
        }
        for (k = 0; k < sActN; k++) {
            if (sAct[k].other == nb->id) {
                seam = k;
                break;
            }
        }
        if (seam < 0) {
            continue;
        }
        for (id = 0; id < HACTOR_MAX; id++) {
            HBody *hb = hactor_body(id);
            const char *name;

            if (hb == NULL || !hb->has || hb->room != nb->id || roomseamless_following(id) ||
                (id < HACTOR_MAX && sLiveHold[id])) {
                continue;
            }
            name = hactor_name(id);
            if (name == NULL || roomseamless_actor_model(id) < 0) {
                continue;
            }
            if (!live_can_see(e, &sAct[seam], hb, nb)) {
                continue;
            }
            slog("live: %s sees Fiona through ST_%03X exit %d -> ST_%03X\n", name, e->room.id,
                 sAct[seam].my_exit, nb->id);
            snprintf(sLastSight, sizeof(sLastSight), "tick %ld ST_%03X exit %d -> ST_%03X %s", (long)e->ticks,
                     e->room.id, sAct[seam].my_exit, nb->id, name);
            if (strncmp(name, "hewie", 5) != 0) {
                int kind = hactor_kind("stalker-hunt");
                if (kind >= 0) {
                    hactor_send(-1, id, kind, NULL, 0);
                }
            }
            if (!live_follow_start(id, &sAct[seam], nb)) {
                slog("live: %s sees her but has no path to the door; waiting\n", name);
            }
        }
    }
}

static void followers_tick(Engine *e) {
    Uint64 t0 = SDL_GetPerformanceCounter();
    int i;

    if (!sNbNpcs) {
        for (i = 0; i < FOLLOW_MAX; i++) {
            if (sFollow[i].used) {
                follow_drop(&sFollow[i], "neighbour-npcs off");
            }
        }
        return;
    }
    for (i = 0; i < FOLLOW_MAX; i++) {
        SeamFollower *f = &sFollow[i];
        HBody *b;
        Room *from_room;
        Actor *a;
        float move;

        if (!f->used) {
            continue;
        }
        if (e->ticks - f->start > 600) {   /* (20 s: never leave him stuck as one) */
            follow_drop(f, "timed out");
            continue;
        }
        b = hactor_body(f->actor);
        if (b == NULL || !b->has) {
            follow_drop(f, "no body");
            continue;
        }
        if (b->room == e->room.id) {   /* (she came back before he arrived: his own AI resumes) */
            slog("follower: %s is in the played room again; his own frame resumes\n", hactor_name(f->actor));
            f->used = 0;
            live_hold_set(f->actor, 0);
            continue;
        }
        if (b->room != f->from) {
            f->used = 0;
            live_hold_set(f->actor, 0);
            continue;
        }
        move = f->speed;
        while (move > 0.0f && f->wp < f->npath) {
            Vec3 t = f->path[f->wp];
            float dx = t.x - f->pos.x, dz = t.z - f->pos.z;
            float d = sqrtf(dx * dx + dz * dz);

            if (d <= move) {
                f->pos = t;
                move -= d;
                f->wp++;
            } else {
                f->pos.x += dx / d * move;
                f->pos.z += dz / d * move;
                move = 0.0f;
            }
            if (d > 0.001f) {
                f->yaw = atan2f(dx, dz);
            }
        }
        from_room = roomseamless_room(f->from);
        f->tri = from_room != NULL ? nav_tri(&from_room->nav, f->pos, 8.0f) : -1;
        if (from_room != NULL && f->tri >= 0) {
            f->pos.y = navmesh_height(&from_room->nav, f->tri, f->pos.x, f->pos.z);
        }
        b->pos[0] = f->pos.x;
        b->pos[1] = f->pos.y;
        b->pos[2] = f->pos.z;
        b->yaw = f->yaw;
        b->tri = f->tri;
        a = f->model >= 0 ? &e->actors[f->model] : NULL;
        if (a != NULL && a->used) {
            a->pos = f->pos;
            a->yaw = f->yaw;
        }
        if (f->wp >= f->npath) {
            /* at the plane: one conversion with the exact T; if B has no floor there, stay in A
             * (unchanged) and retry next tick, never snap to a doorway or nearest triangle */
            if (!roomseamless_actor_convert(f->actor, &f->t_ab, f->to)) {
                f->pos = f->cross_from;
                b->pos[0] = f->pos.x;
                b->pos[1] = f->pos.y;
                b->pos[2] = f->pos.z;
                if (a != NULL && a->used) {
                    a->pos = f->pos;
                }
                if (sDbgLog) {
                    slog("follower: %s at the plane but ST_%03X has no floor; retrying\n", hactor_name(f->actor),
                         f->to);
                }
                continue;
            }
            slog("follower: %s through ST_%03X->ST_%03X at the plane\n", hactor_name(f->actor), f->from, f->to);
            f->used = 0;   /* (the handler must see the follower over before it arrives) */
            follow_send(f, "seam-through");
            live_hold_set(f->actor, 1);   /* (his tick waits a frame, until seam-through has settled him) */
        }
    }
    roomseamless_note_ai((double)(SDL_GetPerformanceCounter() - t0) * 1000.0 /
                         (double)SDL_GetPerformanceFrequency());
}


/* ---- the room state a seamless handover keeps (N1..N3) ---- */
/* The played room's scripts show, hide, pose and break its placed objects and step its doors.
 * A room drawn beside the played one runs none of them, so the state it was left in is kept
 * here: visibility groups, doors, each placed object's shown bit, pose, animation frame, morph
 * and script words, and its grown vases. Nothing here runs a room script or touches a global
 * except the vase note which is the played room's own. */
#define NB_STATE_MAX 64
typedef struct NbPlacedState {
    char name[16];
    int shown, loop, paused, hiding_leaf;
    float alpha;
    Vec3 rot, pos;
    int frame;
    int has_keys;
    int follow;                 /* S2: the figure whose animation it follows (-1 none), kept with it */
    uint32_t words[0x80 / 4];
    int morph_a, morph_b;
    float morph_t;
} NbPlacedState;
typedef struct NbDoorState {
    int shown, mode, closing;
    float swing, target;
    uint32_t groups[8];
} NbDoorState;
typedef struct NbRoomState {
    int used, id;
    long at;
    uint32_t groups[8];
    NbDoorState doors[ROOM_DOORS];
    int nplaced;
    NbPlacedState placed[PLACED_MAX];
    int have_vases;
    RoomVases vases;
} NbRoomState;
static NbRoomState sNbState[NB_STATE_MAX];

static NbRoomState *nb_state(int id, int make) {
    int i, free_slot = -1;

    if (id < 0) {
        return NULL;
    }
    for (i = 0; i < NB_STATE_MAX; i++) {
        if (sNbState[i].used && sNbState[i].id == id) {
            return &sNbState[i];
        }
        if (!sNbState[i].used && free_slot < 0) {
            free_slot = i;
        }
    }
    if (!make || free_slot < 0) {
        return NULL;
    }
    memset(&sNbState[free_slot], 0, sizeof(sNbState[free_slot]));
    sNbState[free_slot].used = 1;
    sNbState[free_slot].id = id;
    return &sNbState[free_slot];
}

static const char *nb_state_placed_name(const NbPlacedState *p) {
    char *n = (char *)p->name;

    n[sizeof(p->name) - 1] = 0;
    return n;
}

/* Seamless is on in the headset with the option set; HGA_SEAM_FLAT=1 turns it on in the flat-screen game too
 * (a debugging aid: stills of the doorways through --hidden --eval and screenshot) */
static int seam_on(void) {
    static int env = -1;

    if (env < 0) {
        env = getenv("HGA_SEAM_FLAT") != NULL;
    }
    /* The desktop VR test (main.c --vr-desktop, $HGA_VR_DESKTOP) is for the seamless work: it turns
     * the layer on as a headset session with Room loading = Seamless does - and unconditionally, so
     * the mode cannot come up with the layer off because the saved option says Original (that option
     * is a headset choice, and a desktop session does not write it). --flat and a headset keep
     * exactly what they had. */
    return env || vr_desktop_active() || (vr_active() && gVrOptions.room_loading);
}

/* one line to the console (and the log) */
static void slog(const char *fmt, ...) {
    char line[512];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    fprintf(stderr, "%s", line);
}

/* a 3x4 matrix's linear part on a direction (no translation) */
static Vec3 turn_vec(const Mat4 *m, Vec3 v) {
    return vec3(m->m[0] * v.x + m->m[4] * v.y + m->m[8] * v.z,
                m->m[1] * v.x + m->m[5] * v.y + m->m[9] * v.z,
                m->m[2] * v.x + m->m[6] * v.y + m->m[10] * v.z);
}

/* `yaw` (0 along +z: an actor's heading) turned by m's linear part */
static float turn_yaw(const Mat4 *m, float yaw) {
    Vec3 v = turn_vec(m, vec3(sinf(yaw), 0.0f, cosf(yaw)));

    return atan2f(v.x, v.z);
}

static float wrap_angle(float a) {
    return atan2f(sinf(a), cosf(a));
}

/* the camera yaw whose forward (sin, -cos) is `v`: the change a handover makes to sAlign */
static float camera_yaw_of(Vec3 v) {
    return atan2f(v.x, -v.z);
}

static int base_of(int room);

/* the pair file: `ST_001 2 ST_002 2`, one a line */
static void pairs_load(void) {
    uint8_t *data;
    size_t size = 0, i, ln = 0;
    char line[256];
    int missing = 0;

    if (sPairsLoaded) {
        return;
    }
    sPairsLoaded = 1;
    roomlayout_load_if_needed();
    data = files_read("PROPS/seamless.txt", &size);
    if (data == NULL) {
        missing = 1;
    }
    if (data != NULL) {
        for (i = 0; i <= size; i++) {
            char c = i < size ? (char)data[i] : '\n';

            if (c == '\n' || c == '\r') {
                char na[16], nb[16];
                int ea, eb, a, b;

                line[ln] = 0;
                ln = 0;
                if (c == '\r' && i + 1 < size && data[i + 1] == '\n') {
                    i++;
                }
                if (sscanf(line, "%15s %d %15s %d", na, &ea, nb, &eb) != 4) {
                    continue;
                }
                a = roomlayout_room_id(na);
                b = roomlayout_room_id(nb);
                if (a < 0 || b < 0 || ea < 0 || ea >= ROOM_EXITS || eb < 0 || eb >= ROOM_EXITS) {
                    fprintf(stderr, "seamless: pair %s %d - %s %d skipped (bad names or exits)\n",
                            na, ea, nb, eb);
                    continue;
                }
                if (sPairN >= SEAMLESS_PAIRS_MAX) {
                    continue;
                }
                if (!roomlayout_get(a, NULL) || !roomlayout_get(b, NULL)) {
                    fprintf(stderr, "seamless: pair %s %d - %s %d skipped (not in the layout, or a check)\n",
                            na, ea, nb, eb);
                    continue;
                }
                sPair[sPairN++] = (SeamlessPair){base_of(a), ea, base_of(b), eb, NULL};   /* (a family's root) */
            } else if (ln + 1 < sizeof(line)) {
                line[ln++] = c;
            }
        }
        free(data);
    }
    if (missing) {
        fprintf(stderr, "seamless: no PROPS/seamless.txt\n");
    }
    /* the seams (PROPS/seams.txt): each line is a seam and a seamless pair; a pair in both files
     * is the seam */
    seam_load_if_needed();
    for (ln = 0; (int)ln < seam_count(); ln++) {
        const Seam *s = seam_at((int)ln);
        int k, have = 0;

        if (s->layout && (!roomlayout_get(s->a, NULL) || !roomlayout_get(s->b, NULL))) {
            fprintf(stderr, "seam: ST_%03X %d - ST_%03X %d skipped (a layout line, and not in the layout)\n",
                    s->a, s->ea, s->b, s->eb);
            continue;
        }
        for (k = 0; k < sPairN; k++) {
            int sa = base_of(s->a), sb = base_of(s->b);

            if ((sPair[k].a == sa && sPair[k].exit_a == s->ea && sPair[k].b == sb && sPair[k].exit_b == s->eb) ||
                (sPair[k].a == sb && sPair[k].exit_a == s->eb && sPair[k].b == sa && sPair[k].exit_b == s->ea)) {
                if (!(sPair[k].a == sa && sPair[k].exit_a == s->ea)) {   /* (listed the other way round: the frames' A side is ours) */
                    SeamlessPair r = {sPair[k].b, sPair[k].exit_b, sPair[k].a, sPair[k].exit_a, NULL};

                    sPair[k] = r;
                }
                sPair[k].seam = s->layout ? NULL : s;
                have = 1;
            }
        }
        if (!have && sPairN < SEAMLESS_PAIRS_MAX) {
            sPair[sPairN++] = (SeamlessPair){base_of(s->a), s->ea, base_of(s->b), s->eb, s->layout ? NULL : s};
        }
    }
    fprintf(stderr, "seamless: %d doorway pair(s)\n", sPairN);
}

/* the room a story version stands for, down the chain (ST_030 is a variant of ST_02F, the same
 * place as ST_028): the pairs name any of a family, so both sides are taken to the root */
static int base_of(int room) {
    int i;

    for (i = 0; i < 8; i++) {
        int base = roomlayout_base_id(room);

        if (base < 0 || base == room) {
            break;
        }
        room = base;
    }
    return room;   /* (a seam's room need not be in the layout) */
}

/* T from `from_room`'s space into `to_room`'s over a pair: the seam's frames, else the layout's
 * matrices */
static int pair_matrix(const SeamlessPair *p, int from_is_a, int from_room, int to_room, Mat4 *T) {
    if (p->seam != NULL) {
        return seam_transform(p->seam, from_is_a, T);
    }
    return roomlayout_between(from_room, to_room, T);
}

/* the pair matrix from `from` to `to`, whether or not that seam is in the active set now */
static int seam_transform_between(int from, int to, Mat4 *T) {
    int i, a, b;

    if (!seam_on() || from < 0 || to < 0 || from == to || T == NULL) {
        return 0;
    }
    a = base_of(from);
    b = base_of(to);
    if (a == b) {
        return 0;
    }
    pairs_load();
    for (i = 0; i < sPairN; i++) {
        const SeamlessPair *p = &sPair[i];

        if (p->a == a && p->b == b) {
            return pair_matrix(p, 1, from, to, T);
        }
        if (p->b == a && p->a == b) {
            return pair_matrix(p, 0, from, to, T);
        }
    }
    return 0;
}

/* 1 if `from` and `to` are the two sides of a seam pair the layer can hand over between. The
 * base-game door placements ask this before putting a body at an exit spot: on a seam doorway the
 * body reaches the next room on foot instead. 0 in Original mode. */
int roomseamless_seam_between(int from, int to) {
    Mat4 T;

    return seam_transform_between(from, to, &T);
}

int roomseamless_on(void) {
    return seam_on();
}

/* The gate's own state, from what its scripts have applied: open 1, shut 0. ST_001 shows the
 * open / shut gate parts (groups $15 / $16); ST_002 shows its open part (group $1B). Until one
 * is shown it is treated as shut, so the asset's default cage place cannot open it early. A shut
 * gate keeps the gateway closed and its box solid, as the original room's story has it. Only the
 * courtyard's lever gate (exit 2 of ST_001 and ST_002) has a state: any other seam is open. */
static int gateway_open(const Room *r, int exit) {
    uint32_t open_part, shut_part, gate_open_part;
    int base;

    if (r == NULL) {
        return -1;
    }
    base = base_of(r->id);
    if ((base != 1 && base != 2) || exit != 2) {
        return 1;
    }
    open_part = (r->groups[21 >> 5] >> (21 & 31)) & 1u;       /* ST_001, open */
    shut_part = (r->groups[22 >> 5] >> (22 & 31)) & 1u;       /* ST_001, shut */
    gate_open_part = (r->groups[27 >> 5] >> (27 & 31)) & 1u;  /* ST_002, open */
    if (open_part || gate_open_part) {
        return 1;
    }
    if (shut_part) {
        return 0;
    }
    /* (before the place's came-in has shown one of the gate parts: keep it shut, not open by
     * an asset's default cage or part position) */
    return 0;
}

/* a door in the exit that is swung shut: no way through, and nothing to see through */
static float door_swing(const Room *r, int exit) {
    if (r == NULL || exit < 0 || exit >= ROOM_DOORS || !r->doors[exit].present || !r->doors[exit].shown) {
        return 1000.0f;   /* (no door: as open as can be) */
    }
    return fabsf(r->doors[exit].swing);
}

/* the opening can be walked through: its leaf swung wide enough and its gate (if any) open */
static int opening_open(const Room *r, int exit) {
    return r != NULL && gateway_open(r, exit) == 1 && door_swing(r, exit) >= SEAMLESS_DOOR_OPEN;
}

/* a draw's own box: the vertices its run uses (the room mesh's v, not the moving batches') */
static int draw_box(const Room *r, const MeshDraw *d, Vec3 *lo, Vec3 *hi) {
    int i;

    if (r == NULL || d == NULL || r->mesh.v == NULL || d->count <= 0 || d->first < 0 ||
        (size_t)d->first + (size_t)d->count > (size_t)r->mesh.nv) {
        return 0;
    }
    *lo = *hi = vec3(r->mesh.v[d->first].x, r->mesh.v[d->first].y, r->mesh.v[d->first].z);
    for (i = d->first + 1; i < d->first + d->count; i++) {
        const MeshVertex *v = &r->mesh.v[i];

        lo->x = v->x < lo->x ? v->x : lo->x;  hi->x = v->x > hi->x ? v->x : hi->x;
        lo->y = v->y < lo->y ? v->y : lo->y;  hi->y = v->y > hi->y ? v->y : hi->y;
        lo->z = v->z < lo->z ? v->z : lo->z;  hi->z = v->z > hi->z ? v->z : hi->z;
    }
    return 1;
}

/* A doorway's void shell: what the original draws in a doorway to hide the room that is not
 * loaded behind it. Always drawn (part 0, group 0) and never textured - a box of a few triangles,
 * or a flat panel - whatever colour the room's light makes it (white, black, brown). The one
 * textured kind is an open 8-triangle box 30..70 across. A room that has a dozen such draws is
 * something else (a stage, not doorways): none of its are taken for shells. */
static int void_shell(const Room *r, const MeshDraw *d) {
    Vec3 lo, hi;
    int tris, big_dims;

    if (d == NULL || d->part != MESH_SOLID || d->group != 0 || !draw_box(r, d, &lo, &hi)) {
        return 0;
    }
    tris = d->count / 3;
    big_dims = (hi.x - lo.x >= 15.0f) + (hi.y - lo.y >= 15.0f) + (hi.z - lo.z >= 15.0f);
    if (d->texture < 0) {
        return tris >= 2 && tris <= 32 && big_dims >= 2 && hi.y - lo.y >= 15.0f;   /* (stands up: a flat floor patch is not one) */
    }
    return tris == 8 && hi.x - lo.x >= 30.0f && hi.y - lo.y >= 30.0f && hi.z - lo.z >= 30.0f &&
           hi.x - lo.x <= 70.0f && hi.y - lo.y <= 70.0f && hi.z - lo.z <= 70.0f;
}

/* which of a room's draws are void shells, worked out once per room (the draw asks for every run
 * of every layer of every eye) */
#define VOID_CACHE 12
static struct VoidMask {
    const Room *r;
    int id, nd;
    uint8_t *hide;
} sVoid[VOID_CACHE];
static int sVoidNext;

static const uint8_t *void_mask(const Room *r) {
    int i, n = 0;
    struct VoidMask *m = NULL;

    for (i = 0; i < VOID_CACHE; i++) {
        if (sVoid[i].r == r && sVoid[i].hide != NULL) {
            m = &sVoid[i];
            break;
        }
    }
    if (m != NULL && m->id == r->id && m->nd == r->mesh.nd) {
        return m->hide;
    }
    if (m == NULL) {
        m = &sVoid[sVoidNext];
        sVoidNext = (sVoidNext + 1) % VOID_CACHE;
    }
    free(m->hide);
    m->hide = calloc((size_t)(r->mesh.nd > 0 ? r->mesh.nd : 1), 1);
    m->r = r;
    m->id = r->id;
    m->nd = r->mesh.nd;
    if (m->hide == NULL) {
        return NULL;
    }
    for (i = 0; i < r->mesh.nd; i++) {
        m->hide[i] = (uint8_t)void_shell(r, &r->mesh.d[i]);
        n += m->hide[i];
    }
    if (n > 12) {
        memset(m->hide, 0, (size_t)r->mesh.nd);   /* (a stage, not doorways) */
        n = 0;
    }
    if (n > 0) {
        slog("seamless: ST_%03X: %d doorway void shell(s) not drawn\n", r->id, n);
    }
    return m->hide;
}
static int doorway_build(int room_id, int exit, Doorway *d) {
    Room *r = &gEngine.room;
    Vec3 out, in, passage, pn;
    int tri_out, tri_in, area = -1, kind = -1;
    float len;

    if (r->id != room_id || exit < 0 || exit >= ROOM_EXITS) {
        return 0;
    }
    tri_out = exit_spot(r, &gEngine.world, exit, 0, &out);
    tri_in = exit_spot(r, &gEngine.world, exit, 1, &in);
    if (tri_out < 0 || tri_in < 0) {
        return 0;
    }
    /* The spots (rooms.md, Doors_NavSpot): `out` (0) is 4 inside this room from its door, `in` (1)
     * is 12 beyond it, on the other room's side. The way through is out -> in (as main.c's
     * doorway_faded takes it); the middle of the two is a point both rooms agree on when the
     * layout places them. */
    passage = vec3(in.x - out.x, 0.0f, in.z - out.z);
    len = vec3_len(passage);
    if (len < 0.001f) {
        return 0;
    }
    pn = vec3_scale(passage, 1.0f / len);
    d->height = DOORWAY_HEIGHT;
    d->frame = 0;
    d->centre = vec3((out.x + in.x) * 0.5f, out.y, (out.z + in.z) * 0.5f);
    d->normal = pn;
    d->tangent = vec3(-pn.z, 0.0f, pn.x);
    d->halfwidth = 16.0f;
    if (room_id >= 0 && room_id < WORLD_ROOMS) {
        area = gEngine.world.exits[room_id][exit].camera & 0xFFFF;
        if (area >= 0 && area < 0xFFFF) {
            kind = area_kind(r, area);
        }
    }
    if (exit < ROOM_DOORS && r->doors[exit].present) {
        const RoomDoor *door = &r->doors[exit];

        d->centre = door->stand;
        /* (the leaf's line across its turn; the normal below is taken across it, into the room
         * beyond: the way the out - in spots say) */
        d->tangent = vec3(cosf(door->rot.y), 0.0f, -sinf(door->rot.y));
        d->halfwidth = 6.0f;   /* (the leaf is 12 wide) */
    } else if (kind == 0) {   /* a gate: its own line */
        Vec3 a, b;

        if (area_corner(r, area, 0, &a) && area_corner(r, area, 1, &b)) {
            Vec3 t = vec3(b.x - a.x, 0.0f, b.z - a.z);
            float l = vec3_len(t);

            if (l > 0.001f) {
                d->centre = vec3((a.x + b.x) * 0.5f, a.y, (a.z + b.z) * 0.5f);
                d->tangent = vec3_scale(t, 1.0f / l);
                d->halfwidth = l * 0.5f;
            }
        }
    } else if (kind == 1) {   /* a box area: its edge most square across the way through */
        Vec3 c[4];
        int k, n = 0, best = -1;
        float best_score = 2.0f, half = 0.0f;

        for (k = 0; k < 4; k++) {
            if (area_corner(r, area, k, &c[k])) {
                n++;
            }
        }
        for (k = 0; k < n; k++) {
            Vec3 e = vec3(c[(k + 1) % n].x - c[k].x, 0.0f, c[(k + 1) % n].z - c[k].z);
            float l = vec3_len(e);
            float score;

            if (l < 0.001f) {
                continue;
            }
            score = fabsf(vec3_dot(vec3_scale(e, 1.0f / l), pn));
            if (score < best_score) {
                best_score = score;
                best = k;
            }
        }
        if (best >= 0) {
            Vec3 e = vec3(c[(best + 1) % n].x - c[best].x, 0.0f, c[(best + 1) % n].z - c[best].z);

            d->tangent = vec3_norm(e);
            for (k = 0; k < n; k++) {
                float along = fabsf(vec3_dot(vec3_sub(c[k], d->centre), d->tangent));

                half = along > half ? along : half;
            }
            d->halfwidth = half;
        }
    }
    /* the normal is across the tangent and points the way through, into the other room */
    d->normal = vec3(-d->tangent.z, 0.0f, d->tangent.x);
    if (vec3_dot(d->normal, pn) < 0.0f) {
        d->normal = vec3_scale(d->normal, -1.0f);
    }
    d->centre.y = out.y;
    return 1;
}

/* one side of a pair as a doorway line in the played room: the seam's own frame, else worked out */
static int doorway_make(int room_id, const SeamlessPair *p, int is_a, Doorway *d) {
    int exit = is_a ? p->exit_a : p->exit_b;

    if (p->seam != NULL) {
        /* a seam's own measured frame: the opening's middle, its way out, its size */
        const SeamFrame *f = seam_frame(p->seam, is_a);

        d->centre = f->p;
        d->normal = vec3(sinf(f->yaw), 0.0f, cosf(f->yaw));
        d->tangent = vec3(-d->normal.z, 0.0f, d->normal.x);
        d->halfwidth = f->width * 0.5f;
        d->height = f->height;
        d->frame = 1;
        return 1;
    }
    return doorway_build(room_id, exit, d);
}

/* ---- the played room's seams ---- */

/* each doorway of the played room that a pair joins, with its line and its transforms (rebuilt
 * when a room is loaded: the lines come from its nav, its doors and its areas) */
/* S4: the base floor marks a doorway's own triangles blocked (characters never walked through
 * the original's doors). A live seam is walked, so clear every blocking bit on the triangles
 * around that seam's line, on both sides. This is done only for active seam pairs, never for
 * the other doors of a room. */
#define SEAM_WALK_CLEAR (8u | 0x10u | 0x20u | 0x40u | 0x80u | 0x200u | 0x4000u | 0x20000u | \
                         0x40000u | 0x80000u | 0x1000000u | 0x4000000u | 0x8000000u |         \
                         0x10000000u | 0x20000000u)
static void seam_clear_room(Room *r, Vec3 c, Vec3 n, Vec3 tangent, float half) {
    int i;

    if (r == NULL || r->nav.tris == NULL || vec3_len(n) < 0.5f || vec3_len(tangent) < 0.5f ||
        half <= 0.0f) {
        return;
    }
    for (i = 0; i < r->nav.ntris; i++) {
        NavTri *t = &r->nav.tris[i];
        Vec3 p = navmesh_center(&r->nav, i);
        float depth = fabsf(vec3_dot(vec3_sub(p, c), n));
        float lateral = fabsf(vec3_dot(vec3_sub(p, c), tangent));

        if (depth <= 12.0f && lateral <= half + 4.0f) {
            t->flags &= ~SEAM_WALK_CLEAR;
        }
    }
}
static void seam_clear_current(Engine *e) {
    int i;

    for (i = 0; i < sActN; i++) {
        seam_clear_room(&e->room, sAct[i].line.centre, sAct[i].line.normal,
                        sAct[i].line.tangent, sAct[i].line.halfwidth);
    }
}

static void actives_refresh(Engine *e) {
    int i;

    if (sActRoom == e->room.id) {
        return;
    }
    sActRoom = e->room.id;
    sActN = 0;
    sDropN = 0;
    if (sNbNextLoad < e->ticks + SEAMLESS_LOAD_AFTER) {
        sNbNextLoad = e->ticks + SEAMLESS_LOAD_AFTER;
    }
    pairs_load();
    for (i = 0; i < sPairN && sActN < SEAM_ACT_MAX; i++) {
        const SeamlessPair *p = &sPair[i];
        int base = base_of(e->room.id), is_a = p->a == base;
        ActiveSeam *s = &sAct[sActN];

        if (p->a != base && p->b != base) {
            continue;
        }
        memset(s, 0, sizeof(*s));
        s->pair = p;
        s->is_a = is_a;
        s->my_exit = is_a ? p->exit_a : p->exit_b;
        s->other_exit = is_a ? p->exit_b : p->exit_a;
        {
            /* the room the game's own graph sends this exit to now (a story version of the pair's
             * room, as the story stands): it must be the pair's room, at the pair's exit - else
             * this doorway is not what the pair says, and the old way out is kept for it */
            int to_exit = -1, next = world_exit_leads(&e->world, e->room.id, s->my_exit, &to_exit);
            int want = is_a ? p->b : p->a;

            if (next < 0 || base_of(next) != want || to_exit != s->other_exit) {
                drop_note(s->my_exit, "the game's graph leads to ST_%03X exit %d now, not the pair's ST_%03X exit %d", next < 0 ? 0 : next, to_exit, want, s->other_exit);
                slog("seamless: ST_%03X exit %d: the game's graph leads to ST_%03X exit %d, not the pair's ST_%03X exit %d: "
                     "left to the old way out\n", e->room.id, s->my_exit, next < 0 ? 0 : next, to_exit, want,
                     s->other_exit);
                continue;
            }
            s->other = next;
        }
        if (!doorway_make(e->room.id, p, is_a, &s->line)) {
            drop_note(s->my_exit, "no doorway line could be worked out (no exit spots)");
            slog("seamless: ST_%03X exit %d: no doorway line (no spots): left to the old way out\n", e->room.id,
                 s->my_exit);
            continue;
        }
        s->t_ok = pair_matrix(p, is_a, e->room.id, s->other, &s->t_ab) &&
                  pair_matrix(p, !is_a, s->other, e->room.id, &s->t_ba);
        if (!s->t_ok) {
            drop_note(s->my_exit, "no transform to ST_%03X", s->other);
            slog("seamless: ST_%03X exit %d: no transform to ST_%03X: left to the old way out\n", e->room.id,
                 s->my_exit, s->other);
            continue;
        }
        slog("seamless: ST_%03X exit %d -> ST_%03X exit %d (%s): centre %.1f %.1f %.1f normal %.3f %.3f width %.1f "
             "height %.1f\n",
             e->room.id, s->my_exit, s->other, s->other_exit, s->line.frame ? "frame" : "auto", s->line.centre.x,
             s->line.centre.y, s->line.centre.z, s->line.normal.x, s->line.normal.z, s->line.halfwidth * 2.0f,
             s->line.height);
        sActN++;
    }
    seam_clear_current(e);
}

static ActiveSeam *act_for_exit(int exit) {
    int i;

    for (i = 0; i < sActN; i++) {
        if (sAct[i].my_exit == exit) {
            return &sAct[i];
        }
    }
    return NULL;
}

static Room *nb_find(int id);
static void seam_clear_neighbours(Engine *e) {
    int i;

    for (i = 0; i < sActN; i++) {
        Room *nb = nb_find(sAct[i].other);

        if (nb != NULL && sAct[i].t_ok) {
            Vec3 c = mat4_point(&sAct[i].t_ab, sAct[i].line.centre);
            Vec3 n = vec3_norm(turn_vec(&sAct[i].t_ab, sAct[i].line.normal));
            Vec3 tangent = vec3_norm(turn_vec(&sAct[i].t_ab, sAct[i].line.tangent));

            seam_clear_room(nb, c, n, tangent, sAct[i].line.halfwidth);
        }
    }
}

static Room *nb_find(int id) {
    int i;

    for (i = 0; i < SEAM_ACT_MAX; i++) {
        if (sNb[i].id == id && id >= 0) {
            return &sNb[i];
        }
    }
    return NULL;
}

static void nb_free_all(const char *why) {
    int i;

    for (i = 0; i < SEAM_ACT_MAX; i++) {
        if (sNb[i].id >= 0) {
            slog("seamless: freed ST_%03X (drawing alone: %s)\n", sNb[i].id, why);
            hide_actors_in_room(sNb[i].id, why);
            room_free_view(&sNb[i]);
        }
        sNb[i].id = -1;
    }
}

/* the other rooms of the played room's seams kept in step: those no seam leads to now are freed,
 * and one missing is loaded (one a tick: the nearest doorway first) */
static void neighbours_update(Engine *e) {
    int i, best = -1;
    float best_d = 1e30f;
    HBody *b = hactor_body(gCamDir.player);

    for (i = 0; i < SEAM_ACT_MAX; i++) {
        int k, needed = 0;

        if (sNb[i].id < 0) {
            continue;
        }
        for (k = 0; k < sActN; k++) {
            needed |= sAct[k].other == sNb[i].id;
        }
        if (!needed) {
            slog("seamless: freed ST_%03X (drawing alone: no seam of ST_%03X leads there)\n", sNb[i].id, e->room.id);
            hide_actors_in_room(sNb[i].id, "no seam leads there");
            room_free_view(&sNb[i]);
            sNb[i].id = -1;
        }
    }
    /* S2: a room kept beside the played one keeps living - its objects and doors step in
     * `room_tick` below (a hanging thing swings, the ladle turns in step with the hands), and a
     * room's script re-issues its objects' animations on entry: `placed_anim` keeps a track that is
     * already running, so entering does not put the ladle out of step with the figure. */
    if (e->ticks < sNbNextLoad) {
        return;   /* (a load is about 4 ms: not in the tick of a crossing, and one at a time) */
    }
    for (i = 0; i < sActN; i++) {
        float d;

        if (nb_find(sAct[i].other) != NULL) {
            continue;
        }
        if (b != NULL && b->has) {
            Vec3 p = vec3(b->pos[0], b->pos[1], b->pos[2]);

            d = vec3_len(vec3_sub(p, sAct[i].line.centre));
        } else {
            d = 0.0f;
        }
        if (d < best_d && d <= SEAMLESS_LOAD_REACH) {
            best_d = d;
            best = i;
        }
    }
    if (best >= 0) {
        Uint64 t0 = SDL_GetPerformanceCounter();
        int slot, ok, other = sAct[best].other;

        for (slot = 0; slot < SEAM_ACT_MAX && sNb[slot].id >= 0; slot++) {
        }
        if (slot >= SEAM_ACT_MAX) {
            return;
        }
        ok = room_load_live(&sNb[slot], other);
        if (ok) {
            room_look_parse(&sNb[slot], &sNbLook[slot]);
            loot_spawn_room(other, &sNb[slot]);   /* (its sparkles, from the catalog and the facts) */
            seam_clear_neighbours(e);
        }
        slog("seamless: neighbour ST_%03X %s in %.1f ms (beside ST_%03X)\n", other, ok ? "ready" : "FAILED",
             (double)(SDL_GetPerformanceCounter() - t0) * 1000.0 / (double)SDL_GetPerformanceFrequency(),
             e->room.id);
        sNbNextLoad = e->ticks + SEAMLESS_LOAD_GAP;
        if (!ok) {
            sNb[slot].id = -1;
            /* (not tried again for this room: its seam is left to the old way out) */
            memmove(&sAct[best], &sAct[best + 1], (size_t)(sActN - best - 1) * sizeof(ActiveSeam));
            sActN--;
        }
    }
}

/* each room's matrix into one common space, for the handover's "she did not move" check: the
 * layout's for a layout pair; for a seam the `from` room's own space and the `to` room's put
 * into it by T */
static int world_pair(const ActiveSeam *s, int from, int to, Mat4 *wf, Mat4 *wt) {
    if (s->pair->seam != NULL) {
        *wf = mat4_identity();
        return seam_mat4_inverse(&s->t_ab, wt);
    }
    return roomlayout_get(from, wf) && roomlayout_get(to, wt);
}

/* ---- the handover ---- */

/* S4: any body placement over 2 units in one go (or into another owner room) is reported with
 * the word that asked for it. The body's own walk does not call this; the seam conversion marks
 * itself `seam-convert` and is ignored. */
static void live_move_note(int id, const char *why, int room_before, const float before[3]) {
    HBody *b = hactor_body(id);
    const char *name = hactor_name(id);
    float dx, dy, dz, dist;

    if (b == NULL || !b->has || id == gCamDir.player || (name != NULL && strncmp(name, "hewie", 5) == 0)) {
        return;
    }
    if (why != NULL && strcmp(why, "seam-convert") == 0) {
        return;
    }
    if (room_before < 0) {
        return;   /* (the body's first place: it was nowhere before, so nothing jumped - and the
                   * zero place a fresh body holds is not a place it stood) */
    }
    dx = b->pos[0] - before[0];
    dy = b->pos[1] - before[1];
    dz = b->pos[2] - before[2];
    dist = sqrtf(dx * dx + dy * dy + dz * dz);
    if (dist <= 2.0f && room_before == b->room) {
        return;
    }
    if (id >= 0 && id < HACTOR_MAX) {
        sPlacedTick[id] = gEngine.ticks == 0 ? 1 : gEngine.ticks;
    }
    slog("live-jump: frame=%ld id=%d name=%s why=%s owner=ST_%03X->ST_%03X "
         "before=(%.2f %.2f %.2f) after=(%.2f %.2f %.2f) dist=%.2f tri=%d\n",
         (long)gEngine.ticks, id, name != NULL ? name : "?", why != NULL ? why : "?",
         room_before, b->room, before[0], before[1], before[2], b->pos[0], b->pos[1], b->pos[2],
         dist, b->tri);
    /* a placement that moves the body far or into another room must not ease the legs across the
     * old floor: start them afresh at the new body height */
    if (dist > 2.0f || room_before != b->room) {
        Actor *a = actor_of_hactor(id);

        if (a != NULL) {
            actor_cut(a);
        }
    }
}

void roomseamless_reset(void) {
    int i;

    hactor_set_move_hook(live_move_note);
    if (sInit) {
        nb_free_all("a new game");
    }
    for (i = 0; i < SEAM_ACT_MAX; i++) {
        sNb[i].id = -1;
    }
    sInit = 1;
    sPending = 0;
    sExitFrom = -1;
    memset(sLiveHold, 0, sizeof(sLiveHold));
    memset(sLiveHoldAt, 0, sizeof(sLiveHoldAt));
    memset(sForceHide, 0, sizeof(sForceHide));
    memset(sBoundModel, 0, sizeof(sBoundModel));   /* (every behaviour says its model again as it loads) */
    memset(sLiveStep, 0, sizeof(sLiveStep));       /* (S4: no step is remembered across a new game) */
    memset(sCrossTick, 0, sizeof(sCrossTick));
    memset(sCrossTo, 0, sizeof(sCrossTo));
    memset(sPlacedTick, 0, sizeof(sPlacedTick));
    sDoorTargetExit = -1;
    memset(sTraceSkip, 0, sizeof(sTraceSkip));
    memset(sTraceLastRoom, 0xFF, sizeof(sTraceLastRoom));   /* (-1: a fresh first place) */
    for (i = 0; i < FOLLOW_MAX; i++) {
        sFollow[i].used = 0;
    }
    sArrivalTaken = sHewieTaken = 0;
    sCooldownUntil = 0;
    sLoadTimed = 0;
    sActRoom = -1;
    sActN = 0;
    sSuppressedRoom = -1;
    sSuppressedMask = 0;
    sRoomEpoch = 0;
    sCtxEpoch = 0;
    sCtxAnnounced = -1;
    sCtxRefusedRoom = -1;
    sCtxRefusedAt = 0;
    memset(sDoorStopAt, 0, sizeof(sDoorStopAt));
    memset(sDoorStopExit, 0, sizeof(sDoorStopExit));
    sCtxBlockersN = 0;
    sCtxBlockersHeld = 0;
    memset(sCtxBlockers, 0, sizeof(sCtxBlockers));
    sSwapPending = 0;
    sGoDeferred = 0;
    sGoStarted = 0;
    sGoExit = -1;
    memset(&sSwapBefore, 0, sizeof(sSwapBefore));
}

void roomseamless_room_state_save(const Room *r) {
    NbRoomState *st;
    int i;

    if (!seam_on() || r == NULL || r->id < 0) {
        return;
    }
    st = nb_state(r->id, 1);
    if (st == NULL) {
        return;
    }
    st->at = gEngine.ticks;
    memcpy(st->groups, r->groups, sizeof(st->groups));
    for (i = 0; i < ROOM_DOORS; i++) {
        const RoomDoor *d = &r->doors[i];

        st->doors[i].shown = d->shown;
        st->doors[i].mode = d->mode;
        st->doors[i].closing = d->closing;
        st->doors[i].swing = d->swing;
        st->doors[i].target = d->target;
        memcpy(st->doors[i].groups, d->groups, sizeof(st->doors[i].groups));
    }
    st->nplaced = r->placed.n < PLACED_MAX ? r->placed.n : PLACED_MAX;
    for (i = 0; i < st->nplaced; i++) {
        const Placed *p = &r->placed.p[i];
        NbPlacedState *s = &st->placed[i];

        memcpy(s->name, p->name, sizeof(s->name));
        s->name[sizeof(s->name) - 1] = 0;
        s->shown = p->shown;
        s->loop = p->loop;
        s->paused = p->paused;
        s->hiding_leaf = p->hiding_leaf;
        s->alpha = p->alpha;
        s->rot = p->rot;
        s->pos = p->pos;
        s->frame = p->frame;
        s->has_keys = p->keys != NULL;
        s->follow = p->follow;
        memcpy(s->words, p->words, sizeof(s->words));
        s->morph_a = p->morph_a;
        s->morph_b = p->morph_b;
        s->morph_t = p->morph_t;
    }
    if (r == &gEngine.room) {
        room_vases_stash((Room *)r);
    }
    st->have_vases = r->vases.saved;
    if (st->have_vases) {
        st->vases = r->vases;
    }
    slog("neighbour: ST_%03X snapshot saved (%d placed, vases %d)\n", r->id, st->nplaced, st->have_vases);
}

void roomseamless_room_state_restore(Room *r) {
    NbRoomState *st;
    int i, restored = 0;

    if (r == NULL || r->id < 0) {
        return;
    }
    st = nb_state(r->id, 0);
    if (st == NULL) {
        /* A room this session has not been in: leave the asset defaults. The one known story
         * position is the courtyard gate cage ("ori"): if the gate is open from the played side,
         * it is drawn raised, not shut in the opening. No room script runs. */
        if (base_of(r->id) == 2 && base_of(gEngine.room.id) == 1) {
            Placed *cage = placed_named(&r->placed, "ori");

            if (cage != NULL) {
                int open = gateway_open(&gEngine.room, 2) == 1;

                cage->pos.y = open ? 37.978f : 11.0f;   /* (the script's cage-set heights) */
                slog("neighbour: ST_%03X unvisited; 'ori' at y %.2f (gate %s)\n", r->id, cage->pos.y,
                     open ? "open" : "shut");
            }
        }
        slog("neighbour: ST_%03X has not been visited this session: asset defaults, no room script\n", r->id);
        return;
    }
    memcpy(r->groups, st->groups, sizeof(r->groups));
    for (i = 0; i < ROOM_DOORS; i++) {
        RoomDoor *d = &r->doors[i];
        const NbDoorState *s = &st->doors[i];

        d->shown = s->shown;
        d->mode = s->mode;
        d->closing = s->closing;
        d->swing = s->swing;
        d->target = s->target;
        memcpy(d->groups, s->groups, sizeof(d->groups));
    }
    for (i = 0; i < st->nplaced; i++) {
        const NbPlacedState *s = &st->placed[i];
        Placed *p = placed_named(&r->placed, nb_state_placed_name(s));

        if (p == NULL) {
            continue;   /* (a story version may have a different set: skip, do not guess) */
        }
        p->shown = s->shown;
        p->loop = s->loop;
        p->hiding_leaf = s->hiding_leaf;
        p->alpha = s->alpha;
        p->rot = s->rot;
        p->pos = s->pos;
        p->frame = s->frame;
        p->follow = s->follow;   /* (S2: it follows again after a free and a restore, as it did before) */
        memcpy(p->words, s->words, sizeof(p->words));
        p->morph_a = s->morph_a - 1;   /* (force placed_tick to rebuild the morph this tick) */
        p->morph_b = s->morph_b;
        p->morph_t = s->morph_t;
        if (s->has_keys) {
            placed_anim(&r->placed, p, 0, s->loop);
            if (p->keys != NULL) {
                placed_frame_set_f(&r->placed, p, (float)s->frame);
                p->paused = s->paused;   /* (a looping decoration goes on from its frame) */
            }
        } else {
            p->keys = NULL;
            p->paused = s->paused;
        }
        restored++;
    }
    if (st->have_vases) {
        room_vases_adopt(r, &st->vases);
    }
    slog("neighbour: ST_%03X snapshot restored (%d of %d placed, groups %08X %08X)\n", r->id, restored,
         st->nplaced, r->groups[0], r->groups[1]);
}

Room *roomseamless_room(int id) {
    int i;

    nb_ensure();
    if (id < 0) {
        return NULL;
    }
    if (gEngine.room.id == id) {
        return &gEngine.room;
    }
    for (i = 0; i < SEAM_ACT_MAX; i++) {
        if (sNb[i].id == id) {
            return &sNb[i];
        }
    }
    return NULL;
}

int roomseamless_is_neighbour(int id) {
    int i;

    nb_ensure();
    for (i = 0; i < SEAM_ACT_MAX; i++) {
        if (sNb[i].id == id) {
            return 1;
        }
    }
    return 0;
}

static int go_handover(int exit, int deliver_now) {
    Engine *e = &gEngine;
    HBody *b;
    ActiveSeam *s;
    Cell arg;
    int kind;
    int owner_before;
    Vec3 pos_before;

    if (!seam_on()) {
        return 0;
    }
    if (sGoStarted) {
        /* (a script began it: the crossing point completes that same handover, not another) */
        if (!deliver_now) {
            return 0;
        }
        exit = sGoExit;
        s = act_for_exit(exit);
    } else {
        if (sPending || exit < 0) {
            return 0;
        }
        s = act_for_exit(exit);
    }
    if (s == NULL) {
        return 0;
    }
    if (gateway_open(&e->room, exit) != 1) {
        return 0;   /* (the story gate is still shut: no way through until the lever) */
    }
    if (door_swing(&e->room, exit) < SEAMLESS_DOOR_OPEN) {
        return 0;   /* (a door in the way: shut, or not open enough yet) */
    }
    b = hactor_body(gCamDir.player);
    if (b == NULL || !b->has || b->room != e->room.id) {
        return 0;
    }
    owner_before = b->room;
    pos_before = vec3(b->pos[0], b->pos[1], b->pos[2]);
    if (!world_pair(s, e->room.id, s->other, &sWFrom, &sWTo)) {
        slog("seamless: no layout for ST_%03X -> ST_%03X: no handover\n", e->room.id, s->other);
        return 0;
    }
    sTFromTo = s->t_ab;
    sFrom = e->room.id;
    sTo = s->other;
    sExitTo = s->other_exit;
    sExitFrom = exit;
    {
        int to_exit = -1;
        int next = world_exit_leads(&e->world, e->room.id, exit, &to_exit);

        slog("seamless: go-through: ST_%03X exit %d leads to ST_%03X exit %d (the pair's other side is ST_%03X)\n",
             e->room.id, exit, next, to_exit, s->other);
        if (next != s->other) {
            slog("seamless: WARNING the room graph and the seamless pair disagree here\n");
        }
    }
    sFromPos = vec3(b->pos[0], b->pos[1], b->pos[2]);
    sFromYaw = b->yaw;
    sArrivalTaken = sHewieTaken = 0;
    sLoadTimed = 0;
    sLoadNs = 0;
    sStartTick = e->ticks;
    sCooldownUntil = e->ticks + SEAMLESS_COOLDOWN;
    sPending = 1;
    if (!sGoStarted) {
        sGoStarted = 1;
        sGoExit = exit;
    }
    if (!deliver_now) {
        slog("inv: player-cross frame=%ld order=player-queued owner_before=ST_%03X "
             "pos_before=(%.2f %.2f %.2f) target=ST_%03X epoch=%lu exit=%d: the crossing point "
             "completes it after the bodies\n",
             (long)e->ticks, owner_before, pos_before.x, pos_before.y, pos_before.z, sTo,
             sRoomEpoch, exit);
        return 1;
    }
    kind = hactor_kind("go-through");
    if (kind < 0) {
        slog("seamless: no go-through message kind: no handover\n");
        sPending = 0;
        sGoStarted = 0;
        sGoExit = -1;
        return 0;
    }
    arg = exit;
    /* the normal path: leaving-room -> the load -> arrived -> entered-room, marked seamless by
     * sPending (nothing in the scripts' stack or the save is different) */
    hactor_broadcast(-1, kind, &arg, 1);
    if (deliver_now) {
        /* S4 order: the body crossings have been converted (they run first in
         * roomseamless_tick), and the played-room change is completed here, at the same
         * point, before the next actor frame. No actor can tick between the go-through
         * being queued and the swap, so every actor sees one played room per frame. */
        int delivered = hactor_deliver();
        HBody *after = hactor_body(gCamDir.player);

        if (!delivered) {
            sGoDeferred = 1;   /* (a handler is delivering: the pre-frame point does it) */
        }
        slog("inv: player-cross frame=%ld order=player-after-body delivered=%d "
             "owner_before=ST_%03X owner_after=ST_%03X pos_before=(%.2f %.2f %.2f) "
             "pos_after=(%.2f %.2f %.2f) target=ST_%03X floor=ST_%03X epoch=%lu exit=%d\n",
             (long)e->ticks, delivered, owner_before,
             after != NULL && after->has ? after->room : -1, pos_before.x, pos_before.y,
             pos_before.z, after != NULL && after->has ? after->pos[0] : 0.0f,
             after != NULL && after->has ? after->pos[1] : 0.0f,
             after != NULL && after->has ? after->pos[2] : 0.0f, sTo,
             after != NULL && after->has ? after->room : -1, sRoomEpoch, exit);
    } else {
        slog("inv: player-cross frame=%ld order=player-after-body delivered=0 "
             "owner_before=ST_%03X owner_after=ST_%03X pos_before=(%.2f %.2f %.2f) "
             "target=ST_%03X epoch=%lu exit=%d (queued: a handler is delivering)\n",
             (long)e->ticks, owner_before, owner_before, pos_before.x, pos_before.y, pos_before.z,
             sTo, sRoomEpoch, exit);
    }
    slog("seamless: handover ST_%03X->ST_%03X by exit %d (its exit %d; T [%.4f %.4f %.4f %.4f; "
         "%.4f %.4f %.4f %.4f; %.4f %.4f %.4f %.4f])\n",
         sFrom, sTo, exit, sExitTo, sTFromTo.m[0], sTFromTo.m[4], sTFromTo.m[8], sTFromTo.m[12],
         sTFromTo.m[1], sTFromTo.m[5], sTFromTo.m[9], sTFromTo.m[13],
         sTFromTo.m[2], sTFromTo.m[6], sTFromTo.m[10], sTFromTo.m[14]);
    snprintf(sLastHandover, sizeof(sLastHandover), "tick %ld ST_%03X exit %d -> ST_%03X exit %d", (long)e->ticks,
             sFrom, exit, sTo, sExitTo);
    sGoStarted = 0;
    sGoExit = -1;
    return 1;
}

int roomseamless_go(int exit) {
    return go_handover(exit, 0);
}

/* S4: the player's line crossing is completed at the one point, after the bodies' crossings. */
static int roomseamless_go_now(int exit) {
    return go_handover(exit, 1);
}

/* The room the handover is for, if it is already loaded as a neighbour: it becomes the played room
 * (the caller finishes it with room_promote) and the room just left takes its place beside it -
 * as the scripts left it, with its placed objects and doors - so neither is read or uploaded
 * again in the tick of the crossing. 1 if it was swapped. */
int roomseamless_swap_in(Room *played, int id) {
    static Room tmp;
    int i;

    if (!seam_on() || !sPending || id != sTo || played->id != sFrom) {
        return 0;
    }
    for (i = 0; i < SEAM_ACT_MAX && sNb[i].id != id; i++) {
    }
    if (i >= SEAM_ACT_MAX) {
        slog("seamless: ST_%03X was not loaded beside ST_%03X: loaded the usual way\n", id, played->id);
        return 0;
    }
    room_vases_stash(played);   /* (her vases are grown in its mesh: kept with it, so they do not grow again if she comes back) */
    tmp = *played;
    *played = sNb[i];
    sNb[i] = tmp;
    sNb[i].view_placed = 1;
    sNbLook[i] = gRoomLook;   /* (the room just left, as it looks now: the new room's look replaces it) */
    sTraceUntil = gEngine.ticks + 30;
    cut_actors_in_room(id);
    cut_actors_in_room(sNb[i].id);
    slog("seamless: ST_%03X swapped in as the played room; ST_%03X stays beside it as it was "
         "(no placed/loot/vase reset)\n", id, sNb[i].id);
    return 1;
}
void roomseamless_load_begin(int id) {
    HBody *b = hactor_body(gCamDir.player);

    /* (a room (re)load, a save's included: its place is not a step across the line, and its
     * doorways are worked out afresh) */
    sActRoom = -1;
    if (seam_on() && gEngine.room.id >= 0) {
        roomseamless_room_state_save(&gEngine.room);   /* (what the room is left as) */
    }
    if (!sPending || id != sTo || gEngine.room.id != sFrom) {
        return;
    }
    sTraceUntil = gEngine.ticks + 30;
    cut_actors_in_room(sFrom);
    cut_actors_in_room(id);
    /* (her place the moment the room is swapped, not the one when the handover was asked for) */
    if (b != NULL && b->has && b->room == sFrom) {
        sFromPos = vec3(b->pos[0], b->pos[1], b->pos[2]);
        sFromYaw = b->yaw;
    }
    sLoadT0 = SDL_GetPerformanceCounter();
    sLoadTimed = 1;
}

void roomseamless_load_end(void) {
    if (sLoadTimed) {
        sLoadNs = SDL_GetPerformanceCounter() - sLoadT0;
        sLoadTimed = 0;
    }
}

/* one line after the room is in: the gateway's own cage (the courtyard's placed "ori") and the
 * room-mesh gate parts (groups $15 / $16: open / shut at ST_001's gate) - what is in the doorway */
static void log_doorway_after_arrival(Vec3 at) {
    Room *r = &gEngine.room;
    Placed *cage = placed_named(&r->placed, "ori");
    int open_part = (r->groups[21 >> 5] >> (21 & 31)) & 1;
    int shut_part = (r->groups[22 >> 5] >> (22 & 31)) & 1;

    if (cage != NULL) {
        float lo[3] = {1e30f, 1e30f, 1e30f}, hi[3] = {-1e30f, -1e30f, -1e30f};
        int i, inside;

        for (i = 0; i < cage->mesh.nv; i++) {
            const MeshVertex *v = &cage->mesh.v[i];

            lo[0] = v->x < lo[0] ? v->x : lo[0];
            lo[1] = v->y < lo[1] ? v->y : lo[1];
            lo[2] = v->z < lo[2] ? v->z : lo[2];
            hi[0] = v->x > hi[0] ? v->x : hi[0];
            hi[1] = v->y > hi[1] ? v->y : hi[1];
            hi[2] = v->z > hi[2] ? v->z : hi[2];
        }
        inside = at.x >= cage->pos.x + lo[0] && at.x <= cage->pos.x + hi[0] &&
                 at.y >= cage->pos.y + lo[1] && at.y <= cage->pos.y + hi[1] &&
                 at.z >= cage->pos.z + lo[2] && at.z <= cage->pos.z + hi[2];
        slog("seamless: after arrival ST_%03X: 'ori' cage y %.2f (defined %.2f) shown %d, world y %.2f..%.2f; "
             "arrival %s its box; room gate parts $15 %d $16 %d\n",
             r->id, cage->pos.y, cage->def_pos.y, cage->shown, cage->pos.y + lo[1], cage->pos.y + hi[1],
             inside ? "inside" : "outside", open_part, shut_part);
    } else {
        slog("seamless: after arrival ST_%03X: no 'ori' cage; room gate parts $15 %d $16 %d\n",
             r->id, open_part, shut_part);
    }
}

int roomseamless_take_arrival(Vec3 *at, float *yaw) {
    Vec3 p, f0, f1, old_world, new_world;
    float y, ms = 0.0f, diff;
    Uint64 freq;

    if (!sPending || sArrivalTaken || gEngine.room.id != sTo) {
        return 0;
    }
    p = mat4_point(&sTFromTo, sFromPos);
    y = turn_yaw(&sTFromTo, sFromYaw);
    {
        /* a frame a few units off can put the exact place just off the floor: the nearest floor
         * within 12 units (never further: a far one is a teleport) is better than none */
        NavMesh *n = &gEngine.room.nav;
        float h, best = 12.0f * 12.0f;
        int i, found = -1;

        if (n->ntris > 0 && navmesh_find(n, p, 8.0f, &h) < 0) {
            for (i = 0; i < n->ntris; i++) {
                Vec3 c = navmesh_center(n, i);
                float d2 = (c.x - p.x) * (c.x - p.x) + (c.z - p.z) * (c.z - p.z);

                if (d2 < best && fabsf(c.y - p.y) < 20.0f) {
                    best = d2;
                    found = i;
                }
            }
            if (found >= 0) {
                slog("seamless: the arrival point is off the floor; the nearest floor, %.1f units away\n", sqrtf(best));
                p = navmesh_center(n, found);
            } else {
                slog("seamless: WARNING the arrival point is off the floor and none is within 12 units\n");
            }
        }
    }
    log_doorway_after_arrival(p);
    /* her look is her heading; the camera's yaw turns by the same matrix, so the room does not
     * spin in the headset (a pure move turns it by 0) */
    f0 = vec3(sinf(sFromYaw), 0.0f, cosf(sFromYaw));
    f1 = turn_vec(&sTFromTo, f0);
    engine_vr_turn_view(wrap_angle(camera_yaw_of(f1) - camera_yaw_of(f0)));
    old_world = mat4_point(&sWFrom, sFromPos);
    new_world = mat4_point(&sWTo, p);
    diff = vec3_len(vec3_sub(old_world, new_world));
    freq = SDL_GetPerformanceFrequency();
    if (freq > 0 && sLoadNs > 0) {
        ms = (float)((double)sLoadNs * 1000.0 / (double)freq);
    }
    slog("seamless: handover ST_%03X->ST_%03X in %.1f ms; world %.3f %.3f %.3f -> %.3f %.3f %.3f "
         "(diff %.3f) room %.3f %.3f %.3f\n",
         sFrom, sTo, ms, old_world.x, old_world.y, old_world.z, new_world.x, new_world.y, new_world.z,
         diff, p.x, p.y, p.z);
    if (diff > 0.5f) {
        slog("seamless: WARNING the handover moved her %.3f units in the world\n", diff);
    }
    sArrivalTaken = 1;
    if (at != NULL) {
        *at = p;
    }
    if (yaw != NULL) {
        *yaw = y;
    }
    return 1;
}

int roomseamless_arrived(void) {
    return sPending && sArrivalTaken;
}

int roomseamless_hewie_here(int id) {
    HBody *b;
    float dx, dz, d;

    if (!sPending || sHewieTaken) {
        return 0;
    }
    b = hactor_body(id);
    if (b == NULL || !b->has || b->room != sFrom) {
        return 0;
    }
    /* S6: this handover is a live seam (sPending is set only by that path). Do not convert
     * him onto her spot, and do not report "no floor, he comes in by himself" — that report
     * is what sends the base come-in animation to the doorway. He keeps his place and walks. */
    if (seam_on()) {
        slog("live: hewie-follow reason=handover-skipped id=%d owner=ST_%03X pos=(%.2f %.2f %.2f) "
             "(no came-too, no come-in)\n",
             id, b->room, b->pos[0], b->pos[1], b->pos[2]);
        return 0;
    }
    dx = b->pos[0] - sFromPos.x;
    dz = b->pos[2] - sFromPos.z;
    d = sqrtf(dx * dx + dz * dz);
    if (d > SEAMLESS_HEWIE_NEAR) {
        return 0;
    }
    /* one conversion, the same one the follower uses; no floor at the exact converted point means
     * he stays in A and comes through at the plane later */
    if (roomseamless_actor_convert(id, &sTFromTo, gEngine.room.id)) {
        sHewieTaken = 1;
        slog("seamless: Hewie came too (%.1f units from her)\n", d);
        return 1;
    }
    slog("seamless: Hewie (%.1f units from her) has no floor at the converted point: he comes in by himself\n", d);
    return 0;
}

/* ---- each tick ---- */

int roomseamless_exit(int exit) {
    if (!seam_on() || gEngine.room.id < 0) {
        return 0;
    }
    actives_refresh(&gEngine);   /* (the scripts ask in the arrival's own tick, before the tick below) */
    /* (if the line can't be built, there is no active seam: leave the old way out alone - better a
     * fade than a trap) */
    if (act_for_exit(exit) == NULL) {
        return 0;
    }
    if (sSuppressedRoom != gEngine.room.id) {
        sSuppressedRoom = gEngine.room.id;
        sSuppressedMask = 0;
    }
    if (exit >= 0 && exit < 32 && !(sSuppressedMask & (1u << exit))) {
        sSuppressedMask |= 1u << exit;
        slog("seamless: ST_%03X exit %d: the old way out (take-exit, walk-out and fade) suppressed\n",
             gEngine.room.id, exit);
    }
    return 1;
}

/* ---- I5: the swap log ----
 * Every real played-room change logs the actors within two rooms of Fiona before and after it,
 * with their owner room and owner-local position. The before picture is taken at the `room`
 * word; the after picture is flushed in the next tick, after the frame's messages have placed
 * her. `drawn_in` is the room the actor is drawn in (the played room, or its own room through a
 * portal); `T` says whether a transform for that is there. */
static int room_within_two(const World *w, int from, int to) {
    int seen[WORLD_ROOMS] = {0}, depth[WORLD_ROOMS] = {0};
    int q[WORLD_ROOMS], qh = 0, qt = 0;

    if (from < 0 || from >= WORLD_ROOMS || to < 0 || to >= WORLD_ROOMS) {
        return 0;
    }
    if (from == to) {
        return 1;
    }
    seen[from] = 1;
    q[qt++] = from;
    while (qh < qt) {
        int r = q[qh++];
        int e;

        if (depth[r] >= 2) {
            continue;
        }
        for (e = 0; e < ROOM_EXITS; e++) {
            int to_exit = -1;
            int n = world_exit_leads(w, r, e, &to_exit);

            if (n < 0 || n >= WORLD_ROOMS || seen[n]) {
                continue;
            }
            seen[n] = 1;
            depth[n] = depth[r] + 1;
            if (n == to) {
                return 1;
            }
            q[qt++] = n;
        }
    }
    return 0;
}

static void swap_actor_fill(SwapActor *s, int id) {
    HBody *b = hactor_body(id);
    Actor *a = actor_of_hactor(id);

    memset(s, 0, sizeof(*s));
    s->id = id;
    s->model = a != NULL ? (int)(a - gEngine.actors) : -1;
    s->owner = b != NULL && b->has ? b->room : -1;
    if (b != NULL && b->has) {
        s->pos = vec3(b->pos[0], b->pos[1], b->pos[2]);
    }
    snprintf(s->name, sizeof(s->name), "%s", hactor_name(id));
}

static void swap_actor_line(const char *when, const SwapActor *s, int played) {
    const char *drawn = "none";
    char drawn_room[16];
    const char *t = "none";
    char own[16];

    if (s->owner >= 0) {
        snprintf(own, sizeof(own), "ST_%03X", s->owner);
        if (s->owner == played) {
            drawn = own;
            t = "identity";
        } else if (roomseamless_room_neighbour(s->owner)) {
            snprintf(drawn_room, sizeof(drawn_room), "ST_%03X", s->owner);
            drawn = drawn_room;
            t = "ok";
        }
    } else {
        snprintf(own, sizeof(own), "none");
    }
    slog("inv: swap ST_%03X->ST_%03X when=%s id=%d name=%s owner=%s local=(%.2f %.2f %.2f) "
         "drawn_in=%s T=%s\n", sSwapBefore.from, sSwapBefore.to, when, s->id,
         s->name[0] != 0 ? s->name : "?", own, s->pos.x, s->pos.y, s->pos.z, drawn, t);
}

void roomseamless_swap_begin(int from, int to, const char *why) {
    int id;

    if (sSwapPending) {
        roomseamless_swap_after();   /* (a previous change in the same frame: say it first) */
    }
    memset(&sSwapBefore, 0, sizeof(sSwapBefore));
    sSwapBefore.from = from;
    sSwapBefore.to = to;
    sSwapBefore.tick = gEngine.ticks;
    snprintf(sSwapBefore.why, sizeof(sSwapBefore.why), "%s", why != NULL ? why : "?");
    for (id = 0; id < HACTOR_MAX && sSwapBefore.n < SWAP_LOG_MAX; id++) {
        HBody *b = hactor_body(id);

        if (b == NULL || !b->has || !room_within_two(&gEngine.world, from, b->room)) {
            continue;
        }
        swap_actor_fill(&sSwapBefore.a[sSwapBefore.n], id);
        swap_actor_line("before", &sSwapBefore.a[sSwapBefore.n], from);
        sSwapBefore.n++;
    }
    if (sSwapBefore.n == 0) {
        slog("inv: swap ST_%03X->ST_%03X when=before: no actor within two rooms\n", from, to);
    }
}

unsigned long roomseamless_room_epoch(void) {
    return sRoomEpoch;
}

void roomseamless_swap_commit(int to) {
    sRoomEpoch++;
    sSwapBefore.to = to;
    sSwapPending = 1;
    sCtxAnnounced = -1;   /* (a new played room: the next context says its setup once) */
    slog("inv: swap frame=%ld ST_%03X->ST_%03X epoch=%lu (%s) - before picture above; after "
         "picture next tick\n", (long)gEngine.ticks, sSwapBefore.from, to, sRoomEpoch,
         sSwapBefore.why);
}

static int swap_before_has(int id) {
    int i;

    for (i = 0; i < sSwapBefore.n; i++) {
        if (sSwapBefore.a[i].id == id) {
            return 1;
        }
    }
    return 0;
}

void roomseamless_swap_after(void) {
    int played, i, id, changed = 0, gone = 0;

    if (!sSwapPending) {
        return;
    }
    played = gEngine.room.id;
    for (i = 0; i < sSwapBefore.n; i++) {
        const SwapActor *was = &sSwapBefore.a[i];
        HBody *b = hactor_body(was->id);
        SwapActor now;
        int moved;

        if (b == NULL || !b->has) {
            gone++;
            slog("inv: swap ST_%03X->ST_%03X when=after id=%d name=%s gone (no body now)\n",
                 sSwapBefore.from, sSwapBefore.to, was->id, was->name[0] != 0 ? was->name : "?");
            continue;
        }
        swap_actor_fill(&now, was->id);
        swap_actor_line("after", &now, played);
        moved = now.owner != was->owner || vec3_len(vec3_sub(now.pos, was->pos)) > 0.001f;
        if (moved && now.owner == was->owner && now.id != gCamDir.player &&
            !(now.id >= 0 && now.id < HACTOR_MAX && sPlacedTick[now.id] >= sSwapBefore.tick &&
              sPlacedTick[now.id] != 0)) {
            /* the same owner, nobody placed it since the before picture: a body that walks moves a
             * stride a tick, and the two pictures are a tick or two apart. A swap never moves a body
             * (I3); only a move longer than the walking pace could have been one. */
            long span = gEngine.ticks - sSwapBefore.tick;
            float pace = 8.0f * (float)(span < 1 ? 1 : span);

            if (vec3_len(vec3_sub(now.pos, was->pos)) <= pace) {
                slog("inv: swap ST_%03X->ST_%03X note=id=%d name=%s moved %.2f in %ld tick(s) by its own "
                     "walk (owner unchanged)\n", sSwapBefore.from, sSwapBefore.to, now.id,
                     now.name[0] != 0 ? now.name : "?", vec3_len(vec3_sub(now.pos, was->pos)), span);
                continue;
            }
        }
        if (moved) {
            const char *why = now.id == gCamDir.player ? "the player's own crossing"
                              : sHewieTaken && strncmp(now.name, "hewie", 5) == 0
                                  ? "Hewie came with the handover (S4)"
                              : now.owner != was->owner
                                  ? (sCrossTo[now.id] == now.owner && sCrossTick[now.id] != 0 &&
                                     gEngine.ticks - sCrossTick[now.id] <= 2
                                         ? "the body's own crossing (S4)"
                                         : "UNEXPECTED: an actor's owner changed")
                                  : "UNEXPECTED: an actor's local position changed";
            changed++;
            slog("inv: swap ST_%03X->ST_%03X changed id=%d name=%s owner=ST_%03X->ST_%03X "
                 "local=(%.2f %.2f %.2f)->(%.2f %.2f %.2f) why=%s\n",
                 sSwapBefore.from, sSwapBefore.to, now.id, now.name[0] != 0 ? now.name : "?",
                 was->owner, now.owner, was->pos.x, was->pos.y, was->pos.z, now.pos.x, now.pos.y,
                 now.pos.z, why);
        }
    }
    for (id = 0; id < HACTOR_MAX; id++) {
        HBody *b = hactor_body(id);
        SwapActor now;

        if (b == NULL || !b->has || swap_before_has(id) ||
            !room_within_two(&gEngine.world, played, b->room)) {
            continue;
        }
        swap_actor_fill(&now, id);
        swap_actor_line("after", &now, played);
        slog("inv: swap ST_%03X->ST_%03X note=id=%d entered-the-two-room-set\n",
             sSwapBefore.from, sSwapBefore.to, id);
    }
    if (changed == 0) {
        slog("inv: swap ST_%03X->ST_%03X no actor changed owner or local position (%d logged, "
             "%d gone)\n", sSwapBefore.from, sSwapBefore.to, sSwapBefore.n, gone);
    } else {
        slog("inv: swap ST_%03X->ST_%03X %d actor(s) changed (%d logged, %d gone)\n",
             sSwapBefore.from, sSwapBefore.to, changed, sSwapBefore.n, gone);
    }
    sSwapPending = 0;
}

/* S4: Fiona's own line crossing, at the one point after the bodies' crossings. The handover is
 * completed here (go_handover with deliver_now): no actor ticks between the go-through and the
 * played-room swap, so the next frame starts wholly in the new room. 1 if a handover began. */
static int live_player_cross_tick(Engine *e) {
    HBody *b;
    int best = -1, i;
    float best_across = 1e30f;

    if (e->paused || e->still || gCamDir.scene) {
        return 0;
    }
    if (sGoStarted) {
        /* (the script's handover, completed now: after every body's crossing) */
        return roomseamless_go_now(sGoExit);
    }
    if (sActN == 0 || sPending || e->ticks < sCooldownUntil) {
        return 0;
    }
    b = hactor_body(gCamDir.player);
    if (b == NULL || !b->has || b->room != e->room.id) {
        return 0;
    }
    for (i = 0; i < sActN; i++) {
        ActiveSeam *s = &sAct[i];
        const Doorway *d = &s->line;
        Vec3 p = vec3(b->pos[0], b->pos[1], b->pos[2]);
        Vec3 rel = vec3_sub(p, d->centre);
        float past = vec3_dot(rel, d->normal);
        float across = vec3_dot(rel, d->tangent);
        /* a measured seam's floor ends at its line (the walk meshes stop within half a unit of it),
         * so she cannot get 3 units past it: she hands over as she reaches the line */
        float cross = d->frame ? SEAMLESS_PAST_FRAME : SEAMLESS_PAST;
        /* a doorway on another floor (stairs, the room above or below) has the same place on the
         * map: only the one at her own height is crossed */
        int level = fabsf(p.y - d->centre.y) <= SEAMLESS_LEVEL;
        int crossed = s->prev_had && s->prev_past <= cross && past > cross &&
                      past <= SEAMLESS_PAST_MAX && fabsf(across) <= d->halfwidth + SEAMLESS_MARGIN &&
                      level;

        if (crossed && fabsf(across) < best_across) {   /* (two at once: the nearer to her middle) */
            best = i;
            best_across = fabsf(across);
        }
        s->prev_past = past;
        s->prev_had = 1;
    }
    if (best >= 0) {
        const ActiveSeam *s = &sAct[best];
        Vec3 p = vec3(b->pos[0], b->pos[1], b->pos[2]);

        slog("seamless: frame=%ld ST_%03X exit %d crossed the line toward ST_%03X (across %.1f, "
             "height %.1f from the floor)\n", (long)e->ticks, e->room.id, s->my_exit, s->other,
             vec3_dot(vec3_sub(p, s->line.centre), s->line.tangent), p.y - s->line.centre.y);
        return roomseamless_go_now(s->my_exit);
    }
    return 0;
}

/* S4: a player handover that could not be delivered at the crossing point (a handler was
 * delivering) is delivered here, before the next actor frame. The room is then swapped before
 * any actor ticks, and the new seams are ready for them. */
void roomseamless_pre_frame(Engine *e) {
    if (!sGoDeferred) {
        return;
    }
    if (!hactor_deliver()) {
        return;   /* (still delivering: try again next frame) */
    }
    sGoDeferred = 0;
    actives_refresh(e);
    neighbours_update(e);
    slog("inv: player-cross frame=%ld order=player-at-pre-frame delivered=1 played=ST_%03X "
         "seams=%d epoch=%lu\n", (long)e->ticks, e->room.id, sActN, sRoomEpoch);
}

void roomseamless_tick(struct Engine *ee) {
    Engine *e = (Engine *)ee;
    int i;

    hactor_set_move_hook(live_move_note);   /* (a test's free-play need not pass a new-game reset) */
    roomseamless_swap_after();   /* (the swap log's after picture: the frame's messages are in) */
    if (!sInit) {
        for (i = 0; i < SEAM_ACT_MAX; i++) {
            sNb[i].id = -1;
        }
        sInit = 1;
    }
    if (!seam_on() && !vr_active()) {
        return;   /* (the flat-screen game is untouched: no files read, nothing drawn) */
    }
    if (!seam_on()) {
        int k;

        nb_free_all("room loading: Original");
        for (k = 0; k < FOLLOW_MAX; k++) {
            sFollow[k].used = 0;
        }
        memset(sLiveHold, 0, sizeof(sLiveHold));
        memset(sLiveHoldAt, 0, sizeof(sLiveHoldAt));
        sExitFrom = -1;
        if (sPending) {
            slog("seamless: handover ST_%03X->ST_%03X cancelled (room loading: Original)\n", sFrom, sTo);
            sPending = 0;
        }
        sGoStarted = 0;
        sGoExit = -1;
        sGoDeferred = 0;
        return;
    }
    roomlayout_load_if_needed();
    pairs_load();
    if (e->room.id < 0) {
        return;
    }
    if (sPending && sGoStarted && e->ticks - sStartTick > SEAMLESS_TIMEOUT) {
        slog("seamless: handover ST_%03X->ST_%03X begun by a script timed out before its crossing "
             "point\n", sFrom, sTo);
        sPending = 0;
        sGoStarted = 0;
        sGoExit = -1;
    }
    if (sPending && !sGoStarted) {
        if (e->room.id == sTo) {
            if (!sArrivalTaken) {
                slog("seamless: handover ST_%03X->ST_%03X: no arrival to place her\n", sFrom, sTo);
            } else {
                engine_vr_reanchor(e);   /* (the hands and body pose from her new eyes this frame) */
            }
            sPending = 0;   /* (her arrival is in; the neighbours below follow the new room) */
            sExitFrom = -1;
            sNbNextLoad = e->ticks + SEAMLESS_LOAD_AFTER;
            sTrace = sDbgLog ? 60 : 0;
        } else if (e->ticks - sStartTick > SEAMLESS_TIMEOUT) {
            slog("seamless: handover ST_%03X->ST_%03X timed out\n", sFrom, sTo);
            sPending = 0;
        } else {
            return;   /* (no second one while one is in) */
        }
    }
    actives_refresh(e);
    neighbours_update(e);
    /* the neighbour's objects and doors step (a hanging thing swings, a flame flickers); its
     * room scripts do not run, and nothing here touches the played room's globals */
    if (sNbObjects) {
        for (i = 0; i < SEAM_ACT_MAX; i++) {
            if (sNb[i].id >= 0) {
                room_tick(&sNb[i]);
            }
        }
    }
    if (!e->paused && !e->still && !gCamDir.scene) {
        /* S4, the one crossing point of the frame: every body's own step through a live doorway
         * first (the actor frames have run and every live context has been left: a conversion
         * is never made inside one), then Fiona's line. Her handover is delivered here, so the
         * next actor frame starts in the new room; nothing converts a body after the swap. */
        unsigned long epoch = sRoomEpoch;

        live_body_cross_tick(e);
        if (live_player_cross_tick(e) && sRoomEpoch != epoch) {
            actives_refresh(e);       /* (the new played room's seams, before the next tick) */
            neighbours_update(e);
        }
    }
    trace_tick(e);
    /* a crossing's hold is one frame: released if its `seam-through` never arrived */
    for (i = 0; i < HACTOR_MAX; i++) {
        if (sLiveHold[i] && sLiveHoldAt[i] != 0 && e->ticks - sLiveHoldAt[i] > 5) {
            slog("live: %s's crossing hold timed out; his own frame resumes\n", hactor_name(i));
            live_hold_set(i, 0);
        }
    }
    nb_stats(e);
}

/* ---- drawing: the neighbours beside the played room ---- */

/* the eye in each neighbour's space (T played -> neighbour) */
int roomseamless_view_begin(struct Engine *ee, Vec3 eye, Vec3 forward) {
    Engine *e = (Engine *)ee;
    int i, any = 0;

    if (!sInit || e->room.id < 0 || sActRoom != e->room.id) {
        return 0;
    }
    for (i = 0; i < sActN; i++) {
        Room *nb = nb_find(sAct[i].other);

        if (nb == NULL || !sAct[i].t_ok) {
            continue;
        }
        room_draw_view_begin(nb, mat4_point(&sAct[i].t_ab, eye), turn_vec(&sAct[i].t_ab, forward));
        any = 1;
    }
    return any;
}

/* ---- the portals: each neighbour seen through its doorway (render_portal_*) ---- */

/* a plane (world space: n . x + d >= 0 kept) in the CLIP space of `vp`: planeClip = vp^-T plane */
static int plane_to_clip(const Mat4 *vp, Vec3 n, float d, float out[4]) {
    Mat4 inv;
    float pl[4] = {n.x, n.y, n.z, d};
    int i, j;

    if (!seam_mat4_inverse(vp, &inv)) {
        return 0;
    }
    for (i = 0; i < 4; i++) {
        out[i] = 0.0f;
        for (j = 0; j < 4; j++) {
            out[i] += inv.m[i * 4 + j] * pl[j];
        }
    }
    return 1;
}

static int portal_for(Engine *e, const ActiveSeam *s, const Mat4 *vp, Vec3 eye, SeamPortal *out) {
    Room *nb = nb_find(s->other);
    const Doorway *d = &s->line;
    float side, up_hi, hw;
    Vec3 c, n, t, b, up = vec3(0.0f, 1.0f, 0.0f);
    int k, outside[4] = {0, 0, 0, 0}, behind = 0;

    memset(out, 0, sizeof(*out));
    if (nb == NULL || !s->t_ok) {
        return 0;
    }
    c = d->centre;
    n = d->normal;
    t = d->tangent;
    /* the opening a door's or an exit area's line gives is the leaf's, not the doorway's: a window
     * that small shows the room beyond as a slit with void around it. The walls round the doorway
     * hide any margin, so a line that is not a measured frame is given at least a doorway's width. */
    hw = (d->frame ? d->halfwidth : fmaxf(d->halfwidth, 18.0f)) + (d->frame ? 2.0f : 4.0f);
    up_hi = d->height + 2.0f;
    side = vec3_dot(vec3_sub(eye, c), n);
    if (vec3_len(vec3_sub(eye, c)) > 600.0f) {
        return 0;
    }
    if (door_swing(&e->room, s->my_exit) < SEAMLESS_DOOR_SHUT) {
        return 0;   /* (a door shut in the opening: nothing to see through it) */
    }
    out->t_ba = s->t_ba;
    out->room = nb;
    out->skip_door = -1;
    if (s->my_exit < ROOM_DOORS && s->other_exit >= 0 && s->other_exit < ROOM_DOORS &&
        e->room.doors[s->my_exit].present && nb->doors[s->other_exit].present) {
        out->skip_door = s->other_exit;   /* (the played room's leaf is the one drawn and grabbed) */
    }
    out->see_layer = gRoomLook.has_fog && gRoomLook.fog_early ? 8 : 0x19;
    out->tint = sDbgTint || sNbTint;
    if (!plane_to_clip(vp, n, -vec3_dot(n, c), out->clip_b)) {
        return 0;
    }
    for (k = 0; k < 4; k++) {
        out->clip_a[k] = -out->clip_b[k];
    }
    b = vec3_add(c, vec3_scale(n, 0.5f));   /* the mark: a little beyond the plane */
    out->mark[0] = vec3_add(vec3_sub(b, vec3_scale(t, hw)), vec3_scale(up, up_hi));
    out->mark[1] = vec3_add(vec3_add(b, vec3_scale(t, hw)), vec3_scale(up, up_hi));
    out->mark[2] = vec3_add(vec3_sub(b, vec3_scale(t, hw)), vec3_scale(up, -2.0f));
    out->mark[3] = vec3_add(vec3_add(b, vec3_scale(t, hw)), vec3_scale(up, -2.0f));
    for (k = 0; k < 4; k++) {   /* (the plane's own: the same, put back on it) */
        out->plane[k] = vec3_sub(out->mark[k], vec3_scale(n, 0.5f));
    }
    /* (a little before the plane too: the window's quad is then at the eye's near plane, which cuts
     * it away - the doorway would flash empty as the head goes through) */
    if (side >= -4.0f && fabsf(vec3_dot(vec3_sub(eye, c), t)) <= hw + 6.0f) {
        /* The eye is past the plane: a head through the doorway - both rooms drawn clipped to their
         * sides. Only there: the plane runs on for ever, and a room that is not convex has places
         * far from the doorway on its far side (clipping the room away there showed through the
         * whole map). An eye past it anywhere else has no portal. */
        if (side > 12.0f || fabsf(vec3_dot(vec3_sub(eye, c), t)) > hw + 6.0f ||
            fabsf(eye.y - c.y) > SEAMLESS_LEVEL + d->height) {
            return 0;
        }
        out->mode = 2;
        return 1;
    }
    for (k = 0; k < 4; k++) {   /* (the opening anywhere in view?) */
        const float *m = vp->m;
        Vec3 q = out->mark[k];
        float x = m[0] * q.x + m[4] * q.y + m[8] * q.z + m[12], y = m[1] * q.x + m[5] * q.y + m[9] * q.z + m[13];
        float w = m[3] * q.x + m[7] * q.y + m[11] * q.z + m[15];

        if (w <= 0.0f) {
            behind++;
            continue;
        }
        outside[0] += x > w;
        outside[1] += x < -w;
        outside[2] += y > w;
        outside[3] += y < -w;
    }
    if (behind == 4 || outside[0] == 4 || outside[1] == 4 || outside[2] == 4 || outside[3] == 4) {
        return 0;   /* (the opening is not in this eye's view) */
    }
    out->mode = 1;
    return 1;
}

int roomseamless_portals(struct Engine *ee, const Mat4 *vp, Vec3 eye, SeamPortal *out, int max) {
    Engine *e = (Engine *)ee;
    int i, n = 0;

    if (!seam_on() || !sDbgPortal || !sInit || vp == NULL || sActRoom != e->room.id) {
        return 0;
    }
    for (i = 0; i < sActN && n < max; i++) {
        if (portal_for(e, &sAct[i], vp, eye, &out[n])) {
            n++;
        }
    }
    if (sTrace > 0 || sDbgLog) {   /* (a picture's per-eye line for a second after a crossing: what was drawn; any jump of the view at all, always) */
        static Uint64 last;
        Uint64 now = SDL_GetPerformanceCounter();
        static Vec3 lastw;
        static int havew;
        int loaded = 0, k;
        Mat4 wm;
        Vec3 w = vec3(0.0f, 0.0f, 0.0f);
        float jump = 0.0f;

        for (k = 0; k < SEAM_ACT_MAX; k++) {
            loaded += sNb[k].id >= 0;
        }
        if (roomlayout_get(e->room.id, &wm)) {   /* (the eye in the map's own space: a jump is a frame that moved the view) */
            w = mat4_point(&wm, eye);
            jump = havew ? vec3_len(vec3_sub(w, lastw)) : 0.0f;
            lastw = w;
            havew = 1;
        }
        if (sTrace > 0 || jump > 3.0f) {
        slog("seam trace: tick %ld room ST_%03X, %d seam(s), %d neighbour(s), %d portal(s)%s; %.1f ms since the last; "
             "eye in the room %.1f %.1f %.1f, in the map %.1f %.1f %.1f, moved %.2f since the last%s\n",
             (long)e->ticks, e->room.id, sActN, loaded, n, n > 0 ? (out[0].mode == 1 ? " (window)" : " (head past)") : "",
             last != 0 ? (double)(now - last) * 1000.0 / (double)SDL_GetPerformanceFrequency() : 0.0,
             eye.x, eye.y, eye.z, w.x, w.y, w.z, jump, jump > 3.0f ? "  <-- JUMP" : "");
        }
        last = now;
        sTrace -= sTrace > 0;
    }
    return n;
}

/* the seams' openings drawn flat in the room (seam-outline): green, red while a handover is
 * blocked (a shut gate or door); a short arrow for "out" */
void roomseamless_outline(struct Engine *ee, const Mat4 *vp) {
    Engine *e = (Engine *)ee;
    int i;

    if (!sDbgOutline || !seam_on() || sActRoom != e->room.id) {
        return;
    }
    for (i = 0; i < sActN; i++) {
        const Doorway *d = &sAct[i].line;
        Vec3 c = d->centre, n = d->normal, t = d->tangent, up = vec3(0.0f, 1.0f, 0.0f), q[4], a[4];
        uint32_t col = gateway_open(&e->room, sAct[i].my_exit) == 1 &&
                               door_swing(&e->room, sAct[i].my_exit) >= SEAMLESS_DOOR_OPEN
                           ? 0x00FF4070u
                           : 0xFF202080u;

        q[0] = vec3_add(vec3_sub(c, vec3_scale(t, d->halfwidth)), vec3_scale(up, d->height));
        q[1] = vec3_add(vec3_add(c, vec3_scale(t, d->halfwidth)), vec3_scale(up, d->height));
        q[2] = vec3_sub(c, vec3_scale(t, d->halfwidth));
        q[3] = vec3_add(c, vec3_scale(t, d->halfwidth));
        render_debug_quad(vp, q, col);
        /* the arrow: a flat shaft along n on the floor, and a head */
        a[0] = vec3_add(vec3_add(c, vec3_scale(up, 0.3f)), vec3_scale(t, -0.8f));
        a[1] = vec3_add(vec3_add(c, vec3_scale(up, 0.3f)), vec3_scale(t, 0.8f));
        a[2] = vec3_add(a[0], vec3_scale(n, 12.0f));
        a[3] = vec3_add(a[1], vec3_scale(n, 12.0f));
        render_debug_quad(vp, a, 0xFFFF00C0u);
        a[0] = vec3_add(vec3_add(vec3_add(c, vec3_scale(up, 0.3f)), vec3_scale(n, 12.0f)), vec3_scale(t, -3.0f));
        a[1] = vec3_add(vec3_add(vec3_add(c, vec3_scale(up, 0.3f)), vec3_scale(n, 12.0f)), vec3_scale(t, 3.0f));
        a[2] = vec3_add(vec3_add(c, vec3_scale(up, 0.3f)), vec3_scale(n, 17.0f));
        a[3] = a[2];
        render_debug_quad(vp, a, 0xFFFF00C0u);
    }
}

/* the neighbour pass's time (main.c, around portal_room) and one live-set AI tick */
void roomseamless_note_draw(double ms) {
    static long over_logged = -1;

    if (ms < 0.0) {
        ms = 0.0;
    }
    sNbDrawMs += ms;
    sNbDrawN++;
    if (ms > sNbDrawWorst) {
        sNbDrawWorst = ms;
    }
    if (ms > 1.5 && over_logged != gEngine.ticks) {
        over_logged = gEngine.ticks;
        slog("neighbour: over budget draw %.3f ms/eye (1.5); still drawing fully\n", ms);
    }
}

void roomseamless_note_ai(double ms) {
    static long over_logged = -1;

    if (ms < 0.0) {
        ms = 0.0;
    }
    sNbAiMs += ms;
    sNbAiN++;
    if (ms > sNbAiWorst) {
        sNbAiWorst = ms;
    }
    if (ms > 1.0 && over_logged != gEngine.ticks) {
        over_logged = gEngine.ticks;
        slog("neighbour: over budget AI %.3f ms (1.0); still ticking fully\n", ms);
    }
}

/* HGA_NEIGHBOUR_STATS=1: the neighbour pass's time and the live set's counts, every 5 s */
static void nb_stats(Engine *e) {
    int i, loaded = 0, placed = 0, doors = 0;

    if (sNbStats < 0) {
        sNbStats = getenv("HGA_NEIGHBOUR_STATS") != NULL;
    }
    if (!sNbStats) {
        return;
    }
    if (sNbStatsAt == 0) {
        sNbStatsAt = e->ticks;
        return;
    }
    if (e->ticks - sNbStatsAt < 150) {
        return;
    }
    for (i = 0; i < SEAM_ACT_MAX; i++) {
        if (sNb[i].id >= 0) {
            loaded++;
            placed += sNb[i].placed.n;
            doors += sNb[i].doors[0].present + sNb[i].doors[1].present + sNb[i].doors[2].present +
                     sNb[i].doors[3].present + sNb[i].doors[4].present + sNb[i].doors[5].present +
                     sNb[i].doors[6].present + sNb[i].doors[7].present;
        }
    }
    fprintf(stderr, "neighbour stats: tick %ld rooms %d (placed %d, doors %d), draw %.3f ms/eye (worst %.3f, %d), "
                    "ai %.3f ms (worst %.3f, %d), objects %d npcs %d ai %d\n",
            (long)e->ticks, loaded, placed, doors, sNbDrawN > 0 ? sNbDrawMs / (double)sNbDrawN : 0.0,
            sNbDrawWorst, sNbDrawN, sNbAiN > 0 ? sNbAiMs / (double)sNbAiN : 0.0, sNbAiWorst, sNbAiN, sNbObjects,
            sNbNpcs, sNbAi);
    sNbDrawMs = sNbDrawWorst = sNbAiMs = sNbAiWorst = 0.0;
    sNbDrawN = sNbAiN = 0;
    sNbStatsAt = e->ticks;
}

/* ---- neighbour-trace (X0): what every actor is, where, and which transform draws it ---- */

static int trace_enabled(void) {
    if (sNbTrace < 0) {
        sNbTrace = getenv("HGA_LIVE_TRACE") != NULL || getenv("HGA_NEIGHBOUR_TRACE") != NULL;
    }
    return sNbTrace;
}

void roomseamless_trace(int on) {
    sNbTrace = on != 0;
    if (sNbTrace) {
        sTraceUntil = gEngine.ticks + 30;
    }
}

int roomseamless_trace_on(void) {
    return trace_enabled();
}

/* neighbour-trace / live-trace action: the base-game paths a live tick must never take unseen */
void roomseamless_live_note(const char *what) {
    int id = hactor_self();
    HBody *b = id >= 0 ? hactor_body(id) : NULL;
    Actor *a = id >= 0 ? actor_of_hactor(id) : NULL;
    int room = b != NULL && b->has ? b->room : -1;

    slog("live: %s id=%d name=%s room=ST_%03X ctx=ST_%03X anim=%d tri=%d motion=%d frame=%.1f\n",
         what != NULL ? what : "?", id, id >= 0 ? hactor_name(id) : "engine", room, gEngine.room.id,
         a != NULL ? a->motion : -1, b != NULL ? b->tri : -1, a != NULL ? a->motion : -1,
         a != NULL ? a->frame : 0.0f);
}

void roomseamless_live_info(void) {
    int i;

    for (i = 0; i < SEAM_ACT_MAX; i++) {
        int d, doors = 0;
        Room *r = &sNb[i];

        if (r->id < 0) {
            continue;
        }
        for (d = 0; d < ROOM_DOORS; d++) {
            doors += r->doors[d].present != 0;
        }
        slog("live: ST_%03X nav=%d placed=%d doors=%d loot=%d\n", r->id, r->nav.ntris, r->placed.n,
             doors, loot_room_count(r->id));
    }
    slog("live: played ST_%03X nav=%d placed=%d, %d live room(s)\n", gEngine.room.id,
         gEngine.room.nav.ntris, gEngine.room.placed.n,
         1 + (sNb[0].id >= 0) + (sNb[1].id >= 0) + (sNb[2].id >= 0) + (sNb[3].id >= 0) +
         (sNb[4].id >= 0) + (sNb[5].id >= 0) + (sNb[6].id >= 0) + (sNb[7].id >= 0));
}

/* The seam transform that puts the context room's frame into the played room's, if one is
 * active. The proxy and the sound boundary both use it. */
static int ctx_seam(int *k) {
    int i;

    if (sCtxDepth == 0 || sCtxRoom == NULL || sCtxRoom->id == sCtxPlayed) {
        return 0;
    }
    for (i = 0; i < sActN; i++) {
        if (sAct[i].other == sCtxRoom->id && sAct[i].t_ok) {
            if (k != NULL) {
                *k = i;
            }
            return 1;
        }
    }
    return 0;
}

int roomseamless_live_ctx_enter(int id) {
    Room *r = roomseamless_room(id);
    HBody *pb;
    int k;

    if (r == NULL || sCtxDepth != 0) {
        if (sCtxRefusedRoom != id || gEngine.ticks - sCtxRefusedAt >= 150) {
            sCtxRefusedRoom = id;
            sCtxRefusedAt = gEngine.ticks;
            slog("live: ctx enter ST_%03X refused (%s)\n", id, r == NULL ? "not live" : "nested");
        }
        return 0;
    }
    /* I5: Fiona's read-only place must be convertible into the owner room. Outside the played
     * room that needs one of the played room's active seam transforms; without one the tick
     * would read her in the wrong frame, so the context is refused (the caller skips it). */
    if (r->id != gEngine.room.id) {
        pb = hactor_body(gCamDir.player);
        if (pb != NULL && pb->has && pb->room != r->id) {
            int ok = 0;

            if (pb->room == gEngine.room.id) {
                for (k = 0; k < sActN; k++) {
                    if (sAct[k].other == r->id && sAct[k].t_ok) {
                        ok = 1;
                        break;
                    }
                }
            }
            if (!ok) {
                Mat4 t;
                ok = seam_transform_between(pb->room, r->id, &t);
            }
            if (!ok) {
                if (sCtxRefusedRoom != id || gEngine.ticks - sCtxRefusedAt >= 150) {
                    sCtxRefusedRoom = id;
                    sCtxRefusedAt = gEngine.ticks;
                    slog("live: ctx enter ST_%03X refused (Fiona is in ST_%03X and no seam transform "
                         "puts her in ST_%03X)\n", id, pb->room, id);
                }
                return 0;
            }
        }
    }
    sCtxPlayed = gEngine.room.id;
    sCtxRoom = r;
    sCtxDepth = 1;
    sCtxEpoch = sRoomEpoch;
    sCtxRefusedRoom = -1;
    if (r != &gEngine.room) {
        sCtxSaved = gEngine.room;
        gEngine.room = *r;   /* (writes go back to the neighbour on leave) */
        /* The lights' blockers are the room's scripts' (they do not run for a neighbour): the
         * played room's list is kept aside, and nothing of it is visible inside the context. */
        sCtxBlockersN = gEngine.nblockers < ROOM_MAX_BLOCKERS ? gEngine.nblockers : ROOM_MAX_BLOCKERS;
        memcpy(sCtxBlockers, gEngine.blockers, sizeof(sCtxBlockers));
        sCtxBlockersHeld = 1;
        gEngine.nblockers = 0;
    }
    if (r->id != sCtxAnnounced) {
        sCtxAnnounced = r->id;
        slog("live: neighbour context ST_%03X for %s (its owner room; played ST_%03X; Fiona read "
             "converted, her body untouched)\n", r->id, hactor_name(hactor_self()), sCtxPlayed);
    }
    return 1;
}

void roomseamless_live_ctx_leave(void) {
    if (sCtxDepth == 0) {
        slog("live: ctx leave with no context (unbalanced)\n");
        return;
    }
    if (sCtxRoom != &gEngine.room) {
        if (sRoomEpoch != sCtxEpoch || gEngine.room.id != sCtxRoom->id) {
            /* A real played-room change happened inside the context. The real swap wins: do not
             * write the context room back over it, and do not restore the room it was entered
             * from. */
            slog("live: real swap during the context; restore skipped (ctx ST_%03X, now ST_%03X, "
                 "epoch %lu -> %lu)\n", sCtxRoom->id, gEngine.room.id, sCtxEpoch, sRoomEpoch);
        } else {
            *sCtxRoom = gEngine.room;   /* (the room's own door/placed state moves back) */
            gEngine.room = sCtxSaved;
        }
    }
    if (sCtxBlockersHeld) {
        if (sRoomEpoch == sCtxEpoch && gEngine.room.id == sCtxPlayed) {
            memcpy(gEngine.blockers, sCtxBlockers, sizeof(sCtxBlockers));
            gEngine.nblockers = sCtxBlockersN;
        } else {
            gEngine.nblockers = 0;   /* (a real swap: the new room's list starts afresh) */
        }
        sCtxBlockersHeld = 0;
    }
    sCtxDepth = 0;
    sCtxRoom = NULL;
}

int roomseamless_live_ctx_active(void) {
    return sCtxDepth != 0;
}

int roomseamless_live_ctx_played(void) {
    return sCtxDepth != 0 ? sCtxPlayed : gEngine.room.id;
}

int roomseamless_live_quiet(void) {
    return sCtxDepth != 0 && gEngine.room.id != sCtxPlayed;
}

int roomseamless_live_point(Vec3 p, Vec3 *out) {
    int k;

    if (out == NULL || !ctx_seam(&k)) {
        return 0;
    }
    *out = mat4_point(&sAct[k].t_ab, p);   /* (the context room -> the played room) */
    return 1;
}

int roomseamless_live_door_stop(int exit) {
    int id = hactor_self();
    HBody *b = id >= 0 ? hactor_body(id) : NULL;
    int room = b != NULL && b->has ? b->room : -1;

    if (id < 0 || id >= HACTOR_MAX) {
        return 0;
    }
    if (sDoorStopExit[id] == exit && sDoorStopAt[id] != 0 && gEngine.ticks - sDoorStopAt[id] < 150) {
        return 0;
    }
    sDoorStopExit[id] = exit;
    sDoorStopAt[id] = gEngine.ticks == 0 ? 1 : gEngine.ticks;
    if (b != NULL && b->has) {
        slog("live: %s stops at ST_%03X exit %d - its owner room is live; no go-through, no swap "
             "(local=%.2f %.2f %.2f)\n", hactor_name(id), room, exit, b->pos[0], b->pos[1], b->pos[2]);
    } else {
        slog("live: %s stops at exit %d - its owner room is live; no go-through, no swap\n",
             hactor_name(id), exit);
    }
    return 1;
}

/* S4: the exact line of a live doorway in `owner`'s frame: the played room's own opening, or a
 * neighbour's side of it through the pair transform (played -> neighbour, its normal turned round
 * because the owner's way out points at the played room). The width and height are the opening's.
 * 1 if it is a live doorway of that room; `exit` gets the owner-side exit. */
static int live_owner_line(const ActiveSeam *a, int owner, Doorway *d, int *exit) {
    if (a == NULL || d == NULL || !a->t_ok) {
        return 0;
    }
    if (owner == gEngine.room.id) {
        *d = a->line;
        if (exit != NULL) {
            *exit = a->my_exit;
        }
        return 1;
    }
    if (owner != a->other) {
        return 0;
    }
    *d = a->line;
    d->centre = mat4_point(&a->t_ab, a->line.centre);
    d->normal = vec3_norm(vec3_scale(turn_vec(&a->t_ab, a->line.normal), -1.0f));
    d->tangent = vec3(-d->normal.z, 0.0f, d->normal.x);
    if (exit != NULL) {
        *exit = a->other_exit;
    }
    return 1;
}


/* S4: Fiona's true place in `owner`'s frame, for the crossing log. Her real body is always the
 * authority; a neighbour owner reads it through the pair's active transform. 0: no such place
 * (she is in a room the pair does not join, or there is no live seam). */
static int live_fiona_in_owner(const ActiveSeam *a, int owner, Vec3 *out, int *room_out) {
    HBody *pb;
    Vec3 p;

    if (out == NULL || room_out == NULL) {
        return 0;
    }
    pb = hactor_body(gCamDir.player);
    if (pb == NULL || !pb->has) {
        return 0;
    }
    p = vec3(pb->pos[0], pb->pos[1], pb->pos[2]);
    *room_out = owner;
    if (pb->room == owner) {
        *out = p;
        return 1;
    }
    if (a == NULL || !a->t_ok) {
        return 0;
    }
    if (owner == gEngine.room.id && pb->room == a->other) {
        *out = mat4_point(&a->t_ba, p);   /* (the other room -> the played room) */
        return 1;
    }
    if (owner == a->other && pb->room == gEngine.room.id) {
        *out = mat4_point(&a->t_ab, p);   /* (the played room -> the other) */
        return 1;
    }
    return 0;
}

static long live_tick_mark(void) {
    return gEngine.ticks == 0 ? 1 : gEngine.ticks;
}

/* S4: one body's own step through a live doorway. The segment from its place last tick to its place
 * now is tested against the owner room's opening: it must start on the room's side and end past the
 * plane, and the point where it crosses must be inside the opening (across its width, between its
 * floor and its lintel) - a wall beside the doorway, a shut door and a shut gate never convert.
 * Then it is converted once with the pair matrix (owner and tri set, the stored place converted),
 * which is the only owner change a crossing makes: the played room is Fiona's alone (I4), and no
 * swap is begun. Run outside any context (I5); a context left up is a bug and nothing is converted
 * in it. A teleport, placement or owner change resets the remembered place. */
static void live_body_cross_tick(Engine *e) {
    int id, k;
    unsigned long epoch = sRoomEpoch;
    int player_pending = sPending != 0;

    if (sCtxDepth != 0) {
        return;
    }
    for (id = 0; id < HACTOR_MAX; id++) {
        HBody *b = hactor_body(id);
        LiveStep *s = &sLiveStep[id];
        const char *name;
        Vec3 p;

        if (b == NULL || !b->has) {
            s->have = 0;
            continue;
        }
        name = hactor_name(id);
        if (name == NULL) {
            name = "";
        }
        if (id == gCamDir.player) {
            s->have = 0;   /* (hers is the handover. Hewie crosses like any other body once his
                            * room is live; a room that is not live is skipped just below) */
            continue;
        }
        if (sCrossTick[id] == live_tick_mark()) {
            continue;   /* (this body already converted once this tick) */
        }
        if (!roomseamless_live_room(b->room)) {
            s->have = 0;
            continue;
        }
        p = vec3(b->pos[0], b->pos[1], b->pos[2]);
        if (!s->have || s->room != b->room || vec3_len(vec3_sub(p, s->at)) > 25.0f) {
            s->have = 1;   /* (a fresh place, or a teleport/placement: nothing crossed) */
            s->room = b->room;
            s->at = p;
            s->epoch = epoch;
            continue;
        }
        if (s->epoch != epoch) {
            /* (the played room changed since this place: the owner is still the body's, and the
             * segment is re-tested against the new live set in this same owner frame) */
            slog("inv: cross-epoch frame=%ld id=%d name=%s owner=ST_%03X old=%lu now=%lu\n",
                 (long)gEngine.ticks, id, name[0] != 0 ? name : "?", b->room, s->epoch, epoch);
            s->epoch = epoch;
        }
        for (k = 0; k < sActN; k++) {
            ActiveSeam *a = &sAct[k];
            Doorway d;
            Vec3 hit, tangent;
            Mat4 t;
            float d0, d1, frac, across, up;
            int from_room = b->room, owner_exit = -1, to_room = -1;
            const Room *from, *to;

            if (b->room == e->room.id) {
                if (!roomseamless_is_neighbour(a->other)) {
                    continue;
                }
                if (!live_owner_line(a, b->room, &d, &owner_exit)) {
                    continue;
                }
                t = a->t_ab;
                to_room = a->other;
            } else if (b->room == a->other) {
                if (!live_owner_line(a, b->room, &d, &owner_exit)) {
                    continue;
                }
                t = a->t_ba;
                to_room = e->room.id;
            } else {
                continue;
            }
            if (fabsf(s->at.y - d.centre.y) > SEAMLESS_LEVEL || fabsf(p.y - d.centre.y) > SEAMLESS_LEVEL) {
                continue;   /* (another floor's doorway at the same place on the map) */
            }
            from = roomseamless_room(from_room);
            to = roomseamless_room(to_room);
            if (from == NULL || to == NULL) {
                continue;
            }
            if (owner_exit >= 0 && owner_exit < ROOM_DOORS && from->doors[owner_exit].present &&
                door_swing(from, owner_exit) < SEAMLESS_DOOR_OPEN) {
                continue;   /* (the leaf on this side stands shut) */
            }
            if (gateway_open(from, owner_exit) != 1) {
                continue;   /* (a gate the story has not opened: no way through) */
            }

            /* the segment from the remembered place to this one, against the plane: both points
             * at the opening's floor level, the first on this room's side and the second past it */
            d0 = vec3_dot(vec3_sub(s->at, d.centre), d.normal);
            d1 = vec3_dot(vec3_sub(p, d.centre), d.normal);
            if (!(d0 <= 0.0f && d1 > 0.0f) || d1 - d0 < 0.001f) {
                continue;
            }
            frac = d0 / (d0 - d1);
            hit = vec3_add(s->at, vec3_scale(vec3_sub(p, s->at), frac));
            tangent = d.tangent;
            across = vec3_dot(vec3_sub(hit, d.centre), tangent);
            up = hit.y - d.centre.y;
            if (fabsf(across) > d.halfwidth + 0.01f || up < -2.0f || up > d.height + 2.0f) {
                continue;   /* (a wall beside the opening, or its lintel: not a way through) */
            }
            if (epoch != sRoomEpoch) {
                slog("inv: cross frame=%ld order=body-skipped owner_before=ST_%03X target=ST_%03X "
                     "epoch_before=%lu epoch_now=%lu: the played room changed in this point; "
                     "the next tick re-tests from its own place\n",
                     (long)gEngine.ticks, from_room, to_room, epoch, sRoomEpoch);
                s->have = 0;
                break;
            }
            {
                Vec3 pos_before = vec3(b->pos[0], b->pos[1], b->pos[2]);
                Vec3 target = vec3(0.0f, 0.0f, 0.0f);
                int target_room = -1, have_target;

                have_target = live_fiona_in_owner(a, from_room, &target, &target_room);
                if (!roomseamless_actor_convert(id, &t, to_room)) {
                    slog("live: %s's step crosses ST_%03X->ST_%03X at the opening but has no floor "
                         "there: it stays in its room\n", name[0] != 0 ? name : "a body", from_room,
                         to_room);
                    continue;
                }
                if (strncmp(name, "hewie", 5) == 0) {
                    slog("live: hewie-cross frame=%ld reason=body-crossed owner=ST_%03X->ST_%03X "
                         "pos=(%.2f %.2f %.2f) tri=%d\n",
                         (long)gEngine.ticks, from_room, b->room, b->pos[0], b->pos[1], b->pos[2], b->tri);
                }
                if (have_target) {
                    slog("inv: cross frame=%ld order=body-before-player id=%d name=%s "
                         "owner_before=ST_%03X owner_after=ST_%03X pos_before=(%.2f %.2f %.2f) "
                         "pos_after=(%.2f %.2f %.2f) target=(%.2f %.2f %.2f) target_room=ST_%03X "
                         "floor=ST_%03X tri=%d epoch=%lu player_pending=%d\n",
                         (long)gEngine.ticks, id, name[0] != 0 ? name : "?", from_room, b->room,
                         pos_before.x, pos_before.y, pos_before.z, b->pos[0], b->pos[1], b->pos[2],
                         target.x, target.y, target.z, target_room, b->room, b->tri, sRoomEpoch,
                         player_pending);
                } else {
                    slog("inv: cross frame=%ld order=body-before-player id=%d name=%s "
                         "owner_before=ST_%03X owner_after=ST_%03X pos_before=(%.2f %.2f %.2f) "
                         "pos_after=(%.2f %.2f %.2f) target=none floor=ST_%03X tri=%d epoch=%lu "
                         "player_pending=%d\n",
                         (long)gEngine.ticks, id, name[0] != 0 ? name : "?", from_room, b->room,
                         pos_before.x, pos_before.y, pos_before.z, b->pos[0], b->pos[1], b->pos[2],
                         b->room, b->tri, sRoomEpoch, player_pending);
                }
                s->have = 0;
                sCrossTick[id] = live_tick_mark();
                sCrossTo[id] = to_room;
                break;
            }
        }
        if (s->have) {
            s->at = p;
            s->room = b->room;
        }
    }
}

/* the point of a triangle nearest (x, z), inside it if (x, z) is (NavMesh's x/z floor) */
static void tri_closest_xz(const NavMesh *n, int tri, float x, float z, float *ox, float *oz) {
    const NavTri *t;
    float best = 1e30f, bx = x, bz = z;
    int e, pos = 0, neg = 0;

    if (n == NULL || tri < 0 || tri >= n->ntris) {
        *ox = x;
        *oz = z;
        return;
    }
    t = &n->tris[tri];
    for (e = 0; e < 3; e++) {
        Vec3 a = t->v[e], b = t->v[e < 2 ? e + 1 : 0];
        float ex = b.x - a.x, ez = b.z - a.z, len2 = ex * ex + ez * ez;
        float u, qx, qz, dx, dz, d2;
        float cross = ex * (z - a.z) - ez * (x - a.x);

        if (cross > 0.0f) pos = 1;
        if (cross < 0.0f) neg = 1;
        if (len2 <= 1e-8f) {
            qx = a.x;
            qz = a.z;
        } else {
            u = ((x - a.x) * ex + (z - a.z) * ez) / len2;
            u = u < 0.0f ? 0.0f : u > 1.0f ? 1.0f : u;
            qx = a.x + ex * u;
            qz = a.z + ez * u;
        }
        dx = qx - x;
        dz = qz - z;
        d2 = dx * dx + dz * dz;
        if (d2 < best) {
            best = d2;
            bx = qx;
            bz = qz;
        }
    }
    if (!(pos && neg)) {   /* inside: keep the exact x/z */
        bx = x;
        bz = z;
    }
    *ox = bx;
    *oz = bz;
}

int roomseamless_seam_floor(void) {
    int id = hactor_self();
    HBody *b = id >= 0 ? hactor_body(id) : NULL;
    Actor *a = id >= 0 ? actor_of_hactor(id) : NULL;
    NavMesh *n = &gEngine.room.nav;
    float x, z, y;
    float before[3];
    int room;

    if (b == NULL || !b->has || b->tri < 0 || b->tri >= n->ntris || b->room != gEngine.room.id) {
        return 0;
    }
    room = b->room;
    before[0] = b->pos[0];
    before[1] = b->pos[1];
    before[2] = b->pos[2];
    tri_closest_xz(n, b->tri, b->pos[0], b->pos[2], &x, &z);
    y = navmesh_height_on(n, b->tri, x, z);
    if (fabsf(x - b->pos[0]) < 0.001f && fabsf(y - b->pos[1]) < 0.001f &&
        fabsf(z - b->pos[2]) < 0.001f) {
        return 0;
    }
    b->pos[0] = x;
    b->pos[1] = y;
    b->pos[2] = z;
    if (a != NULL) {
        a->pos = vec3(x, y, z);
        actor_cut(a);   /* (its legs start at this floor, no easing from the old room) */
    }
    hactor_note_move(id, room, before, "seam-floor");
    return 1;
}

void roomseamless_live_trace_state(int owner, int read_room, int read_tri, Vec3 read, float ai_dist,
                                   int mode, int goal_room, Vec3 target, int anim,
                                   unsigned long long step, int step_t, int step_kind, int chasing,
                                   int chase_act, int attack, int combo, int want, int path,
                                   int exit) {
    HBody *pb = hactor_body(gCamDir.player);
    HBody *me = hactor_self() >= 0 ? hactor_body(hactor_self()) : NULL;
    float dist = 0.0f;

    if (me != NULL && me->has) {
        float dx = read.x - me->pos[0], dy = read.y - me->pos[1], dz = read.z - me->pos[2];

        dist = sqrtf(dx * dx + dy * dy + dz * dz);   /* (the converted read and his owner-local place) */
    }
    slog("live-cross-state: frame=%ld id=%d name=%s owner=ST_%03X read_room=ST_%03X "
         "read_tri=%d read=(%.2f %.2f %.2f) real_room=ST_%03X real=(%.2f %.2f %.2f) "
         "dist=%.2f ai_dist=%.2f mode=%d goal_room=ST_%03X target=(%.2f %.2f %.2f) "
         "played=ST_%03X ctx=%d pending=%d body_tri=%d anim=%d step=%llu step_t=%d step_kind=%d "
         "chasing=%d chase_act=%d attack=%d combo=%d want=%d path=%d exit=%d\n",
         (long)gEngine.ticks, hactor_self(), hactor_name(hactor_self()), owner, read_room,
         read_tri, read.x, read.y, read.z, pb != NULL && pb->has ? pb->room : -1,
         pb != NULL && pb->has ? pb->pos[0] : 0.0f, pb != NULL && pb->has ? pb->pos[1] : 0.0f,
         pb != NULL && pb->has ? pb->pos[2] : 0.0f, dist, ai_dist, mode, goal_room, target.x,
         target.y, target.z, roomseamless_live_ctx_played(), sCtxDepth, sPending,
         me != NULL && me->has ? me->tri : -1, anim, step, step_t, step_kind, chasing, chase_act,
         attack, combo, want, path, exit);
}

int roomseamless_live_leg_tri(void) {
    int id = hactor_self();
    HBody *b = id >= 0 ? hactor_body(id) : NULL;
    Actor *a = id >= 0 ? actor_of_hactor(id) : NULL;

    if (b == NULL || !b->has) {
        return -1;
    }
    if (b->tri >= 0) {
        return b->tri;
    }
    /* The body centre is past the opening but the owner conversion has not run yet (or the
     * owner nav ends at its line): its feet are still on the last floor it stood on. Using that
     * triangle keeps the legs on a real floor instead of off the mesh. Once C converts, b->tri
     * is the target room's and this returns it first. */
    if (a != NULL && a->hlegs.tri >= 0 && a->hlegs.tri < gEngine.room.nav.ntris) {
        return a->hlegs.tri;
    }
    return -1;
}

int roomseamless_live_door_line(int exit, Vec3 *centre, Vec3 *normal, float *halfwidth) {
    int k;

    if (!seam_on() || centre == NULL || normal == NULL) {
        return 0;
    }
    if (sCtxDepth != 0 && sCtxRoom != NULL && sCtxRoom->id != sCtxPlayed) {
        for (k = 0; k < sActN; k++) {
            if (sAct[k].other == sCtxRoom->id && sAct[k].t_ok && sAct[k].other_exit == exit) {
                *centre = mat4_point(&sAct[k].t_ab, sAct[k].line.centre);
                *normal = vec3_norm(vec3_scale(turn_vec(&sAct[k].t_ab, sAct[k].line.normal), -1.0f));
                if (halfwidth != NULL) {
                    *halfwidth = sAct[k].line.halfwidth;
                }
                return 1;
            }
        }
        return 0;
    }
    {
        ActiveSeam *s = act_for_exit(exit);
        if (s != NULL && s->t_ok) {
            *centre = s->line.centre;
            *normal = s->line.normal;
            if (halfwidth != NULL) {
                *halfwidth = s->line.halfwidth;
            }
            return 1;
        }
    }
    return 0;
}


int roomseamless_live_door_target(int tri, Vec3 *v) {
    int k;

    sDoorTargetExit = -1;   /* (a fresh plan; set again only if this one retargets) */
    sDoorTargetOpen = 0;
    if (v == NULL || sCtxDepth == 0 || sCtxRoom == NULL || sCtxRoom->id == sCtxPlayed) {
        return tri;
    }
    for (k = 0; k < sActN; k++) {
        Vec3 c, n, q;
        float half, h;
        int at, open;

        if (sAct[k].other != sCtxRoom->id || !sAct[k].t_ok) {
            continue;
        }
        if (!roomseamless_live_door_line(sAct[k].other_exit, &c, &n, &half)) {
            continue;
        }
        if (vec3_dot(vec3_sub(*v, c), n) <= 0.0f) {
            continue;   /* (the target is not through this doorway) */
        }
        /* An open way: his own walk is the crossing. The plan ends a few units past the opening's
         * plane, on the owner's own doorway floor (flags cleared at the line), at the opening's
         * middle; the body's stride carries it over the plane and the crossing tick converts it
         * (live_body_cross_tick), with its animation, step and speed unchanged. A shut leaf or
         * gate: the plan ends short of the plane, on the owner's side. */
        open = opening_open(&gEngine.room, sAct[k].other_exit);   /* (the context's own copy: its doors as they are now) */
        q = open ? vec3_add(c, vec3_scale(n, SEAMLESS_THROUGH_DEPTH)) : vec3_sub(c, vec3_scale(n, 4.0f));
        at = navmesh_find(&gEngine.room.nav, q, 8.0f, &h);
        if (at < 0 && open) {
            open = 0;   /* (no doorway floor there: stop short of it) */
            q = vec3_sub(c, vec3_scale(n, 4.0f));
            at = navmesh_find(&gEngine.room.nav, q, 8.0f, &h);
        }
        if (at < 0) {
            continue;
        }
        q.y = h;
        *v = q;
        sDoorTargetExit = sAct[k].other_exit;
        sDoorTargetOpen = open;
        return at;
    }
    return tri;
}

int roomseamless_live_door_exit(void) {
    return sDoorTargetExit;
}

int roomseamless_live_door_open(void) {
    return sDoorTargetExit >= 0 && sDoorTargetOpen;
}

int roomseamless_live_seam_open(int target_room) {
    int k;
    Mat4 t;
    int e;

    if (sCtxDepth == 0 || sCtxRoom == NULL || target_room < 0) {
        return 0;
    }
    /* The active set can be read from either room after a player handover. Resolve the
     * pair's own transform and its world exits instead of relying on one orientation. */
    if (target_room == sCtxPlayed && seam_transform_between(target_room, sCtxRoom->id, &t)) {
        Room *tr = roomseamless_room(target_room);

        for (e = 0; e < ROOM_EXITS; e++) {
            int to = -1;
            if (world_exit_leads(&gEngine.world, sCtxRoom->id, e, &to) == target_room &&
                opening_open(&gEngine.room, e)) {
                return 1;
            }
            if (tr != NULL && world_exit_leads(&gEngine.world, target_room, e, &to) == sCtxRoom->id &&
                opening_open(tr, e)) {
                return 1;
            }
        }
    }
    for (k = 0; k < sActN; k++) {
        if (target_room == sCtxPlayed) {
            /* the played room's side of a seam into this owner context: the active pair's
             * orientation differs after a player handover, so accept either side's exit */
            if (sAct[k].other == sCtxRoom->id && sAct[k].t_ok &&
                opening_open(&gEngine.room, sAct[k].other_exit)) {
                return 1;
            }
            if (sAct[k].other == target_room && sAct[k].t_ok && sAct[k].my_exit >= 0) {
                Room *tr = roomseamless_room(target_room);
                if (tr != NULL && opening_open(tr, sAct[k].my_exit)) {
                    return 1;
                }
            }
        } else if (sAct[k].other == target_room && sAct[k].t_ok &&
                   opening_open(&gEngine.room, sAct[k].other_exit)) {
            return 1;
        }
    }
    return 0;
}

void roomseamless_live_detection(int room, int ctx, int sight, int hearing, float dist, float angle) {
    slog("live-detect: room=ST_%03X ctx=%d d=%.2f angle=%.3f sight=%d hearing=%d\n", room, ctx, dist,
         angle, sight, hearing);
}

void roomseamless_live_cry(int room, int ctx, float dist, float angle) {
    slog("live-cry: room=ST_%03X ctx=%d d=%.2f angle=%.3f\n", room, ctx, dist, angle);
}

void roomseamless_live_hewie_cross(int on) {
    /* S6: a live owner room is enough for his body to cross. The word stays so the scripts
     * and the older tests can still arm it; it no longer gates the walk. */
    (void)on;
}

void roomseamless_live_attack_state(int tri, int here, int in_reach, int fiona_in_reach, int sees,
                                    int same_floor, int hold_off, int stage, int plight,
                                    float dist, float strike, float ground, float angle) {
    slog("live-attack-state: frame=%ld tri=%d here=%d in_reach=%d fiona_in_reach=%d sees=%d "
         "same_floor=%d hold_off=%d stage=%d plight=%d d=%.2f strike=%.2f ground=%.2f "
         "angle=%.3f\n",
         (long)gEngine.ticks, tri, here, in_reach, fiona_in_reach, sees, same_floor, hold_off,
         stage, plight, dist, strike, ground, angle);
}

static int sStuckN;

void roomseamless_live_stuck(int tri, int exit, Vec3 pos) {
    sStuckN++;
    slog("live-stuck: frame=%ld tri=%d door=%d pos=(%.2f %.2f %.2f)\n", (long)gEngine.ticks, tri,
         exit, pos.x, pos.y, pos.z);
}

int roomseamless_live_stuck_count(void) { return sStuckN; }
void roomseamless_live_stuck_reset(void) { sStuckN = 0; }

void roomseamless_live_trace_cross(const char *event, int goal_room, Vec3 goal, float fade,
                                   float alpha, int fade_flag) {
    int id = hactor_self();
    HBody *b = id >= 0 ? hactor_body(id) : NULL;
    const char *name = id >= 0 ? hactor_name(id) : "engine";

    slog("live-trace: %s id=%d name=%s owner=ST_%03X tri=%d pos=(%.2f %.2f %.2f) goal=ST_%03X "
         "local=(%.2f %.2f %.2f) fade=%.2f alpha=%.2f doorway-fade=%d\n",
         event != NULL ? event : "?", id, name != NULL ? name : "?",
         b != NULL && b->has ? b->room : -1, b != NULL && b->has ? b->tri : -1,
         b != NULL && b->has ? b->pos[0] : 0.0f, b != NULL && b->has ? b->pos[1] : 0.0f,
         b != NULL && b->has ? b->pos[2] : 0.0f, goal_room, goal.x, goal.y, goal.z, fade, alpha,
         fade_flag);
}


/* A body read inside a live room: its owner position converted into the context room. The real
 * body is never written. Fiona in the played room and a body in the context room are the common
 * cases; a body in another live room is converted through the active seam when there is one. */
static int live_in_void(Vec3 p) {
    int k;

    for (k = 0; k < sActN; k++) {
        Vec3 c, n, tangent;
        float half, depth, lateral;

        if (!roomseamless_live_door_line(sAct[k].other_exit, &c, &n, &half)) {
            continue;
        }
        tangent = vec3_norm(turn_vec(&sAct[k].t_ab, sAct[k].line.tangent));
        depth = fabsf(vec3_dot(vec3_sub(p, c), n));
        lateral = fabsf(vec3_dot(vec3_sub(p, c), tangent));
        if (depth <= 12.0f && lateral <= half + 4.0f &&
            p.y >= c.y - SEAMLESS_LEVEL && p.y <= c.y + sAct[k].line.height + SEAMLESS_LEVEL) {
            return 1;
        }
    }
    return 0;
}

int roomseamless_live_body_proxy(int id, HBody *out) {
    HBody *b = hactor_body(id);
    Mat4 t;
    Vec3 p, head, point;
    float h;
    int k, tri;

    if (sCtxDepth == 0 || sCtxRoom == NULL || b == NULL || !b->has || out == NULL) {
        return 0;
    }
    if (b->room == sCtxRoom->id) {
        *out = *b;
        return 1;
    }
    if (b->room == sCtxPlayed) {
        for (k = 0; k < sActN; k++) {
            if (sAct[k].other == sCtxRoom->id) {
                t = sAct[k].t_ab;
                goto converted;
            }
        }
    } else if (sCtxRoom->id == sCtxPlayed) {
        for (k = 0; k < sActN; k++) {
            if (sAct[k].other == b->room) {
                t = sAct[k].t_ba;
                goto converted;
            }
        }
    }
    /* the room can be live while this doorway is not in the active set yet (the neighbour gap
     * after a crossing): use the pair's own matrix, never the body's stale room frame */
    if (seam_transform_between(b->room, sCtxRoom->id, &t)) {
        goto converted;
    }
    return 0;
converted:
    p = mat4_point(&t, vec3(b->pos[0], b->pos[1], b->pos[2]));
    *out = *b;
    out->room = sCtxRoom->id;
    out->pos[0] = p.x;
    out->pos[1] = p.y;
    out->pos[2] = p.z;
    /* the triangle belongs to the body's own room: a read in the owner room needs the owner
     * room's triangle under the converted point, never the old room's index */
    out->tri = navmesh_find(&sCtxRoom->nav, p, 8.0f, &h);
    if (out->tri < 0 && live_in_void(p)) {
        /* Only the doorway's black-box/void has no floor on the owner side. Clamp that
         * current converted point (never a remembered one) to the nearest owner floor;
         * a point still out in the other room keeps its moving read and a -1 tri. */
        Vec3 c = navmesh_nearest(&sCtxRoom->nav, p);

        out->tri = navmesh_find(&sCtxRoom->nav, c, 8.0f, &h);
        if (out->tri >= 0) {
            p = c;
            p.y = h;
            out->pos[0] = p.x;
            out->pos[1] = p.y;
            out->pos[2] = p.z;
        }
    }
    out->yaw = turn_yaw(&t, b->yaw);
    if (b->has_head) {
        head = mat4_point(&t, vec3(b->head[0], b->head[1], b->head[2]));
        out->head[0] = head.x;
        out->head[1] = head.y;
        out->head[2] = head.z;
    }
    if (b->has_point) {
        point = mat4_point(&t, vec3(b->point[0], b->point[1], b->point[2]));
        out->point[0] = point.x;
        out->point[1] = point.y;
        out->point[2] = point.z;
    }
    tri = navmesh_find(&sCtxRoom->nav, p, 8.0f, &h);
    out->tri = tri;
    return 1;
}

void roomseamless_live_probe(int id) {
    HBody *real, proxy;
    Vec3 at;
    int tri;

    if (!roomseamless_live_ctx_enter(id)) {
        return;
    }
    real = hactor_body(gCamDir.player);
    slog("live-probe room-id=ST_%03X played=ST_%03X exit0-tri=%d\n", gEngine.room.id, sCtxPlayed,
         tri = exit_spot(&gEngine.room, &gEngine.world, 0, 0, &at));
    if (tri >= 0) {
        slog("live-probe exit0=(%.2f,%.2f,%.2f) nav=%d\n", at.x, at.y, at.z, gEngine.room.nav.ntris);
    }
    if (real != NULL && real->has && roomseamless_live_body_proxy(gCamDir.player, &proxy)) {
        slog("live-probe fiona room=ST_%03X tri=%d pos=(%.2f,%.2f,%.2f) yaw=%.3f\n", proxy.room, proxy.tri,
             proxy.pos[0], proxy.pos[1], proxy.pos[2], proxy.yaw);
    } else {
        slog("live-probe fiona: no proxy\n");
    }
    roomseamless_live_ctx_leave();
}

int roomseamless_live_skip(int model) {
    return model >= 0 && model < MAX_ACTORS && sTraceSkip[model] != 0;
}

static void trace_note(int model, const char *why) {
    if (model >= 0 && model < MAX_ACTORS && why != NULL) {
        snprintf(sTraceWhy[model], sizeof(sTraceWhy[model]), "%s", why);
    }
}

static void trace_tick(Engine *e) {
    int id, m;

    if (!trace_enabled() || e->ticks > sTraceUntil) {
        return;
    }
    for (m = 0; m < MAX_ACTORS; m++) {
        sTraceSkip[m] = 0;   /* (one frame only) */
    }
    for (id = 0; id < HACTOR_MAX; id++) {
        HBody *b = hactor_body(id);
        Actor *a = actor_of_hactor(id);
        int model, owner;
        char own[16], body[16];
        const char *draw_t;
        Room *owner_room;

        if (a == NULL || !a->used) {
            continue;
        }
        model = (int)(a - e->actors);
        owner = b != NULL && b->has ? b->room : -1;
        if (owner >= 0) {
            snprintf(own, sizeof(own), "ST_%03X", owner);
            snprintf(body, sizeof(body), "ST_%03X", owner);
        } else {
            snprintf(own, sizeof(own), "none");
            snprintf(body, sizeof(body), "none");
        }
        owner_room = owner >= 0 ? roomseamless_room(owner) : NULL;
        draw_t = owner < 0 ? "none" : owner == e->room.id ? "identity"
                 : roomseamless_room_neighbour(owner) ? "T(owner->played)" : "none";
        slog("ltrace t=%ld id=%d name=%s owner=%s body.room=%s tri=%d pos=(%.1f,%.1f,%.1f) yaw=%.3f "
             "drawT=%s vis=%d alpha=%.2f motion=%d frame=%.1f why=%s\n",
             (long)e->ticks, id, a->name, own, body, b != NULL ? b->tri : -1, a->pos.x, a->pos.y, a->pos.z,
             a->yaw, draw_t, a->visible, a->alpha, a->motion, a->frame,
             sTraceWhy[model][0] ? sTraceWhy[model] : "draw");
        if (model >= 0 && model < MAX_ACTORS) {
            if (sTraceLastRoom[model] == owner && owner >= 0) {
                float d = vec3_len(vec3_sub(a->pos, sTraceLast[model]));
                if (d > 20.0f) {
                    slog("live: JUMP id=%d %s owner=ST_%03X (%.1f,%.1f,%.1f) -> (%.1f,%.1f,%.1f) d=%.1f "
                         "(not drawn this frame)\n",
                         id, a->name, owner, sTraceLast[model].x, sTraceLast[model].y, sTraceLast[model].z,
                         a->pos.x, a->pos.y, a->pos.z, d);
                    sTraceSkip[model] = 1;
                }
            }
            sTraceLast[model] = a->pos;
            sTraceLastRoom[model] = owner;
            if (owner_room != NULL &&
                (a->pos.x < owner_room->mesh.lo.x - 10.0f || a->pos.x > owner_room->mesh.hi.x + 10.0f ||
                 a->pos.z < owner_room->mesh.lo.z - 10.0f || a->pos.z > owner_room->mesh.hi.z + 10.0f)) {
                slog("live: OUTSIDE id=%d %s owner=ST_%03X pos=(%.1f,%.1f,%.1f) mesh=(%.1f..%.1f, %.1f..%.1f) "
                     "(not drawn this frame)\n",
                     id, a->name, owner, a->pos.x, a->pos.y, a->pos.z, owner_room->mesh.lo.x,
                     owner_room->mesh.hi.x, owner_room->mesh.lo.z, owner_room->mesh.hi.z);
                sTraceSkip[model] = 1;
            }
        }
    }
}

/* a game tick's time (main.c): with seam-log on, the slow ones are named - a crossing's hitch is one of them */
void roomseamless_note_tick(long tick, double ms) {
    if (sDbgLog && ms > 5.0) {
        slog("seam trace: tick %ld took %.1f ms%s\n", tick, ms, sPending ? " (a crossing is in it)" : "");
    }
}

void roomseamless_debug(int what, int on) {
    switch (what) {
    case SEAM_DBG_PORTAL: sDbgPortal = on != 0; break;
    case SEAM_DBG_OUTLINE: sDbgOutline = on != 0; break;
    case SEAM_DBG_TINT: sDbgTint = on != 0; break;
    case SEAM_DBG_LOG: sDbgLog = on != 0; break;
    }
}

void roomseamless_neighbour_debug(int what, int on) {
    switch (what) {
    case SEAM_NB_OBJECTS: sNbObjects = on != 0; break;
    case SEAM_NB_NPCS: sNbNpcs = on != 0; break;
    case SEAM_NB_AI: sNbAi = on != 0; break;
    case SEAM_NB_GHOST:
        slog("neighbour: neighbour-ghost is removed; drawn neighbours are always fully drawn\n");
        break;
    case SEAM_NB_TINT: sNbTint = on != 0; break;
    case SEAM_NB_LOG: sNbLog = on != 0; loot_set_log(sNbLog); break;
    }
}

int roomseamless_neighbour_debug_on(int what) {
    switch (what) {
    case SEAM_NB_OBJECTS: return sNbObjects;
    case SEAM_NB_NPCS: return sNbNpcs;
    case SEAM_NB_AI: return sNbAi;
    case SEAM_NB_GHOST: return 0;   /* (the ghost was removed) */
    case SEAM_NB_TINT: return sNbTint;
    case SEAM_NB_LOG: return sNbLog;
    }
    return 0;
}

void roomseamless_info(char *buf, size_t n) {
    Engine *e = &gEngine;
    HBody *b = hactor_body(gCamDir.player);
    int i, len;

    if (sActRoom != e->room.id || (sActN == 0 && sDropN == 0)) {
        snprintf(buf, n, "seam: ST_%03X has no seam\n", e->room.id);
        return;
    }
    len = snprintf(buf, n, "seam: ST_%03X has %d seam(s), %d dropped\n", e->room.id, sActN, sDropN);
    for (i = 0; i < sDropN && len > 0 && (size_t)len < n; i++) {
        len += snprintf(buf + len, n - (size_t)len, " exit %d NOT USED: %s (the old way out applies; its box is hidden, so it shows void)\n", sDrop[i].exit,
                        sDrop[i].why);
    }
    for (i = 0; i < sActN && len > 0 && (size_t)len < n; i++) {
        const ActiveSeam *s = &sAct[i];
        const Doorway *d = &s->line;

        len += snprintf(buf + len, n - (size_t)len, " exit %d <-> ST_%03X exit %d (%s); gate %s; door swing %.0f; neighbour %s;"
                        " T move %.2f %.2f %.2f turn %.3f\n",
                        s->my_exit, s->other, s->other_exit, d->frame ? "frames" : "layout/auto",
                        gateway_open(&e->room, s->my_exit) == 1 ? "open" : "SHUT", door_swing(&e->room, s->my_exit),
                        nb_find(s->other) != NULL ? "ready" : "not loaded", s->t_ab.m[12], s->t_ab.m[13],
                        s->t_ab.m[14], atan2f(s->t_ab.m[8], s->t_ab.m[0]));
        if (len > 0 && (size_t)len < n && b != NULL && b->has) {
            Vec3 p = vec3(b->pos[0], b->pos[1], b->pos[2]);
            float past = vec3_dot(vec3_sub(p, d->centre), d->normal);

            len += snprintf(buf + len, n - (size_t)len, "   Fiona %.1f units %s the line (across %.1f of %.1f)\n",
                            fabsf(past), past >= 0.0f ? "past" : "before", vec3_dot(vec3_sub(p, d->centre), d->tangent),
                            d->halfwidth);
        }
    }
}

/* neighbour-info: the live set, the drawn rooms, their contents and the last events */
void roomseamless_neighbour_info(char *buf, size_t n) {
    Engine *e = &gEngine;
    int i, id, len, rooms = 0, snaps = 0, follows = 0, actors = 0;

    if (buf == NULL || n == 0) {
        return;
    }
    nb_ensure();
    for (i = 0; i < NB_STATE_MAX; i++) {
        snaps += sNbState[i].used;
    }
    for (i = 0; i < FOLLOW_MAX; i++) {
        follows += sFollow[i].used;
    }
    for (i = 0; i < SEAM_ACT_MAX; i++) {
        if (sNb[i].id < 0) {
            continue;
        }
        rooms++;
        for (id = 0; id < HACTOR_MAX; id++) {
            HBody *b = hactor_body(id);

            if (b != NULL && b->has && b->room == sNb[i].id && roomseamless_actor_model(id) >= 0) {
                actors++;
            }
        }
    }
    len = snprintf(buf, n,
                   "neighbour: objects %d npcs %d ai %d tint %d log %d; %d room(s), %d snapshot(s), "
                   "%d follower(s), %d actor(s) in the drawn rooms\n",
                   sNbObjects, sNbNpcs, sNbAi, sNbTint, sNbLog, rooms, snaps, follows, actors);
    for (i = 0; i < SEAM_ACT_MAX && len > 0 && (size_t)len < n; i++) {
        NbRoomState *st;
        int props = 0, k;

        if (sNb[i].id < 0) {
            continue;
        }
        for (k = 0; k < MAX_PROPS; k++) {
            Prop *p = props_get(k);

            if (p != NULL && p->shown && p->room == sNb[i].id) {
                props++;
            }
        }
        st = nb_state(sNb[i].id, 0);
        len += snprintf(buf + len, n - (size_t)len,
                        "  ST_%03X: placed %d, doors %d, loot %d, things %d, props %d, look %s; snapshot %ld tick(s) old\n",
                        sNb[i].id, sNb[i].placed.n,
                        sNb[i].doors[0].present + sNb[i].doors[1].present + sNb[i].doors[2].present +
                            sNb[i].doors[3].present + sNb[i].doors[4].present + sNb[i].doors[5].present +
                            sNb[i].doors[6].present + sNb[i].doors[7].present,
                        loot_room_count(sNb[i].id), things_room_count(sNb[i].id), props,
                        sNbLook[i].has_fog ? "fog" : "own", st != NULL ? (long)e->ticks - st->at : -1L);
    }
    if (len > 0 && (size_t)len < n) {
        len += snprintf(buf + len, n - (size_t)len,
                        "  last handover: %s\n  last sight/hear: %s\n  last refused stalker-in: %s\n",
                        sLastHandover[0] ? sLastHandover : "none", sLastSight[0] ? sLastSight : "none",
                        sLastRefused[0] ? sLastRefused : "none");
    }
}

/* ---- the look (fog, tint, bloom) across a doorway ----
 * The played room's look is one set of numbers for the whole picture, so it changed all at once
 * when the played room did. Near a seam it is blended with the other room's by how far the eye is
 * from the plane - half and half on the plane, all the played room's from `LOOK_REACH` units away -
 * the same on both sides of it, so a handover (which swaps which room is "played") does not show. */
#define LOOK_REACH 80.0f
#define LOOK_SIDE 40.0f   /* how far beside the opening the blend still reaches */

static float lerpf(float a, float b, float f) {
    return a + (b - a) * f;
}

/* one colour (r g b a) of the two looks: a side without the effect has the other's colour and no
 * strength, so only the strength fades */
static void mix_colour(float *out, const float *a, int has_a, const float *b, int has_b, float f) {
    float ca[4], cb[4];
    int k;

    memcpy(ca, has_a ? a : b, sizeof(ca));
    memcpy(cb, has_b ? b : a, sizeof(cb));
    if (!has_a) {
        ca[3] = 0.0f;
    }
    if (!has_b) {
        cb[3] = 0.0f;
    }
    for (k = 0; k < 4; k++) {
        out[k] = lerpf(ca[k], cb[k], f);
    }
}

static void look_mix(RoomLook *a, const RoomLook *b, float f) {
    RoomLook o = *a;

    if (a->has_fog || b->has_fog) {
        mix_colour(o.fog_near_color, a->fog_near_color, a->has_fog, b->fog_near_color, b->has_fog, f);
        mix_colour(o.fog_far_color, a->fog_far_color, a->has_fog, b->fog_far_color, b->has_fog, f);
        o.fog_near = a->has_fog && b->has_fog ? lerpf(a->fog_near, b->fog_near, f) : a->has_fog ? a->fog_near : b->fog_near;
        o.fog_far = a->has_fog && b->has_fog ? lerpf(a->fog_far, b->fog_far, f) : a->has_fog ? a->fog_far : b->fog_far;
        o.fog_early = a->has_fog ? a->fog_early : b->fog_early;
        o.has_fog = 1;
    }
    if (a->has_tint || b->has_tint) {
        mix_colour(o.tint_glow, a->tint_glow, a->has_tint, b->tint_glow, b->has_tint, f);
        mix_colour(o.tint_contrast, a->tint_contrast, a->has_tint, b->tint_contrast, b->has_tint, f);
        o.tint_sharp = a->has_tint ? a->tint_sharp : b->tint_sharp;
        o.has_tint = 1;
    }
    if (a->has_bloom || b->has_bloom) {
        mix_colour(o.bloom, a->bloom, a->has_bloom, b->bloom, b->has_bloom, f);
        if (!a->has_bloom) {
            o.bloom_subtract = b->bloom_subtract;
            o.bloom_mode = b->bloom_mode;
        }
        o.has_bloom = 1;
    }
    *a = o;
}

int roomseamless_look(struct Engine *ee, Vec3 eye, RoomLook *look) {
    Engine *e = (Engine *)ee;
    int i, best = -1;
    float best_f = 0.0f;

    if (!seam_on() || !sInit || sActRoom != e->room.id || look == NULL) {
        return 0;
    }
    for (i = 0; i < sActN; i++) {
        const Doorway *d = &sAct[i].line;
        Vec3 rel = vec3_sub(eye, d->centre);
        float dist = -vec3_dot(rel, d->normal);   /* (before the plane: positive) */
        float lateral = fabsf(vec3_dot(rel, d->tangent)) - d->halfwidth;
        float f;
        int k;

        for (k = 0; k < SEAM_ACT_MAX && sNb[k].id != sAct[i].other; k++) {
        }
        if (k >= SEAM_ACT_MAX || door_swing(&e->room, sAct[i].my_exit) < SEAMLESS_DOOR_SHUT ||
            fabsf(eye.y - d->centre.y) > SEAMLESS_LEVEL + d->height) {
            continue;
        }
        if (dist > LOOK_REACH || dist < -LOOK_REACH || lateral > LOOK_SIDE) {
            continue;
        }
        lateral = lateral > 0.0f ? lateral : 0.0f;
        f = 0.5f - 0.5f * (dist / LOOK_REACH);
        f *= 1.0f - lateral / LOOK_SIDE;
        if (f > best_f) {
            best_f = f;
            best = k;
        }
    }
    if (best < 0 || best_f <= 0.0005f) {
        return 0;
    }
    look_mix(look, &sNbLook[best], best_f);
    return 1;
}
/* ---- the doorways' void boxes (the shells that hid what lies beyond them) ---- */

int roomseamless_hide_draw(const Room *r, const MeshDraw *d) {
    const uint8_t *mask;

    if (!seam_on() || r == NULL || d == NULL || r->id < 0) {
        return 0;
    }
    if (r->mesh.d == NULL || (const uint8_t *)d < (const uint8_t *)r->mesh.d ||
        (const uint8_t *)d >= (const uint8_t *)(r->mesh.d + r->mesh.nd)) {
        return 0;   /* (a moving batch: not the still room's shell) */
    }
    mask = void_mask(r);
    return mask != NULL && mask[d - r->mesh.d];
}