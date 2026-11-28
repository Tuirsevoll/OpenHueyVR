/* The desktop VR test (vr_desktop.h): the vr.h session with no OpenXR.
 *
 * A headset is not needed: a simulated head - the mouse and the pad look, the keyboard and the left
 * stick walk - and a right hand ray stand in for the player, and the picture is one mono eye into
 * the SDL window. Everything the game draws goes through the same vr_eye_begin / draw_scene /
 * platform_mirror path a headset's eye does (main.c draw_frame), so portals, stencil reflections,
 * the VR body and the hands are the same code; only this back-end's pose and input are new.
 *
 * Conventions, the headset's (vr.c): the play space's origin is the neutral head, metres, Y up and
 * -Z forward; the head's own yaw is positive to the *left* (a quaternion's yaw about +Y), and a
 * look's pitch is positive looking *down*. The view matrices are the eye's inverse pose in that
 * space, exactly as pose_to_view builds them there.
 *
 * The body scale (vr.body-scale, seated play) divides a head motion into the world's units, as the
 * headset path does; the eye height is the saved one (1.73 m until a headset calibration).
 */
#include "vr_desktop.h"

#include "gl.h"
#include "platform.h"
#include "vrlog.h"
#include "../game/camera.h"

#include <SDL3/SDL.h>

#include <math.h>
#include <stdio.h>
#include <string.h>

#ifndef GL_FRAMEBUFFER_SRGB
#define GL_FRAMEBUFFER_SRGB 0x8DB9
#endif

#define VRD_UNITS 12.5f   /* (VR_UNITS_PER_METER: Fiona is 1.6 m at 20 units) */
#define VRD_EYE_DEFAULT 1.73f
#define VRD_FOV_H (85.0f * 3.14159265f / 180.0f)   /* (horizontal: the eye's picture, by the window's shape) */
#define VRD_PITCH_MAX 1.45f
#define VRD_TURN_PER_PIXEL 0.0022f
#define VRD_TURN_STICK_DEG 3.5f   /* (a smooth turn's whole stick, degrees a 30th of a second) */
#define VRD_STICK_DEAD 0.25f
#define VRD_SNAP_AT 0.70f
#define VRD_SNAP_REARM 0.35f
#define VRD_HAND_NEAR 0.40f
#define VRD_HAND_FAR 2.00f
#define VRD_HAND_START 0.90f
#define VRD_CROUCH_RATE 2.5f      /* (metres a second the simulated head goes down) */

/* ---- the session ---- */
static int sWant;        /* this launch asked for it (vr_desktop_request) */
static int sOn;          /* the session is up */
static int sFrameOn;     /* between begin and end frame */
static int sEyeOpen = -1;

/* the head: a pose in play space (metres), the neutral head at the origin */
static float sEyeH = VRD_EYE_DEFAULT;   /* the player's eyes above the floor, standing */
static float sYaw, sPitch;              /* radians: yaw + right (the game's camera), pitch + up */
static float sDrop;                     /* metres the simulated head has dropped (a crouch: 0 or less) */

/* the right hand's ray: a distance along the look, and its fingers */
static float sHandDist = VRD_HAND_START;
static float sGrip, sIndex, sThumb;

/* the frame's picture: one eye, its colour and depth+stencil */
static unsigned sTex, sDepthRb, sFbo;
static int sFboW, sFboH;

/* this frame's inputs (vrd_tick) */
static int sDown[8], sPressed[8];
static float sStickX, sStickY, sRightX;
static int sRun, sTalk;
static int sFreed;                     /* the free camera (F3) has the camera and the mouse */
static int sGesture = -1;              /* 0 up, 1 down (the pad's d-pad): a tick takes it */
static float sSnapTurn;
static int sSnapArmed = 1;
static int sTurnClick;                 /* the turn stick's click, last frame (R3: recenter) */
static int sCaptured;                  /* the window has the mouse (a first-person look) */
static int sMouseWasDown, sEscWasDown; /* edges: a click captures, Esc lets go */
static float sTurn;                    /* vr_add_turn's, waiting for the tick */
static int sRecenterReq, sAlignRecenter;
static int sMenuMode;
static int sLockPose;
static int sCrouchOn, sCrouchHave;
static int sCrouchHeld;                /* a crouch is asked for (Ctrl, the pad's L1) */
static float sCrouchStandY, sCrouchLastEye, sCrouchKey;
static float sMoveYaw, sFaceYaw;

/* the panel a menu or a cutscene sits on */
static int sScreenOn, sScreenSnap;
static Vec3 sScreen[4];

/* the anchor the body and the hands sit on (main.c sets it every frame) */
static int sAnchorOn;
static Vec3 sAnchorEye;
static float sAnchorYaw;

/* the height capture, once, and the comfort ring's preview */
static int sEyeSet;
static Uint64 sPreviewAt;

static float clampf(float v, float lo, float hi) {
    return v < lo ? lo : v > hi ? hi : v;
}

/* a metre of head motion in the world's units: seated play's own height, else the calibration's */
static float body_scale(void) {
    if (gVrOptions.seated) {
        float h = gVrOptions.seated_height;

        return (h >= 0.8f && h <= 2.3f) ? clampf(1.6f / h, 0.4f, 2.0f) : 1.0f;
    }
    return gVrOptions.body_scale > 0.001f ? gVrOptions.body_scale : 1.0f;
}

/* her eyes above the floor with nothing measured (a headset has not been on): 1.73 m */
static float standing_eye_height(void) {
    float h = gVrOptions.seated ? gVrOptions.seated_height : gVrOptions.eye_height;

    if (gVrOptions.calibrated && h >= 0.8f && h <= 2.3f) {
        return h;
    }
    return VRD_EYE_DEFAULT;
}

/* the head above the floor now: standing, less the crouch's drop */
static float head_height(void) {
    return sEyeH + sDrop;
}

static Vec3 head_forward(void) {
    return vec3(sinf(sYaw) * cosf(sPitch), sinf(sPitch), -cosf(sYaw) * cosf(sPitch));
}

static Vec3 head_up(void) {
    return vec3(-sinf(sYaw) * sinf(sPitch), cosf(sPitch), cosf(sYaw) * sinf(sPitch));
}

/* the head's inverse pose: camera space onto the eye (pose_to_view, vr.c) */
static Mat4 head_view(void) {
    Camera c;

    memset(&c, 0, sizeof(c));
    c.pos = vec3(0.0f, sDrop / body_scale(), 0.0f);   /* (a head motion's size: the world's scale) */
    c.yaw = sYaw;
    c.pitch = sPitch;
    c.fov = 1.0f;
    c.znear = 0.1f;
    c.zfar = 20000.0f;
    c.up = 1.0f;
    c.roll = 0.0f;
    return camera_view(&c);
}

/* one eye's projection: a symmetric field of view, horizontal VRD_FOV_H, by the eye's shape */
static Mat4 eye_proj(float znear, float zfar, int w, int h) {
    float aspect = h > 0 ? (float)w / (float)h : 1.0f;
    float vfov = 2.0f * atanf(tanf(VRD_FOV_H * 0.5f) / (aspect > 0.01f ? aspect : 1.0f));

    return mat4_perspective(vfov, aspect, znear, zfar);
}

static void fbo_release(void) {
    if (sFbo != 0) {
        glDeleteFramebuffers(1, &sFbo);
        sFbo = 0;
    }
    if (sDepthRb != 0) {
        glDeleteRenderbuffers(1, &sDepthRb);
        sDepthRb = 0;
    }
    if (sTex != 0) {
        glDeleteTextures(1, &sTex);
        sTex = 0;
    }
    sFboW = sFboH = 0;
}

/* the eye's picture: colour, and the depth + stencil a headset's swapchain carries (the renderer's
 * reflections test the stencil) */
static int fbo_make(int w, int h) {
    const float black[4] = {0.0f, 0.0f, 0.0f, 1.0f};

    if (sFbo != 0 && w == sFboW && h == sFboH) {
        return 1;
    }
    fbo_release();
    glCreateTextures(GL_TEXTURE_2D, 1, &sTex);
    glTextureStorage2D(sTex, 1, GL_RGBA8, w, h);
    glTextureParameteri(sTex, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTextureParameteri(sTex, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glCreateRenderbuffers(1, &sDepthRb);
    glNamedRenderbufferStorageMultisample(sDepthRb, 1, GL_DEPTH32F_STENCIL8, w, h);
    glCreateFramebuffers(1, &sFbo);
    glNamedFramebufferTexture(sFbo, GL_COLOR_ATTACHMENT0, sTex, 0);
    glNamedFramebufferRenderbuffer(sFbo, GL_DEPTH_STENCIL_ATTACHMENT, GL_RENDERBUFFER, sDepthRb);
    glNamedFramebufferDrawBuffer(sFbo, GL_COLOR_ATTACHMENT0);
    if (glCheckNamedFramebufferStatus(sFbo, GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE) {
        fprintf(stderr, "vr: the desktop test's eye framebuffer is not complete\n");
        fbo_release();
        return 0;
    }
    glClearNamedFramebufferfv(sFbo, GL_COLOR, 0, black);
    sFboW = w;
    sFboH = h;
    return 1;
}

/* ---- the session's own state (vr_api.c's wrappers read these) ---- */

int vrd_request(int on) {
    sWant = on ? 1 : 0;
    return sWant;
}

int vrd_wanted(void) { return sWant; }

int vrd_active(void) { return sOn; }

int vrd_tracking(void) { return sOn; }

int vrd_eye_count(void) { return sOn ? 1 : 0; }

int vrd_eye_active(void) { return sEyeOpen; }

int vrd_should_render(void) { return sOn && sFrameOn; }

int vrd_open(void) {
    if (!sWant) {
        return 0;
    }
    if (sOn) {
        return 1;
    }
    sEyeH = standing_eye_height();
    sEyeSet = gVrOptions.calibrated;
    sYaw = sPitch = 0.0f;
    sDrop = 0.0f;
    sHandDist = VRD_HAND_START;
    sGrip = sIndex = sThumb = 0.0f;
    sDown[0] = sDown[1] = sDown[2] = sDown[3] = 0;
    sDown[4] = sDown[5] = sDown[6] = sDown[7] = 0;
    memset(sPressed, 0, sizeof(sPressed));
    sStickX = sStickY = sRightX = 0.0f;
    sRun = sTalk = 0;
    sSnapTurn = sTurn = 0.0f;
    sSnapArmed = 1;
    sTurnClick = 0;
    sRecenterReq = sAlignRecenter = 0;
    sMenuMode = sLockPose = 0;
    sCrouchOn = sCrouchHave = 0;
    sCrouchKey = 0.0f;
    sAnchorOn = 0;
    sScreenOn = sScreenSnap = 0;
    sPreviewAt = 0;
    sFrameOn = 0;
    sEyeOpen = -1;
    sCaptured = 0;
    sMouseWasDown = 0;
    sEscWasDown = 0;
    sOn = 1;
    platform_swap_interval(1);   /* (the monitor paces the frames here: no runtime does) */
    platform_title("OpenHuey - desktop VR test");
    VRLOGP("vr: desktop test mode - no OpenXR. Eye %.2f m, world scale %.3f, %.0f deg across, "
           "one mono eye into the window\n",
           (double)sEyeH, (double)body_scale(), (double)(VRD_FOV_H * 180.0f / 3.14159265f));
    fprintf(stderr, "vr: desktop test mode (no headset) - seamless room loading on for this session\n");
    return 1;
}

void vrd_close(void) {
    if (!sOn) {
        return;
    }
    fbo_release();
    platform_mouse_capture(0);
    sCaptured = 0;
    sOn = 0;
    sFrameOn = 0;
    sEyeOpen = -1;
}

int vrd_begin_frame(void) {
    if (!sOn) {
        return 0;
    }
    sFrameOn = 1;
    sEyeOpen = -1;
    return 1;
}

void vrd_end_frame(void) {
    sFrameOn = 0;
    sEyeOpen = -1;
}

int vrd_eye_begin(int eye, float znear, float zfar, int *w, int *h, Mat4 *proj, Mat4 *view, unsigned *fbo) {
    int sw = 0, sh = 0;

    if (!sOn || !sFrameOn || eye != 0 || w == NULL || h == NULL || proj == NULL || view == NULL || fbo == NULL) {
        return 0;
    }
    platform_size(&sw, &sh);
    if (sw < 16) {
        sw = 16;
    }
    if (sh < 16) {
        sh = 16;
    }
    if (!fbo_make(sw, sh)) {
        return 0;
    }
    sEyeOpen = 0;
    *w = sw;
    *h = sh;
    *proj = eye_proj(znear, zfar, sw, sh);
    *view = sLockPose ? mat4_identity() : head_view();   /* (a cutscene keeps the scripted camera) */
    *fbo = sFbo;
    glBindFramebuffer(GL_FRAMEBUFFER, sFbo);
    glDisable(GL_FRAMEBUFFER_SRGB);
    return 1;
}

void vrd_eye_end(int eye) {
    (void)eye;
    sEyeOpen = -1;
    glBindFramebuffer(GL_FRAMEBUFFER, 0);
    glFlush();
}

/* this eye's view of tracking space, head pose included: the UI panel lives there */
int vrd_head_view(int eye, Mat4 *view) {
    if (view == NULL || !sOn || eye != 0) {
        return 0;
    }
    *view = head_view();
    return 1;
}

/* the gameplay view of the head: its rotation and its crouch, in the world's units */
int vrd_body_view(Mat4 *view) {
    static float sScaleWas;

    if (view == NULL || !sOn) {
        return 0;
    }
    if (!sEyeSet && !gVrOptions.calibrated) {
        gVrOptions.eye_height = head_height();   /* (standing as the session started: hers, no crouch yet) */
        sEyeSet = 1;
    }
    if (sScaleWas != 0.0f && sScaleWas != body_scale()) {
        sRecenterReq = 1;   /* (the world's size changed: the view is anchored again) */
    }
    sScaleWas = body_scale();
    *view = head_view();
    return 1;
}

/* one eye on that head: the desktop's is mono, so the eye is the head */
int vrd_eye_body(int eye, Mat4 *view) {
    if (view == NULL || !sOn || eye != 0) {
        return 0;
    }
    *view = head_view();
    return 1;
}

float vrd_head_yaw(void) { return -sYaw; }   /* (vr.h's: positive is a left turn) */

void vrd_set_move_yaw(float yaw) { sMoveYaw = yaw; }
float vrd_move_yaw(void) { return sMoveYaw; }
void vrd_set_face_yaw(float yaw) { sFaceYaw = yaw; }
float vrd_face_yaw(void) { return sFaceYaw; }

int vrd_head_local(Vec3 *out) {
    if (out == NULL || !sOn) {
        return 0;
    }
    *out = vec3(0.0f, sDrop * VRD_UNITS / body_scale(), 0.0f);
    return 1;
}

int vrd_head_at(Vec3 *out) {
    Vec3 p;
    float sy, cy;

    if (out == NULL || !sOn || !vrd_head_local(&p) || !sAnchorOn) {
        return 0;
    }
    sy = sinf(sAnchorYaw);
    cy = cosf(sAnchorYaw);
    *out = vec3(sAnchorEye.x + cy * p.x - sy * p.z, sAnchorEye.y + p.y, sAnchorEye.z + sy * p.x + cy * p.z);
    return 1;
}

int vrd_head_forward(Vec3 *out) {
    if (out == NULL || !sOn) {
        return 0;
    }
    *out = vec3(sinf(sYaw), 0.0f, -cosf(sYaw));
    return 1;
}

int vrd_head_look(float *pitch, Vec3 *forward, Vec3 *up) {
    if (!sOn) {
        return 0;
    }
    if (pitch != NULL) {
        *pitch = -sPitch;   /* (vr.h's: positive looking down) */
    }
    if (forward != NULL) {
        *forward = head_forward();
    }
    if (up != NULL) {
        *up = head_up();
    }
    return 1;
}

/* ---- the crouch (story/crouch.fs) ---- */
float vrd_crouch_depth(void) {
    float d;

    if (gVrOptions.seated || !sOn) {
        return 0.0f;
    }
    d = sEyeH - head_height();
    return d > 0.0f ? d : 0.0f;
}

float vrd_crouch_fraction(void) {
    float d = vrd_crouch_depth();
    float h = sEyeH;

    if (gVrOptions.seated || h < 0.5f || h > 3.0f) {
        return 0.0f;
    }
    d /= h;
    return d < 0.0f ? 0.0f : d > 1.0f ? 1.0f : d;
}

void vrd_set_crouch_active(int on) { sCrouchOn = on ? 1 : 0; }

/* a virtual crouch (the pad's L1, the keyboard's Ctrl) lowers the head; this is its share, kept as
 * vr.c keeps it so a script that sets it directly still works */
void vrd_crouch_key(float share) {
    sCrouchKey = share < 0.0f ? 0.0f : share > 1.0f ? 1.0f : share;
}

void vrd_crouch_forget_anchor(void) { sCrouchHave = 0; }

/* her standing eye height kept while the crouch is active, so the body's crouch and the head's drop
 * never add (the same rule as the headset's: vr.c) */
float vrd_crouch_anchor(float eye_y) {
    float y;

    if (!sOn) {
        return eye_y;
    }
    if (!sCrouchOn) {
        sCrouchStandY = eye_y;
        sCrouchHave = 1;
        sCrouchLastEye = eye_y;
        return eye_y;
    }
    if (!sCrouchHave) {
        sCrouchStandY = eye_y;
        sCrouchHave = 1;
        sCrouchLastEye = eye_y;
    }
    if (fabsf(eye_y - sCrouchLastEye) > 15.0f) {
        sCrouchStandY = eye_y;   /* (a teleport or a new room: take her head again) */
    }
    sCrouchLastEye = eye_y;
    y = sCrouchStandY;
    if (sCrouchKey > 0.0f) {
        float t = sCrouchKey;
        float body_drop = sCrouchStandY - eye_y;

        if (gVrOptions.crouch_on > 0.001f) {
            t /= gVrOptions.crouch_on;
        }
        if (t > 1.0f) {
            t = 1.0f;
        }
        body_drop *= t;
        if (body_drop > 0.0f) {
            body_drop -= vrd_crouch_fraction() * sEyeH * VRD_UNITS;
            if (body_drop > 0.0f) {
                y -= body_drop;
            }
        }
    }
    return y;
}

/* ---- height and the world's size: already known, nothing to measure ---- */
int vrd_calibrate(float *height_m, float *scale) {
    if (!sOn) {
        return 0;
    }
    if (height_m != NULL) {
        *height_m = sEyeH;   /* (no headset floor to measure: what the session already uses) */
    }
    if (scale != NULL) {
        *scale = body_scale();
    }
    return 1;
}

int vrd_arm_pending(void) { return 0; }
int vrd_arm_save(void) { return 0; }

void vrd_set_height(float height_m) {
    if (height_m >= 0.8f && height_m <= 2.3f) {
        sEyeH = height_m;
        gVrOptions.eye_height = height_m;
        sEyeSet = 1;
    }
}

void vrd_set_scale(float scale) {
    gVrOptions.body_scale = clampf(scale, 0.4f, 2.0f);
    sEyeSet = 1;
}

void vrd_body(float *height_m, float *scale) {
    if (height_m != NULL) {
        *height_m = gVrOptions.seated ? gVrOptions.seated_height : sEyeH;
    }
    if (scale != NULL) {
        *scale = body_scale();
    }
}

/* ---- the sticks and the buttons (vr.h's numbers: 0/5 use, 1 kick, 2 crouch, 3 grip, 4 back,
 * 6 pause, 7 status) ---- */
void vrd_stick(float *x, float *y) {
    if (x != NULL) {
        *x = sStickX;
    }
    if (y != NULL) {
        *y = sStickY;
    }
}

int vrd_pad_down(int button) {
    return button >= 0 && button < 8 && sDown[button] ? 1 : 0;
}

int vrd_pad_pressed(int button) {
    return button >= 0 && button < 8 && sPressed[button] ? 1 : 0;
}

void vrd_pad_clear(void) {
    int i;

    for (i = 0; i < 8; i++) {
        sPressed[i] = 0;
    }
    sGesture = -1;   /* (a tick had its chance: a gesture is one a push, not one a frame) */
}

int vrd_run_on(void) { return sRun ? 1 : 0; }
int vrd_talk_held(void) { return sTalk ? 1 : 0; }
float vrd_right_stick(void) { return sRightX; }
int vrd_gesture_now(void) { return sGesture; }   /* (the pad's d-pad: up go / attack, down come) */

void vrd_menu_mode(int on) { sMenuMode = on ? 1 : 0; }
int vrd_menu_up(void) { return sMenuMode; }

void vrd_add_turn(float yaw) { sTurn += yaw; }

float vrd_take_turn(void) {
    float t = sTurn;

    sTurn = 0.0f;
    return t;
}

float vrd_peek_turn(void) { return sTurn; }

float vrd_snap_take(void) {
    float t = sSnapTurn;

    sSnapTurn = 0.0f;
    return t;
}

void vrd_request_recenter(void) { sRecenterReq = 1; }

int vrd_take_recenter(void) {
    int r = sAlignRecenter;

    sAlignRecenter = 0;
    return r;
}

void vrd_anchor_set(int on, Vec3 eye, float yaw) {
    sAnchorOn = on ? 1 : 0;
    sAnchorEye = eye;
    sAnchorYaw = yaw;
}

int vrd_anchor_get(Vec3 *eye, float *yaw) {
    if (!sAnchorOn) {
        return 0;
    }
    if (eye != NULL) {
        *eye = sAnchorEye;
    }
    if (yaw != NULL) {
        *yaw = sAnchorYaw;
    }
    return 1;
}

/* the two hands in the play space (a controller's `at` and axes, vr.h): the right one on a ray
 * along the look at the wheel's distance, the left parked by her side */
int vrd_controller(int hand, VrController *out) {
    Vec3 f, r, u, p;
    float s = body_scale();

    if (out == NULL || !sOn || hand < 0 || hand > 1) {
        return 0;
    }
    f = head_forward();
    r = vec3(cosf(sYaw), 0.0f, sinf(sYaw));
    u = head_up();
    out->right = r;
    out->up = u;
    out->forward = f;
    if (hand == 1) {
        p = vec3(f.x * sHandDist, sDrop + f.y * sHandDist, f.z * sHandDist);
        out->grip = sGrip;
        out->index = sIndex;
        out->thumb = sThumb;
    } else {
        p = vec3(-0.22f, sDrop - 0.35f, 0.10f);   /* (her side: out of the way, but a real hand) */
        out->grip = 0.0f;
        out->index = 0.0f;
        out->thumb = 0.0f;
    }
    out->at = vec3(p.x * VRD_UNITS / s, p.y * VRD_UNITS / s, p.z * VRD_UNITS / s);
    out->tracked = 1;
    return 1;
}

int vrd_hands_tracked(void) { return sOn ? 1 : 0; }

/* the free camera's turn: the head keeps its pose (so leaving F3 puts her look back as it was)
 * and nothing of the head's own input is read while it is on */
void vrd_freed(int on) { sFreed = on ? 1 : 0; }

void vrd_haptic(int hand, float amplitude, float seconds) {
    (void)hand;
    if (!sOn || amplitude <= 0.0f || seconds <= 0.0f) {
        return;
    }
    platform_rumble(amplitude > 0.45f, amplitude > 1.0f ? 1.0f : amplitude);
}

/* ---- the panel a menu or a cutscene sits on ---- */
void vrd_lock_pose(int on) { sLockPose = on ? 1 : 0; }

void vrd_screen_face(void) { sScreenSnap = 1; }
void vrd_screen_loose(int on) { (void)on; }

/* level, 1.8 m in front of the look at this moment; stored, not rebuilt (vr.c's place_screen) */
static void place_screen(Vec3 out[4]) {
    float dist = 1.8f * VRD_UNITS;
    float half_h = dist * 0.36f;
    float half_w = half_h * (4.0f / 3.0f);
    Vec3 f = head_forward();
    Vec3 right = vec3(cosf(sYaw), 0.0f, sinf(sYaw));
    Vec3 center = vec3(f.x * dist, (sDrop - 0.08f) * VRD_UNITS, f.z * dist);
    Vec3 r = vec3(right.x * half_w, 0.0f, right.z * half_w);
    Vec3 up = vec3(0.0f, half_h, 0.0f);

    out[0] = vec3_sub(vec3_sub(center, r), up);
    out[1] = vec3_sub(vec3_add(center, r), up);
    out[2] = vec3_add(vec3_sub(center, r), up);
    out[3] = vec3_add(vec3_add(center, r), up);
}

void vrd_cutscene_screen(int active, Vec3 corners[4]) {
    int i;

    if (!active || !sOn) {
        sScreenOn = 0;
        return;
    }
    if (!sScreenOn || sScreenSnap) {
        place_screen(sScreen);
        sScreenOn = 1;
        sScreenSnap = 0;
    }
    if (corners != NULL) {
        for (i = 0; i < 4; i++) {
            corners[i] = sScreen[i];
        }
    }
}

/* ---- the comfort vignette's preview (the options page's row) ---- */
void vrd_comfort_preview(void) { sPreviewAt = SDL_GetTicksNS(); }

int vrd_comfort_previewing(void) {
    return sPreviewAt != 0 && SDL_GetTicksNS() - sPreviewAt < 1200000000ull;   /* 1.2 s */
}

/* ---- a frame's input ---- */

/* the buttons' edges: `pressed` is the frame one goes down, `down` held */
static int sDownWas[8];
static int sShiftWas, sRecenterWas, sEscWas, sMouseWas;   /* (the last frame's) */
static int sRunPadWas, sRecenterPadWas;                   /* the pad's L3, R3 */
static int sDpadWas[2];                                   /* the d-pad's up, down */
static Uint64 sLastNs;

static void pad_note(int button, int down) {
    down = down ? 1 : 0;
    if (down && !sDownWas[button]) {
        sPressed[button] = 1;
    }
    sDownWas[button] = down;
    sDown[button] = down;
}

static int key_down(const bool *k, SDL_Scancode sc) {
    return k != NULL && k[sc] ? 1 : 0;
}

/* one frame: the mouse's look and the hand's ray, W A S D (and the arrows) the stick, Shift the
 * run, Ctrl the crouch (the pad's L1 too), E use, G / the right button the grip, the left button
 * the trigger, R a recenter. The pad's own are D4's (the same state). Esc lets the mouse go; a
 * click in the window takes it again. main.c may have freed the mouse for the console: then
 * nothing here reads it. */
void vrd_tick(const Input *in) {
    const bool *k;
    int lmb, rmb;
    float dt;
    Uint64 now;

    if (!sOn || in == NULL) {
        return;
    }
    k = SDL_GetKeyboardState(NULL);
    now = SDL_GetTicksNS();
    dt = sLastNs != 0 ? (float)((double)(now - sLastNs) / 1.0e9) : 0.0f;
    sLastNs = now;
    if (dt > 0.1f) {
        dt = 0.1f;   /* (a stall is not a long frame's look) */
    }
    lmb = (in->mouse_buttons & SDL_BUTTON_MASK(SDL_BUTTON_LEFT)) != 0;
    rmb = (in->mouse_buttons & SDL_BUTTON_MASK(SDL_BUTTON_RIGHT)) != 0;

    /* the mouse's capture: Esc lets go, a click takes it again */
    if (key_down(k, SDL_SCANCODE_ESCAPE)) {
        if (!sEscWas && sCaptured) {
            platform_mouse_capture(0);
            sCaptured = 0;
        }
        sEscWas = 1;
    } else {
        sEscWas = 0;
        if (!sCaptured && lmb && !sMouseWas) {
            platform_mouse_capture(1);
            sCaptured = 1;
        }
    }
    sMouseWas = lmb;

    if (sFreed) {   /* (the free camera has the mouse and the camera: the head stands aside) */
        int i;

        sStickX = sStickY = 0.0f;
        sRightX = 0.0f;
        sIndex = sGrip = 0.0f;
        for (i = 0; i < 8; i++) {
            pad_note(i, 0);
        }
        return;
    }

    /* the look: the frame's mouse motion, not a tick's */
    if (sCaptured) {
        sYaw += VRD_TURN_PER_PIXEL * in->mouse_dx;
        sPitch -= VRD_TURN_PER_PIXEL * in->mouse_dy;
        sPitch = clampf(sPitch, -VRD_PITCH_MAX, VRD_PITCH_MAX);
        if (sYaw > 3.14159265f) {
            sYaw -= 6.28318531f;
        } else if (sYaw < -3.14159265f) {
            sYaw += 6.28318531f;
        }
    }
    /* the right hand's reach: the wheel (up is further) */
    if (in->mouse_wheel != 0.0f) {
        sHandDist = clampf(sHandDist + in->mouse_wheel * 0.08f, VRD_HAND_NEAR, VRD_HAND_FAR);
    }

    /* the stick (y down: forward is -1, as the pad's) */
    {
        float x = (float)(key_down(k, SDL_SCANCODE_D) || key_down(k, SDL_SCANCODE_RIGHT));
        float y = (float)(key_down(k, SDL_SCANCODE_S) || key_down(k, SDL_SCANCODE_DOWN));

        x -= (float)(key_down(k, SDL_SCANCODE_A) || key_down(k, SDL_SCANCODE_LEFT));
        y -= (float)(key_down(k, SDL_SCANCODE_W) || key_down(k, SDL_SCANCODE_UP));
        if (x != 0.0f || y != 0.0f) {
            float len = sqrtf(x * x + y * y);

            sStickX = x / len;
            sStickY = y / len;
        } else {
            sStickX = sStickY = 0.0f;
        }
    }

    /* run: Shift held (the pad's L3 toggles it, D4) */
    {
        int shift = key_down(k, SDL_SCANCODE_LSHIFT) || key_down(k, SDL_SCANCODE_RSHIFT);

        if (shift != sShiftWas) {
            sRun = shift;
            sShiftWas = shift;
        }
    }

    /* the crouch: Ctrl (and the pad's L1), with the head's own drop */
    {
        PadState pad;
        int ctrl = key_down(k, SDL_SCANCODE_LCTRL) || key_down(k, SDL_SCANCODE_RCTRL);
        int pad_crouch = 0, pad_use = 0, pad_back = 0, pad_kick = 0, pad_grip = 0;
        int pad_status = 0, pad_pause = 0;
        float pad_index = 0.0f;

        platform_pad(&pad);
        if (pad.present) {
            /* the sticks: the left one walks (over the keys when it is off centre), the right one
             * looks - a snap a push, or a smooth turn, as the options have it - and pitches */
            if (pad.lx != 0.0f || pad.ly != 0.0f) {
                sStickX = pad.lx;
                sStickY = pad.ly;
            }
            if (pad.rx > 0.2f || pad.rx < -0.2f) {
                sRightX = (pad.rx > 0.0f ? -1.0f : 1.0f) * (fabsf(pad.rx) - 0.2f) / 0.8f;
            } else {
                sRightX = 0.0f;
            }
            sPitch = clampf(sPitch - pad.ry * 2.2f * dt, -VRD_PITCH_MAX, VRD_PITCH_MAX);
            if (gVrOptions.turn_snap) {
                float pull = fabsf(sRightX);
                float deg = clampf(gVrOptions.snap_degrees, 15.0f, 90.0f);

                if (!sSnapArmed && pull < VRD_SNAP_REARM) {
                    sSnapArmed = 1;
                }
                if (sSnapArmed && pull > VRD_SNAP_AT) {
                    float snap = deg * 3.14159265f / 180.0f;

                    sSnapTurn += (sRightX < 0.0f ? -1.0f : 1.0f) * snap;
                    sSnapTurn = clampf(sSnapTurn, -2.0f * snap, 2.0f * snap);
                    sSnapArmed = 0;
                }
            } else {
                sSnapTurn = 0.0f;
                sSnapArmed = 1;
            }
            /* L3 the run's click, R3 a recenter */
            if (pad.down[SDL_GAMEPAD_BUTTON_LEFT_STICK] && !sRunPadWas) {
                sRun = !sRun;
            }
            sRunPadWas = pad.down[SDL_GAMEPAD_BUTTON_LEFT_STICK];
            if (pad.down[SDL_GAMEPAD_BUTTON_RIGHT_STICK] && !sRecenterPadWas) {
                sRecenterReq = 1;
            }
            sRecenterPadWas = pad.down[SDL_GAMEPAD_BUTTON_RIGHT_STICK];
            /* the d-pad: Hewie's gestures (up go / attack, down come) */
            if (pad.down[SDL_GAMEPAD_BUTTON_DPAD_UP] && !sDpadWas[0]) {
                sGesture = 0;
            }
            if (pad.down[SDL_GAMEPAD_BUTTON_DPAD_DOWN] && !sDpadWas[1]) {
                sGesture = 1;
            }
            sDpadWas[0] = pad.down[SDL_GAMEPAD_BUTTON_DPAD_UP];
            sDpadWas[1] = pad.down[SDL_GAMEPAD_BUTTON_DPAD_DOWN];
            /* the buttons (vr.h's numbers) and the triggers */
            pad_crouch = pad.down[SDL_GAMEPAD_BUTTON_LEFT_SHOULDER];
            pad_grip = pad.lt >= 0.6f;
            pad_use = pad.down[SDL_GAMEPAD_BUTTON_SOUTH];
            pad_back = pad.down[SDL_GAMEPAD_BUTTON_EAST];
            pad_kick = pad.down[SDL_GAMEPAD_BUTTON_WEST] || pad.rt >= 0.6f;
            pad_status = pad.down[SDL_GAMEPAD_BUTTON_NORTH] || pad.down[SDL_GAMEPAD_BUTTON_BACK] ||
                         pad.down[SDL_GAMEPAD_BUTTON_TOUCHPAD];
            pad_pause = pad.down[SDL_GAMEPAD_BUTTON_START];
            pad_index = pad.rt;
        } else {
            sRightX = 0.0f;
        }

        sCrouchHeld = ctrl || pad_crouch;
        if (sCrouchHeld) {
            sDrop -= VRD_CROUCH_RATE * dt;
            if (sDrop < -gVrOptions.crouch_on * sEyeH) {
                sDrop = -gVrOptions.crouch_on * sEyeH;
            }
        } else if (sDrop < 0.0f) {
            sDrop += VRD_CROUCH_RATE * dt;
            if (sDrop > 0.0f) {
                sDrop = 0.0f;
            }
        }

        /* the buttons (vr.h's numbers): E or the pad's cross use, the left button / R2 the
         * trigger, G / the right button / L2 the grip, P pause, Y the status screen; in a menu
         * the left button is use (the panel is aimed at) */
        pad_note(0, key_down(k, SDL_SCANCODE_E) || (sMenuMode && lmb) || pad_use);
        pad_note(5, key_down(k, SDL_SCANCODE_E) || (sMenuMode && lmb) || pad_use);
        pad_note(1, lmb || pad_kick);
        pad_note(2, sCrouchHeld);
        pad_note(3, key_down(k, SDL_SCANCODE_G) || rmb || pad_grip);
        pad_note(4, pad_back);
        pad_note(6, key_down(k, SDL_SCANCODE_P) || pad_pause);
        pad_note(7, key_down(k, SDL_SCANCODE_Y) || pad_status);
        sIndex = lmb ? 1.0f : 0.0f;
        if (pad_index > sIndex) {
            sIndex = pad_index;
        }
        sGrip = (key_down(k, SDL_SCANCODE_G) || rmb) ? 1.0f : 0.0f;
    }

    /* R: the play space taken again where the look is now (a headset's recenter) */
    {
        int r = key_down(k, SDL_SCANCODE_R);

        if (r && !sRecenterWas) {
            sRecenterReq = 1;
        }
        sRecenterWas = r;
    }

    if (sRecenterReq) {
        sYaw = 0.0f;
        sPitch = 0.0f;
        sRecenterReq = 0;
        sAlignRecenter = 1;
        sScreenSnap = 1;
    }
}


