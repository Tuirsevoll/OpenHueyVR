/* A headset session (OpenXR). The game's camera stays where the scripts put it; each eye is that
 * camera plus the headset's pose. With no call to vr_open (tests, --hidden) nothing here runs. */
#ifndef VR_H
#define VR_H

#include "../core/mathx.h"
#include "platform.h"   /* (Input: the desktop tick reads the frame's keys and mouse) */

#include <stdint.h>

/* The VR options (scripts/vr-options.fs: the player's, kept in <user>/vr-options.fs). Each one is a
 * choice the game had no choice about before: it is as the game was until the player picks
 * otherwise. C reads them as it runs; the VR options menu writes them through the `vr.` field
 * words (forth/bind_engine.c). */
typedef struct VrOptions {
    int32_t turn_snap;        /* 0: smooth turning (as before), 1: a snap a push of the turn stick */
    float snap_degrees;       /* a snap's angle: 15 .. 90 */
    int32_t comfort;          /* the comfort vignette while she is moving: 0 off, 1 on */
    float comfort_strength;   /* how dark its corners go: the page's 0.25 low, 0.5 med, 0.75 high */
    int32_t teleport;         /* 0: the stick walks her (as before), 1: a stick flick teleports */
    int32_t teleport_mode;    /* 0: the flick always goes `teleport_reach`; 1: it starts near and
                               * grows the longer the stick is held (up to teleport_reach) */
    float teleport_reach;     /* how far a teleport goes, or the furthest it grows to, metres */
    int32_t room_loading;     /* 0: Original (the old room change and its fade), 1: Seamless
                               * (test): the doorway's other room drawn beside it and walked
                               * through with no fade or jump (game/roomseamless.c) */
    int32_t seated;           /* seated: her eye height is the seated one, never the floor's */
    float seated_height;      /* the eye height seated play is sized to, metres (1.6: as standing) */
    float seated_offset;      /* retired: kept so an older options file still loads (the view's
                               * height offset row is gone; nothing reads it any more) */
    int32_t left_handed;      /* the sticks and the face buttons swapped between the hands */
    int32_t whisper_open;     /* the microphone: 0 B holds it (PTT), 1 open mic */
    int32_t whisper_debug;    /* the speech subtitles: 0 off, 1 the command alone, 2 the command and
                               * the words Whisper heard (the name is kept: it is the saved field) */
    int32_t calibrate_start;  /* the start-up height calibration: a first run, or asked for */
    int32_t cutscene_first_person;   /* retired: kept so an older options file still loads; nothing
                                      * reads it and no row writes it (a cutscene keeps its screen) */
    /* what a height calibration left (no row of its own: the page's calibrate row and the title's
     * first-run step set it, vr-options.fs keeps it) */
    float eye_height;         /* her eyes above the floor, metres */
    float body_scale;         /* a metre of head motion in the world's units (1: as measured) */
    int32_t calibrated;       /* 1 once a calibration has been kept */
    /* the headset crouch (scripts/story/crouch.fs): shares of the standing eye height */
    float crouch_deadzone;    /* below this drop, no crouch animation at all */
    float crouch_on;          /* the hide flag on at this drop */
    float crouch_off;         /* ... and off only above this one (the hysteresis) */
    float sneak_speed;        /* the crouch walk's share of a walk, and its animation rate (0.45) */
    /* the 3-D audio (platform/saudio.*): binaural effects through the headset's HRTF - and, with
     * them, the muffling of what a wall or a shut door is between (0: the game's own left / right,
     * as it was) */
    int32_t audio3d;          /* 1: placed sounds through the HRTF (the occlusion muffling is off
                               * for now: sound3d.c SOUND3D_OCCLUSION); off: the original stereo */
    /* the hiding spots a player walks into (scripts/story/vr-hiding.fs): a door drawn see-through
     * while she is fully hidden, instead of the flat screen's camera on the stalker */
    int32_t hide_door_see_through;   /* 1: the active hiding spot's doors at about half alpha */
    /* the panic's effects and Fiona's panic run (scripts/panic.fs, scripts/fiona/fear.fs;
     * docs/subsystems/panic.md): what the player may turn off for photosensitivity, the run's
     * stumbles, the heartbeat's haptics. Each 0 off / 1 on; the haptics 0 off, 1 half, 2 full.
     * The defaults are the VR options page's Reduced preset - the grey tint alone, the stumbles
     * and the full beat kept; the world's freeze and her scream at full panic are not settings. */
    int32_t panic_tint;       /* 1: the grey / darkening tint each heartbeat */
    int32_t panic_smear;      /* 1: the frame held and blended in again (the heartbeat's smear) */
    int32_t panic_zoom;       /* 1: the screen drawn 16 bigger over itself (the first frames) */
    int32_t panic_negative;   /* 1: the negative as her panic starts */
    int32_t panic_shake;      /* 1: the camera shaken by her panic */
    int32_t panic_stumbles;   /* 1: she stumbles, and may fall, running blindly into things */
    int32_t panic_haptics;    /* the beat on the controllers: 0 off, 1 half, 2 full */
    int32_t item_prop_debug;  /* 1: small RGB axes at a held item's mod model and the wrist it sits on */
    /* the VR body (platform/../game/vrbody.c): VRIK's first-person head */
    int32_t body_fp_head;     /* 1: the head and the choker go from her first-person view (the neck
                               * and the head collapsed - VRIK's shrink); 0: left as they are */
    /* the VR body's camera seat in her head (vrbody.c EYE_BACK_M/EYE_UP_M): the camera a little
     * behind her eyes, toward the centre of her head, and a touch higher - her space, metres */
    float cam_back;           /* 0..0.12 m behind her eyes */
    float cam_up;             /* -0.05..0.05 m, + toward the ceiling */
    /* the body calibration's second half (vr_calibrate: the same action as the eye height): the
     * player's reach, the furthest a controller went from the head while it was measured, metres.
     * 0: not measured - the body sizes the arm from the eye height (vrbody.c) */
    float arm_reach;
    /* the desktop VR test (vr_desktop.c): the game as VR, in a window, with no OpenXR session - a
     * simulated head on the mouse and the pad, and a hand ray. The row's own note is that it takes
     * the next launch: a session is chosen before the options file is read. --vr-desktop and
     * $HGA_VR_DESKTOP / $OPENHUEY_VR_DESKTOP ask for it too, and win over this row. */
    int32_t desktop_test;
} VrOptions;
extern VrOptions gVrOptions;

/* ---- the desktop VR test: this launch's choice, and what the session became ---- */
/* before vr_open: 1 asks for the desktop session (no OpenXR). The options' saved row is read
 * first (main.c), so the flag and the environment win. 1 if this launch asked for it. */
int vr_desktop_request(int on);
int vr_desktop_wanted(void);
/* the session running is the desktop one (vr_active() and this: the picture is a window) */
int vr_desktop_active(void);
/* one frame's desktop input: main.c calls it after platform_poll, every frame (a look belongs to
 * the frame, not to the 30-a-second ticks). Nothing when a headset has the session. */
void vr_desktop_tick(const Input *in);
/* the free camera (F3) has the camera and the mouse: the desktop head's own look, stick and
 * buttons stand aside (bind_engine.c freecam_tick sets this; D5). */
void vr_desktop_freed(int on);

int vr_open(void);          /* the session, ready to draw; 0 on failure */
void vr_close(void);
/* crouching by the headset (story/crouch.fs): how far it is below her standing eyes, in metres
 * (the floor's own measurement, so a recenter keeps it); 0 seated, out of a headset, or before a
 * height is measured */
float vr_crouch_depth(void);
/* ... and the same as a share of the standing eye height, 0..1: the crouch's own measure. Position
 * only: a head tilt or a look down does not change it. */
float vr_crouch_fraction(void);
/* the camera's and the hands' anchor while the headset crouch is active: her standing eye height
 * is kept, so her body crouches or walks under it, and the eyes and hands stay at the player's
 * head instead of following the body down (a recenter forgets the kept height) */
float vr_crouch_anchor(float eye_y);
void vr_set_crouch_active(int on);
void vr_crouch_forget_anchor(void);
int vr_active(void);

/* one headset frame. 0: the session ended (do not draw, do not vr_end_frame) */
int vr_begin_frame(void);
int vr_should_render(void); /* this frame wants both eyes */
void vr_end_frame(void);

int vr_eye_count(void);
/* the eye the picture being drawn is for (0, 1; -1 the window's own, or none begun): the post's
 * per-eye effects keep one copy each (the panic's frame blend, post.c) */
int vr_eye_active(void);
/* while locked, an eye is only its offset from the head: a cutscene or story shot keeps the
 * scripted camera in front of the player. Head look applies again once this is cleared. */
void vr_lock_pose(int on);
/* a 4:3 screen in tracking space, level, in front of the player. It is placed when it first
 * appears, and again after vr_screen_face. After that it stays at that spot: looking around
 * does not move it. corners: bottom left, bottom right, top left, top right. */
void vr_cutscene_screen(int active, Vec3 corners[4]);
/* this eye's view of tracking space, head pose included (the UI panel lives there) */
int vr_head_view(int eye, Mat4 *view);
/* 1 once a neutral head pose has been captured. Until then the view is not drawn. */
int vr_tracking(void);
/* gameplay view of the head, parked on the caller’s camera: rotation and position relative
 * to the neutral pose (lean and duck), with a long walk clamped. 0 when there is no pose yet. */
int vr_body_view(Mat4 *view);
/* one eye on that head: her eyes apart by the calibrated scale, rotation from the headset */
int vr_eye_body(int eye, Mat4 *view);
/* stand straight and call this: the headset's height above the floor becomes the eye height,
 * and the world scale becomes Fiona's height over that. It also starts the reach's measurement
 * (the arms, six seconds: hold them out) whose value lands in gVrOptions.arm_reach. 0 if the
 * headset has no height. */
int vr_calibrate(float *height_m, float *scale);
/* the reach is being measured (the option row says "Arms out..."); 1 while it is */
int vr_arm_pending(void);
/* 1 once when the reach has just been measured: the scripts save the options then, and the call
 * takes it (clears it) */
int vr_arm_save(void);
void vr_set_height(float height_m);
void vr_set_scale(float scale);
void vr_body(float *height_m, float *scale);
/* the headset's yaw relative to where it was at startup (radians, right is positive) */
float vr_head_yaw(void);
/* the yaw movement should use: her facing plus where the headset is looking */
void vr_set_move_yaw(float yaw);
float vr_move_yaw(void);
/* game heading of the rendered look (0 along +z), for interaction tests */
void vr_set_face_yaw(float yaw);
float vr_face_yaw(void);
/* the movement stick: x right, y down, length 1 past the dead zone (0 0 at rest). Left-handed
 * play puts it on the right controller. */
void vr_stick(float *x, float *y);
/* Quest buttons, in the game’s order (circle, square, …, select). down is held; pressed is this tick. */
int vr_pad_down(int button);
int vr_pad_pressed(int button);
void vr_pad_clear(void);   /* a tick took the presses (and the stick's gesture) */
int vr_run_on(void);       /* the movement stick's click toggles this */
int vr_talk_held(void);    /* the Whisper button held: B, or Y in left-handed play */
/* the turn stick x, -1..1, after the dead zone. Left-handed play puts it on the left controller. */
float vr_right_stick(void);
/* the turn stick's Hewie gesture this tick: 0 up (go / attack), 1 down (come), 2 its click (stay),
 * -1 none. Only a quick, straight push from the centre counts (see turn_gesture in vr.c). The
 * gesture holds until the tick ends (vr_pad_clear), as a key press does. */
int vr_gesture_now(void);
/* a menu is up (a pause, the status screen, the console): the triggers page the tabs left / right
 * instead of crouching and kicking */
void vr_menu_mode(int on);
/* 1 while a menu is up (the same state vr_menu_mode sets): the crouch trigger pages, not crouches */
int vr_menu_up(void);
/* the crouch trigger's share of the standing eyes (0..1): the view's own crouch, so a trigger
 * crouch lowers the camera as a physical one does (scripts/story/crouch.fs) */
void vr_crouch_key(float share);
void vr_add_turn(float yaw);
float vr_take_turn(void);
float vr_peek_turn(void);   /* the turn waiting, taken or not (the picture blends towards it) */
/* the right stick's snap turn waiting, in radians (0: none): a push of the turn stick past its
 * threshold, once, the angle the options' snap has. The scripts take it (vr-snap). */
float vr_snap_take(void);
void vr_request_recenter(void);
int vr_take_recenter(void);
/* her eyes in the world, and the yaw the headset's neutral look uses. Hands and grabs sit on this. */
void vr_anchor_set(int on, Vec3 eye, float yaw);
int vr_anchor_get(Vec3 *eye, float *yaw);
/* one controller in that same space: `at` is metres from the neutral head, already in world units.
 * forward is where the controller points, up is the back of the hand. grip closes the three fingers,
 * index curls the pointing finger, thumb is 1 while it rests in. */
typedef struct VrController {
    int tracked;
    Vec3 at;                 /* world units from the neutral head, camera axes */
    Vec3 right, up, forward; /* grip pose axes in that same space: +X, +Y, and -Z */
    float grip, index, thumb;
} VrController;
int vr_controller(int hand, VrController *out);   /* 0 left, 1 right */
int vr_hands_tracked(void);
/* a short pulse on that controller. amplitude is 0..1. No session: nothing. */
void vr_haptic(int hand, float amplitude, float seconds);
/* the headset in the room, the same point the eyes are drawn from. 0 if it is not tracking. */
int vr_head_at(Vec3 *out);
/* the headset in the same space and units as a controller's `at`. 0 if it is not tracking. */
int vr_head_local(Vec3 *out);
/* horizontal forward in that space, where the headset is looking. 0 if it is not tracking. */
int vr_head_forward(Vec3 *out);
/* The headset's look this frame: `pitch` positive looking down (radians), `forward` where it looks
 * and `up` the back of the head, in the same camera axes as a controller's (not turned by the
 * anchor). Any of them may be NULL. 0 if it is not tracking. */
int vr_head_look(float *pitch, Vec3 *forward, Vec3 *up);
/* the next panel placement is once, in front of the current look, and then stays put */
void vr_screen_face(void);
void vr_screen_loose(int on);   /* kept for callers; the panel does not follow the head */
/* the comfort vignette at the strength chosen, for a moment: the options page asks when its row
 * changes, so a player can see what they picked without walking */
void vr_comfort_preview(void);
int vr_comfort_previewing(void);
/* this eye's image. `view` maps camera space onto the eye (headset pose, in world units);
 * `proj` is its OpenXR field of view over the camera's near and far. `fbo` is the swapchain. */
int vr_eye_begin(int eye, float znear, float zfar, int *w, int *h, Mat4 *proj, Mat4 *view, unsigned *fbo);
void vr_eye_end(int eye);

#endif
