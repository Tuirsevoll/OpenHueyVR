/* vr.h's words, and which session answers (vr.h, vr_desktop.h).
 *
 * Two back-ends: the desktop VR test (vr_desktop.c, no OpenXR) and, on Windows, OpenXR (vr.c's
 * second half, compiled there under `xr_` + the same name). One session: vr_open takes the desktop
 * one when this launch asked for it (--vr-desktop, $HGA_VR_DESKTOP / $OPENHUEY_VR_DESKTOP, or the
 * VR options' Desktop Test Mode row - main.c decides), else OpenXR; every other word follows
 * whichever is up. Where OpenXR is not built (no _WIN32) the desktop session is the only one, and
 * no OpenXR name is even referenced.
 */
#include "vr.h"
#include "vr_desktop.h"

#ifdef _WIN32

/* vr.c: its OpenXR half, under these names (see the #defines at the top of that half) */
extern int xr_open(void);
extern void xr_close(void);
extern float xr_crouch_depth(void);
extern float xr_crouch_fraction(void);
extern float xr_crouch_anchor(float eye_y);
extern void xr_set_crouch_active(int on);
extern void xr_crouch_forget_anchor(void);
extern int xr_active(void);
extern int xr_begin_frame(void);
extern int xr_should_render(void);
extern void xr_end_frame(void);
extern int xr_eye_count(void);
extern int xr_eye_active(void);
extern void xr_lock_pose(int on);
extern void xr_cutscene_screen(int active, Vec3 corners[4]);
extern int xr_head_view(int eye, Mat4 *view);
extern int xr_tracking(void);
extern int xr_body_view(Mat4 *view);
extern int xr_eye_body(int eye, Mat4 *view);
extern int xr_calibrate(float *height_m, float *scale);
extern int xr_arm_pending(void);
extern int xr_arm_save(void);
extern void xr_set_height(float height_m);
extern void xr_set_scale(float scale);
extern void xr_body(float *height_m, float *scale);
extern float xr_head_yaw(void);
extern void xr_set_move_yaw(float yaw);
extern float xr_move_yaw(void);
extern void xr_set_face_yaw(float yaw);
extern float xr_face_yaw(void);
extern void xr_stick(float *x, float *y);
extern int xr_pad_down(int button);
extern int xr_pad_pressed(int button);
extern void xr_pad_clear(void);
extern int xr_run_on(void);
extern int xr_talk_held(void);
extern float xr_right_stick(void);
extern int xr_gesture_now(void);
extern void xr_menu_mode(int on);
extern int xr_menu_up(void);
extern void xr_crouch_key(float share);
extern void xr_add_turn(float yaw);
extern float xr_take_turn(void);
extern float xr_peek_turn(void);
extern float xr_snap_take(void);
extern void xr_request_recenter(void);
extern int xr_take_recenter(void);
extern void xr_anchor_set(int on, Vec3 eye, float yaw);
extern int xr_anchor_get(Vec3 *eye, float *yaw);
extern int xr_controller(int hand, VrController *out);
extern int xr_hands_tracked(void);
extern void xr_haptic(int hand, float amplitude, float seconds);
extern int xr_head_at(Vec3 *out);
extern int xr_head_local(Vec3 *out);
extern int xr_head_forward(Vec3 *out);
extern int xr_head_look(float *pitch, Vec3 *forward, Vec3 *up);
extern void xr_screen_face(void);
extern void xr_screen_loose(int on);
extern void xr_comfort_preview(void);
extern int xr_comfort_previewing(void);
extern int xr_eye_begin(int eye, float znear, float zfar, int *w, int *h, Mat4 *proj, Mat4 *view, unsigned *fbo);
extern void xr_eye_end(int eye);

/* the desktop session when it is up, else OpenXR */
#define VR_CALL(desktop, openxr) (vrd_active() ? (desktop) : (openxr))

#else

/* no OpenXR here: the desktop session is the only back-end */
#define VR_CALL(desktop, openxr) (desktop)

#endif

/* ---- the launch's choice ---- */
int vr_desktop_request(int on) { return vrd_request(on); }
int vr_desktop_wanted(void) { return vrd_wanted(); }
int vr_desktop_active(void) { return vrd_active(); }
void vr_desktop_tick(const Input *in) { vrd_tick(in); }
void vr_desktop_freed(int on) { vrd_freed(on); }

int vr_open(void) {
#ifdef _WIN32
    if (!vrd_wanted()) {
        return xr_open();
    }
#endif
    return vrd_open();
}

void vr_close(void) { VR_CALL(vrd_close(), xr_close()); }
int vr_active(void) { return VR_CALL(vrd_active(), xr_active()); }

/* one frame */
int vr_begin_frame(void) { return VR_CALL(vrd_begin_frame(), xr_begin_frame()); }
int vr_should_render(void) { return VR_CALL(vrd_should_render(), xr_should_render()); }
void vr_end_frame(void) { VR_CALL(vrd_end_frame(), xr_end_frame()); }
int vr_eye_count(void) { return VR_CALL(vrd_eye_count(), xr_eye_count()); }
int vr_eye_active(void) { return VR_CALL(vrd_eye_active(), xr_eye_active()); }
int vr_eye_begin(int eye, float znear, float zfar, int *w, int *h, Mat4 *proj, Mat4 *view, unsigned *fbo) {
    return VR_CALL(vrd_eye_begin(eye, znear, zfar, w, h, proj, view, fbo),
                   xr_eye_begin(eye, znear, zfar, w, h, proj, view, fbo));
}
void vr_eye_end(int eye) { VR_CALL(vrd_eye_end(eye), xr_eye_end(eye)); }
int vr_head_view(int eye, Mat4 *view) { return VR_CALL(vrd_head_view(eye, view), xr_head_view(eye, view)); }

/* the head */
int vr_tracking(void) { return VR_CALL(vrd_tracking(), xr_tracking()); }
int vr_body_view(Mat4 *view) { return VR_CALL(vrd_body_view(view), xr_body_view(view)); }
int vr_eye_body(int eye, Mat4 *view) { return VR_CALL(vrd_eye_body(eye, view), xr_eye_body(eye, view)); }
float vr_head_yaw(void) { return VR_CALL(vrd_head_yaw(), xr_head_yaw()); }
void vr_set_move_yaw(float yaw) { VR_CALL(vrd_set_move_yaw(yaw), xr_set_move_yaw(yaw)); }
float vr_move_yaw(void) { return VR_CALL(vrd_move_yaw(), xr_move_yaw()); }
void vr_set_face_yaw(float yaw) { VR_CALL(vrd_set_face_yaw(yaw), xr_set_face_yaw(yaw)); }
float vr_face_yaw(void) { return VR_CALL(vrd_face_yaw(), xr_face_yaw()); }
int vr_head_at(Vec3 *out) { return VR_CALL(vrd_head_at(out), xr_head_at(out)); }
int vr_head_local(Vec3 *out) { return VR_CALL(vrd_head_local(out), xr_head_local(out)); }
int vr_head_forward(Vec3 *out) { return VR_CALL(vrd_head_forward(out), xr_head_forward(out)); }
int vr_head_look(float *pitch, Vec3 *forward, Vec3 *up) {
    return VR_CALL(vrd_head_look(pitch, forward, up), xr_head_look(pitch, forward, up));
}

/* the height and the world's size */
int vr_calibrate(float *height_m, float *scale) { return VR_CALL(vrd_calibrate(height_m, scale), xr_calibrate(height_m, scale)); }
int vr_arm_pending(void) { return VR_CALL(vrd_arm_pending(), xr_arm_pending()); }
int vr_arm_save(void) { return VR_CALL(vrd_arm_save(), xr_arm_save()); }
void vr_set_height(float height_m) { VR_CALL(vrd_set_height(height_m), xr_set_height(height_m)); }
void vr_set_scale(float scale) { VR_CALL(vrd_set_scale(scale), xr_set_scale(scale)); }
void vr_body(float *height_m, float *scale) { VR_CALL(vrd_body(height_m, scale), xr_body(height_m, scale)); }

/* the sticks, the buttons and the turn */
void vr_stick(float *x, float *y) { VR_CALL(vrd_stick(x, y), xr_stick(x, y)); }
int vr_pad_down(int button) { return VR_CALL(vrd_pad_down(button), xr_pad_down(button)); }
int vr_pad_pressed(int button) { return VR_CALL(vrd_pad_pressed(button), xr_pad_pressed(button)); }
void vr_pad_clear(void) { VR_CALL(vrd_pad_clear(), xr_pad_clear()); }
int vr_run_on(void) { return VR_CALL(vrd_run_on(), xr_run_on()); }
int vr_talk_held(void) { return VR_CALL(vrd_talk_held(), xr_talk_held()); }
float vr_right_stick(void) { return VR_CALL(vrd_right_stick(), xr_right_stick()); }
int vr_gesture_now(void) { return VR_CALL(vrd_gesture_now(), xr_gesture_now()); }
void vr_menu_mode(int on) { VR_CALL(vrd_menu_mode(on), xr_menu_mode(on)); }
int vr_menu_up(void) { return VR_CALL(vrd_menu_up(), xr_menu_up()); }
void vr_add_turn(float yaw) { VR_CALL(vrd_add_turn(yaw), xr_add_turn(yaw)); }
float vr_take_turn(void) { return VR_CALL(vrd_take_turn(), xr_take_turn()); }
float vr_peek_turn(void) { return VR_CALL(vrd_peek_turn(), xr_peek_turn()); }
float vr_snap_take(void) { return VR_CALL(vrd_snap_take(), xr_snap_take()); }
void vr_request_recenter(void) { VR_CALL(vrd_request_recenter(), xr_request_recenter()); }
int vr_take_recenter(void) { return VR_CALL(vrd_take_recenter(), xr_take_recenter()); }

/* the hands, the anchor, a pulse */
void vr_anchor_set(int on, Vec3 eye, float yaw) { VR_CALL(vrd_anchor_set(on, eye, yaw), xr_anchor_set(on, eye, yaw)); }
int vr_anchor_get(Vec3 *eye, float *yaw) { return VR_CALL(vrd_anchor_get(eye, yaw), xr_anchor_get(eye, yaw)); }
int vr_controller(int hand, VrController *out) { return VR_CALL(vrd_controller(hand, out), xr_controller(hand, out)); }
int vr_hands_tracked(void) { return VR_CALL(vrd_hands_tracked(), xr_hands_tracked()); }
void vr_haptic(int hand, float amplitude, float seconds) { VR_CALL(vrd_haptic(hand, amplitude, seconds), xr_haptic(hand, amplitude, seconds)); }

/* the crouch */
float vr_crouch_depth(void) { return VR_CALL(vrd_crouch_depth(), xr_crouch_depth()); }
float vr_crouch_fraction(void) { return VR_CALL(vrd_crouch_fraction(), xr_crouch_fraction()); }
float vr_crouch_anchor(float eye_y) { return VR_CALL(vrd_crouch_anchor(eye_y), xr_crouch_anchor(eye_y)); }
void vr_set_crouch_active(int on) { VR_CALL(vrd_set_crouch_active(on), xr_set_crouch_active(on)); }
void vr_crouch_forget_anchor(void) { VR_CALL(vrd_crouch_forget_anchor(), xr_crouch_forget_anchor()); }
void vr_crouch_key(float share) { VR_CALL(vrd_crouch_key(share), xr_crouch_key(share)); }

/* the panel and the comfort ring */
void vr_lock_pose(int on) { VR_CALL(vrd_lock_pose(on), xr_lock_pose(on)); }
void vr_cutscene_screen(int active, Vec3 corners[4]) { VR_CALL(vrd_cutscene_screen(active, corners), xr_cutscene_screen(active, corners)); }
void vr_screen_face(void) { VR_CALL(vrd_screen_face(), xr_screen_face()); }
void vr_screen_loose(int on) { VR_CALL(vrd_screen_loose(on), xr_screen_loose(on)); }
void vr_comfort_preview(void) { VR_CALL(vrd_comfort_preview(), xr_comfort_preview()); }
int vr_comfort_previewing(void) { return VR_CALL(vrd_comfort_previewing(), xr_comfort_previewing()); }
