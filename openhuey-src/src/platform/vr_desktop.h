/* The desktop VR test: the vr.h session with no OpenXR (vr_desktop.c).
 *
 * One session, two back-ends: vr.h's words are the same for both (vr_api.c picks), and this is the
 * back-end with no headset - a simulated head on the mouse, the keyboard and a pad, and a right
 * hand ray, drawn through the same vr_eye_begin/draw_scene path the headset uses. Its own names are
 * `vrd_` + the vr.h word, so the two can sit in one program (on a platform with no OpenXR at all
 * this file is the session: vr_api.c calls nothing else).
 *
 * The head: a pose in play space, metres, (0, 0, 0) the neutral head as the OpenXR session's is -
 * so everything that reads vr_head_at, vr_head_local, vr_body_view and the rest sees the same thing
 * a headset would. */
#ifndef VR_DESKTOP_H
#define VR_DESKTOP_H

#include "vr.h"

/* this launch's choice (vr.h): before vrd_open */
int vrd_request(int on);
int vrd_wanted(void);
int vrd_active(void);

int vrd_open(void);
void vrd_close(void);

/* one frame's picture (vr_frame_* in vr.h): 0 when the session is over */
int vrd_begin_frame(void);
int vrd_should_render(void);
void vrd_end_frame(void);
int vrd_eye_count(void);
int vrd_eye_active(void);
int vrd_eye_begin(int eye, float znear, float zfar, int *w, int *h, Mat4 *proj, Mat4 *view, unsigned *fbo);
void vrd_eye_end(int eye);
int vrd_head_view(int eye, Mat4 *view);

/* the head, as vr.h's: the same conventions as the headset's (its yaw positive is a left turn,
 * the look's pitch positive is looking down) */
int vrd_tracking(void);
int vrd_body_view(Mat4 *view);
int vrd_eye_body(int eye, Mat4 *view);
float vrd_head_yaw(void);
int vrd_head_at(Vec3 *out);
int vrd_head_local(Vec3 *out);
int vrd_head_forward(Vec3 *out);
int vrd_head_look(float *pitch, Vec3 *forward, Vec3 *up);
void vrd_set_move_yaw(float yaw);
float vrd_move_yaw(void);
void vrd_set_face_yaw(float yaw);
float vrd_face_yaw(void);

/* the frame's input. main.c calls it after platform_poll, every frame (a look is a frame's, not a
 * tick's): mouse and pad look, the stick, the buttons, the hand ray, crouch, capture, recenter. */
void vrd_tick(const Input *in);
/* the free camera has the camera and the mouse: the head's look, stick and buttons stand aside */
void vrd_freed(int on);

/* the crouch (story/crouch.fs) and its anchor */
float vrd_crouch_depth(void);
float vrd_crouch_fraction(void);
float vrd_crouch_anchor(float eye_y);
void vrd_set_crouch_active(int on);
void vrd_crouch_forget_anchor(void);
void vrd_crouch_key(float share);

/* height and the world's size: as vr.h's, but never measured - already known */
int vrd_calibrate(float *height_m, float *scale);
int vrd_arm_pending(void);
int vrd_arm_save(void);
void vrd_set_height(float height_m);
void vrd_set_scale(float scale);
void vrd_body(float *height_m, float *scale);

/* the sticks and the buttons (vr.h's numbers) */
void vrd_stick(float *x, float *y);
int vrd_pad_down(int button);
int vrd_pad_pressed(int button);
void vrd_pad_clear(void);
int vrd_run_on(void);
int vrd_talk_held(void);
float vrd_right_stick(void);
int vrd_gesture_now(void);
void vrd_menu_mode(int on);
int vrd_menu_up(void);
void vrd_add_turn(float yaw);
float vrd_take_turn(void);
float vrd_peek_turn(void);
float vrd_snap_take(void);
void vrd_request_recenter(void);
int vrd_take_recenter(void);

/* the hands, the anchor the body and the hands sit on, and a pulse */
void vrd_anchor_set(int on, Vec3 eye, float yaw);
int vrd_anchor_get(Vec3 *eye, float *yaw);
int vrd_controller(int hand, VrController *out);
int vrd_hands_tracked(void);
void vrd_haptic(int hand, float amplitude, float seconds);

/* the panel a menu or a cutscene is put on, and the comfort ring's preview */
void vrd_lock_pose(int on);
void vrd_cutscene_screen(int active, Vec3 corners[4]);
void vrd_screen_face(void);
void vrd_screen_loose(int on);
void vrd_comfort_preview(void);
int vrd_comfort_previewing(void);

#endif
