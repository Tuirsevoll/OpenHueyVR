#ifndef VOICE_H
#define VOICE_H

/* In-process speech for Hewie. 0 is none. The rest are phrase kinds; distance and
 * pose gates stay in the scripts. */
enum {
    VOICE_NONE = 0,
    VOICE_COME = 1,
    VOICE_GO = 2,
    VOICE_STAY = 3,
    VOICE_SIT = 4,
    VOICE_PRAISE = 5,
    VOICE_SCOLD = 6,
    VOICE_SHAKE = 7,
    VOICE_ATTACK = 8
};

void voice_init(void);          /* no model, or not VR: stays quiet */
void voice_shutdown(void);
void voice_tick(int talk_held); /* the Whisper button held (B; Y in left-handed play) */
int voice_take(void);           /* the phrase kind, then cleared */
int voice_gen(void);            /* bumps when a new phrase is stored, match or not */
int voice_kind(void);           /* last phrase's command kind; not cleared by voice_take */
void voice_copy(char *dst, int cap);
/* the subtitles' level: 0 off, 1 the command alone, 2 the command and the words heard. The setter
 * turns them on at level 2 (debug), or off: Home's toggle (scripts/voice.fs) */
void voice_set_debug(int on);
int voice_debug(void);
void voice_set_open_mic(int on);
int voice_open_mic(void);
/* 1 when the last phrase was too quiet, or Whisper returned nothing usable: the subtitle is
 * "didn't catch that" and voice_take is none. A real phrase clears it. */
int voice_miss(void);

/* The microphone the player picked. Empty is Auto. A name is a capture device's friendly name. */
void voice_mic_get(char *dst, int cap);
void voice_mic_set(const char *s, int n);
void voice_mic_label(char *dst, int cap);   /* "Auto", or the saved name */
int voice_mic_count(void);                  /* active capture devices, 0 until the list is known */
void voice_mic_name(int index, char *dst, int cap);
void voice_mic_step(int dir);               /* the options row: Auto, then each device, and around */

/* Headless, and no microphone: the device choice and the silence guard, fed 16 kHz mono (or a
 * capture packet through voice_test_pcm). voice_init is not called. voice_test_take is 1 when a
 * clip was decided. miss is 1 for "didn't catch that". voice_test_classify is what a transcript
 * becomes after that guard: 1 a command, 0 words that are not a command, -1 nothing usable. */
void voice_test_reset(void);
void voice_test_device(const char *name);
void voice_test_frame(int talk, int open_mic);
void voice_test_push(const char *device, const float *mono, int n, int rate);
int voice_test_take(char *device, int cap, int *miss, float *peak, float *rms);
int voice_test_classify(const char *text, float peak, float rms, int *kind);
int voice_test_pcm(const void *data, int frames, int channels, int bits, int is_float, float *mono);

#endif
