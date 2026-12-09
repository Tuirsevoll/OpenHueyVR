/* Hewie's voice, in process: a capture thread, then Whisper (tiny or base) on its own thread.
 * No console window and no whisper.exe. Push-to-talk is B (Y in left-handed play); the open mic is
 * the VR options' other choice (vr.h VrOptions). The transcript's subtitles are an option too.
 * A missing model leaves the commands quiet.
 *
 * Capture listens to every active microphone, not only the Windows default. A headset whose mic
 * is not the default (a Steam Frame beside a silent desktop input) used to feed Whisper silence,
 * and silence makes it read the prompt back as "Come!". Push-to-talk sends the hold from the
 * device that had the most speech; the open mic stays with the first device that crossed its own
 * noise floor. Auto does that. A saved device name listens to that one, and falls back to Auto
 * when it is not connected. A clip that is still silence, or words Whisper only invents off the
 * prompt, is not a command.
 *
 * The choice and the silence guard are fed by voice_test_* with no device opened. voice_init is
 * what opens microphones, and the tests never call it. */
#include "voice.h"
#include "vrlog.h"

#include "vr.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define RATE 16000
#define PRE_N (RATE / 4)          /* a quarter-second, so the first syllable of a hold is kept */
#define MAX_N (RATE * 5)
#define MIN_N (RATE * 3 / 10)
#define MAX_DEV 8
#define MIC_NAME 128

/* A clip this quiet never reaches Whisper: a silent buffer is what it fills from the prompt. */
#define SILENCE_PEAK 0.008f
#define SILENCE_RMS 0.002f
/* Those prompt words ("queep", "hee", "cut"...) still mean his name when the clip reaches
 * the old speech level. Below that, and above pure silence, they are the hallucination. */
#define BAIT_PEAK 0.02f
#define BAIT_RMS 0.006f
/* The old open-mic gate. A mic that already speaks this loud keeps it, so a Quest through
 * Virtual Desktop starts on the same speech it did. A quieter mic uses a multiple of its own
 * noise instead, and never a gate stricter than this. */
#define VAD_OLD 0.02f
#define VAD_MIN 0.003f
#define VAD_RATIO 4.0f
#define LOUD_HOLD (RATE * 30)
/* Only a clip peaking under this is turned up. Louder audio is what the old path already sent. */
#define GAIN_BELOW 0.05f
#define GAIN_MAX 20.0f
#define GAIN_TARGET 0.9f

#if defined(_WIN32) && !defined(VOICE_CHECK)
#define VOICE_CAPTURE 1
#endif

#if defined(VOICE_CAPTURE)
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <mmdeviceapi.h>
#include <audioclient.h>
#include <mmreg.h>
#include <ksmedia.h>
#include <objbase.h>
#include <propsys.h>
#include <wchar.h>

#include <SDL3/SDL.h>
#include "disc.h"
#include "whisper.h"

static CRITICAL_SECTION sMu;
static int sStarted;
static void mic_lock(void) { if (sStarted) EnterCriticalSection(&sMu); }
static void mic_unlock(void) { if (sStarted) LeaveCriticalSection(&sMu); }
#else
static void mic_lock(void) {}
static void mic_unlock(void) {}
#endif

/* ---- the saved microphone (empty: Auto) ---- */

static char sList[MAX_DEV][MIC_NAME];
static int sListN;

static void copy_str(char *dst, int cap, const char *src) {
    int i = 0;

    if (cap <= 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = 0;
        return;
    }
    while (src[i] != 0 && i < cap - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}

void voice_mic_get(char *dst, int cap) {
    if (dst == NULL || cap <= 0) {
        return;
    }
    mic_lock();
    copy_str(dst, cap, gVrOptions.whisper_mic);
    mic_unlock();
}

void voice_mic_set(const char *s, int n) {
    char tmp[MIC_NAME];
    int i, j = 0;

    if (s == NULL || n < 0) {
        n = 0;
    }
    for (i = 0; i < n && j < MIC_NAME - 1; i++) {
        unsigned char c = (unsigned char)s[i];

        if (j == 0 && c == ' ') {
            continue;
        }
        if (c < 32 || c == '"' || c == '\\') {
            continue;
        }
        tmp[j++] = (char)c;
    }
    while (j > 0 && tmp[j - 1] == ' ') {
        j--;
    }
    tmp[j] = 0;
    mic_lock();
    copy_str(gVrOptions.whisper_mic, (int)sizeof gVrOptions.whisper_mic, tmp);
    mic_unlock();
}

void voice_mic_label(char *dst, int cap) {
    voice_mic_get(dst, cap);
    if (dst != NULL && dst[0] == 0) {
        copy_str(dst, cap, "Auto");
    }
}

int voice_mic_count(void) {
    int n;

    mic_lock();
    n = sListN;
    mic_unlock();
    return n;
}

void voice_mic_name(int index, char *dst, int cap) {
    if (dst == NULL || cap <= 0) {
        return;
    }
    dst[0] = 0;
    mic_lock();
    if (index >= 0 && index < sListN) {
        copy_str(dst, cap, sList[index]);
    }
    mic_unlock();
}

void voice_mic_step(int dir) {
    char pref[MIC_NAME];
    char names[MAX_DEV][MIC_NAME];
    int n, i, cur;

    mic_lock();
    n = sListN;
    if (n > MAX_DEV) {
        n = MAX_DEV;
    }
    for (i = 0; i < n; i++) {
        copy_str(names[i], MIC_NAME, sList[i]);
    }
    copy_str(pref, MIC_NAME, gVrOptions.whisper_mic);
    mic_unlock();
    cur = 0;
    if (pref[0] != 0) {
        cur = -1;
        for (i = 0; i < n; i++) {
            if (strcmp(pref, names[i]) == 0) {
                cur = i + 1;
                break;
            }
        }
    }
    if (n == 0) {
        voice_mic_set(NULL, 0);
        return;
    }
    if (cur < 0) {
        cur = dir >= 0 ? 1 : n;
    } else {
        int m = n + 1;

        cur = (cur + (dir >= 0 ? 1 : -1) + m * 2) % m;
    }
    if (cur <= 0) {
        voice_mic_set(NULL, 0);
    } else {
        voice_mic_set(names[cur - 1], (int)strlen(names[cur - 1]));
    }
}

/* ---- words: his name, and the prompt words silence makes Whisper invent ---- */

static int whole(const char *text, const char *phrase) {
    size_t n = strlen(phrase);
    const char *p = text;

    while ((p = strstr(p, phrase)) != NULL) {
        int start = (p == text) || p[-1] == ' ';
        int end = p[n] == 0 || p[n] == ' ';

        if (start && end) {
            return 1;
        }
        p += n;
    }
    return 0;
}

/* The dog's name, and the ways a real utterance of it comes out. Longer first. */
static const char *const kReal[] = {
    "who me", "wooee", "wooey", "hewey", "hewie", "hooey", "hooee", "huey", "kiwi", "hui", "hew"
};
/* In the initial prompt, so a silent clip is transcribed as these and nothing else. "queep" is
 * still how a quick "Hewie" often lands when there really was speech: that case stays Come. */
static const char *const kBait[] = {
    "you e", "pukui", "queep", "queen", "hee", "cut"
};

static void cut_span(char *s, char *at, size_t n) {
    char *from = at;
    char *to = at + n;

    if (from > s && from[-1] == ' ') {
        from--;
    } else if (*to == ' ') {
        to++;
    }
    memmove(from, to, strlen(to) + 1);
}

/* 1 if any whole-word hit was removed. */
static int strip_list(char *s, const char *const *list, int nlist) {
    int removed = 0;
    int again = 1;

    while (again) {
        int i;

        again = 0;
        for (i = 0; i < nlist; i++) {
            size_t n = strlen(list[i]);
            char *p = s;

            while ((p = strstr(p, list[i])) != NULL) {
                int start = (p == s) || p[-1] == ' ';
                int end = p[n] == 0 || p[n] == ' ';

                if (start && end) {
                    cut_span(s, p, n);
                    removed = 1;
                    again = 1;
                    break;
                }
                p += n;
            }
            if (again) {
                break;
            }
        }
    }
    return removed;
}

static int prefix_of(const char *word, const char *const *list, int nlist) {
    size_t n = strlen(word);
    int i;

    if (n < 2) {
        return 0;
    }
    for (i = 0; i < nlist; i++) {
        if (n < strlen(list[i]) && strncmp(word, list[i], n) == 0) {
            return 1;
        }
    }
    return 0;
}

/* Whisper's last token, when it loops, can be a name cut short ("que" for "queep"). */
static void strip_cut_name(char *s, int *real, int *bait) {
    int again = 1;

    while (again) {
        char *space = strrchr(s, ' ');
        char *word = space != NULL ? space + 1 : s;
        int is_real = prefix_of(word, kReal, (int)(sizeof kReal / sizeof kReal[0]));
        int is_bait = prefix_of(word, kBait, (int)(sizeof kBait / sizeof kBait[0]));

        again = is_real || is_bait;
        if (!again) {
            break;
        }
        if (is_real) {
            *real = 1;
        } else {
            *bait = 1;
        }
        if (space != NULL) {
            *space = 0;
        } else {
            s[0] = 0;
        }
    }
}

static void normalize(char *dst, int cap, const char *src) {
    int j = 0;
    int sp = 1;

    if (cap <= 0) {
        return;
    }
    for (; src != NULL && *src && j < cap - 1; src++) {
        unsigned char c = (unsigned char)*src;

        if (c >= 'A' && c <= 'Z') {
            c = (unsigned char)(c - 'A' + 'a');
        }
        if ((c >= 'a' && c <= 'z') || c == '\'') {
            if (c != '\'') {
                dst[j++] = (char)c;
            }
            sp = 0;
        } else if (c == ' ' || c == '.' || c == ',' || c == '!' || c == '?' || c == '-') {
            if (!sp && j < cap - 1) {
                dst[j++] = ' ';
                sp = 1;
            }
        }
    }
    if (src != NULL && *src != 0 && *src != ' ' && *src != '.' && *src != ',' && *src != '!' &&
        *src != '?' && *src != '-') {
        /* the cap cut the last word: drop the fragment, so a repeated name does not end as one */
        while (j > 0 && dst[j - 1] != ' ') {
            j--;
        }
    }
    while (j > 0 && dst[j - 1] == ' ') {
        j--;
    }
    dst[j] = 0;
}

/* 1: a command (*kind). 0: words, but not a command. -1: nothing usable (no command). */
static int classify_text(const char *text, float peak, float rms, int *kind) {
    static const struct { const char *phrase; int kind; } table[] = {
        {"come here", VOICE_COME}, {"here boy", VOICE_COME}, {"come boy", VOICE_COME},
        {"come on", VOICE_COME}, {"keep up", VOICE_COME}, {"with me", VOICE_COME},
        {"on me", VOICE_COME}, {"follow", VOICE_COME}, {"heel", VOICE_COME}, {"come", VOICE_COME},
        {"attack him", VOICE_ATTACK}, {"get him", VOICE_ATTACK}, {"sic him", VOICE_ATTACK},
        {"bite him", VOICE_ATTACK}, {"help me", VOICE_ATTACK}, {"save me", VOICE_ATTACK},
        {"attack", VOICE_ATTACK}, {"help", VOICE_ATTACK}, {"sic", VOICE_ATTACK}, {"bite", VOICE_ATTACK},
        {"fuck him up", VOICE_GO}, {"fuck her up", VOICE_GO}, {"get his ass", VOICE_GO},
        {"get her ass", VOICE_GO}, {"get her", VOICE_GO},
        {"go ahead", VOICE_GO}, {"go on", VOICE_GO}, {"go there", VOICE_GO}, {"forward", VOICE_GO}, {"go", VOICE_GO},
        {"stay with me", VOICE_STAY}, {"wait there", VOICE_STAY}, {"stay still", VOICE_STAY},
        {"stay there", VOICE_STAY}, {"hang on", VOICE_STAY}, {"stay", VOICE_STAY},
        {"wait", VOICE_STAY}, {"hold", VOICE_STAY}, {"stop", VOICE_STAY},
        {"sit down", VOICE_SIT}, {"sit", VOICE_SIT},
        {"good boy", VOICE_PRAISE}, {"good dog", VOICE_PRAISE}, {"nice one", VOICE_PRAISE},
        {"who's a good", VOICE_PRAISE}, {"whos a good", VOICE_PRAISE},
        {"attaboy", VOICE_PRAISE}, {"well done", VOICE_PRAISE}, {"praise", VOICE_PRAISE},
        {"bad dog", VOICE_SCOLD}, {"bad boy", VOICE_SCOLD}, {"naughty", VOICE_SCOLD},
        {"bold", VOICE_SCOLD}, {"bad", VOICE_SCOLD}, {"scold", VOICE_SCOLD}, {"shame", VOICE_SCOLD},
        {"give paw", VOICE_SHAKE}, {"shake paw", VOICE_SHAKE}, {"shake", VOICE_SHAKE}, {"paw", VOICE_SHAKE}
    };
    char bare[192];
    int real = 0, bait = 0, i;

    *kind = VOICE_NONE;
    if (peak < SILENCE_PEAK || rms < SILENCE_RMS) {
        return -1;
    }
    normalize(bare, (int)sizeof bare, text);
    if (bare[0] == 0) {
        return -1;
    }
    real = strip_list(bare, kReal, (int)(sizeof kReal / sizeof kReal[0]));
    bait = strip_list(bare, kBait, (int)(sizeof kBait / sizeof kBait[0]));
    strip_cut_name(bare, &real, &bait);
    if (bare[0] == 0) {
        /* Just his name. The prompt's words count only when the clip was loud enough to be him. */
        if (!real && !bait) {
            return -1;
        }
        if (!real && peak < BAIT_PEAK && rms < BAIT_RMS) {
            return -1;
        }
        *kind = VOICE_COME;
        return 1;
    }
    if (strcmp(bare, "here") == 0) {
        *kind = VOICE_COME;
        return 1;
    }
    if (strcmp(bare, "good") == 0) {
        *kind = VOICE_PRAISE;
        return 1;
    }
    if (strcmp(bare, "no") == 0) {
        *kind = VOICE_SCOLD;
        return 1;
    }
    for (i = 0; i < (int)(sizeof table / sizeof table[0]); i++) {
        if (whole(bare, table[i].phrase)) {
            *kind = table[i].kind;
            return 1;
        }
    }
    return 0;
}

int voice_test_classify(const char *text, float peak, float rms, int *kind) {
    int k = VOICE_NONE;
    int use = classify_text(text, peak, rms, &k);

    if (kind != NULL) {
        *kind = k;
    }
    return use;
}

/* ---- one mix of a capture packet, so 24- and 32-bit mics are not dropped as silence ---- */

static int pcm_mono(const void *data, int frames, int channels, int bits, int is_float, float *mono) {
    int i, c;

    if (frames <= 0 || channels <= 0 || channels > 16 || mono == NULL) {
        return -1;
    }
    if (data == NULL) {
        memset(mono, 0, (size_t)frames * sizeof(float));
        return frames;
    }
    if (is_float && bits == 32) {
        const float *src = (const float *)data;

        for (i = 0; i < frames; i++) {
            float a = 0.0f;

            for (c = 0; c < channels; c++) {
                a += src[i * channels + c];
            }
            mono[i] = a / (float)channels;
        }
        return frames;
    }
    if (!is_float && bits == 16) {
        const short *src = (const short *)data;

        for (i = 0; i < frames; i++) {
            float a = 0.0f;

            for (c = 0; c < channels; c++) {
                a += (float)src[i * channels + c] / 32768.0f;
            }
            mono[i] = a / (float)channels;
        }
        return frames;
    }
    if (!is_float && bits == 24) {
        const unsigned char *src = (const unsigned char *)data;

        for (i = 0; i < frames; i++) {
            float a = 0.0f;

            for (c = 0; c < channels; c++) {
                const unsigned char *p = src + (i * channels + c) * 3;
                int v = (int)p[0] | ((int)p[1] << 8) | ((int)p[2] << 16);

                if (v & 0x800000) {
                    v |= ~0xFFFFFF;
                }
                a += (float)v / 8388608.0f;
            }
            mono[i] = a / (float)channels;
        }
        return frames;
    }
    if (!is_float && bits == 32) {
        const int *src = (const int *)data;

        for (i = 0; i < frames; i++) {
            float a = 0.0f;

            for (c = 0; c < channels; c++) {
                a += (float)src[i * channels + c] / 2147483648.0f;
            }
            mono[i] = a / (float)channels;
        }
        return frames;
    }
    return -1;
}

int voice_test_pcm(const void *data, int frames, int channels, int bits, int is_float, float *mono) {
    return pcm_mono(data, frames, channels, bits, is_float, mono);
}

/* ---- per device: a 16 kHz ring, the hold's energy, that mic's noise ---- */

static int nameeq(const char *a, const char *b) {
    if (a == NULL || b == NULL) {
        return 0;
    }
    while (*a != 0 && *b != 0) {
        char ca = *a;
        char cb = *b;

        if (ca >= 'A' && ca <= 'Z') {
            ca = (char)(ca - 'A' + 'a');
        }
        if (cb >= 'A' && cb <= 'Z') {
            cb = (char)(cb - 'A' + 'a');
        }
        if (ca != cb) {
            return 0;
        }
        a++;
        b++;
    }
    return *a == 0 && *b == 0;
}

typedef struct Dev {
    char name[MIC_NAME];
    float ring[PRE_N];
    int ring_n, ring_at;
    float *clip;
    int clip_n;
    double energy;     /* sum of squares during the hold, not the pre-roll */
    float noise;       /* the quiet level, so a soft mic is not judged by 0.02 */
    int noise_n;
    int loud_left;     /* samples left on the old 0.02 gate, after this mic has spoken that loud */
    int quiet;         /* 16 kHz samples under the gate while this device owns the open-mic clip */
    double pos;
    float prev;
    int have_prev;
    int in_rate;
} Dev;

static Dev sDev[MAX_DEV];
static int sDevN;
static int sPtt;
static int sOwner = -1;
static int sFrameTalk;
static int sOpenMic;
static int sHoldLatch;     /* a 5 s clip just closed: the rest of this pass is not an open mic */
static int sPreferOn;      /* a saved name, and that device is actually here */
static char sPrefer[MIC_NAME];
static char sMissPref[MIC_NAME];
static int sHaveFrame;

static struct {
    int have;
    int miss;
    float peak, rms;
    char dev[MIC_NAME];
} sDec;

static void voice_submit_clip(const float *samples, int n, float peak, float rms, const char *dev);
static void voice_submit_miss(const char *dev, float peak, float rms);

static Dev *dev_get(const char *name) {
    int i;

    for (i = 0; i < sDevN; i++) {
        if (nameeq(sDev[i].name, name)) {
            return &sDev[i];
        }
    }
    if (sDevN >= MAX_DEV || name == NULL || name[0] == 0) {
        return NULL;
    }
    memset(&sDev[sDevN], 0, sizeof sDev[0]);
    copy_str(sDev[sDevN].name, MIC_NAME, name);
    sDev[sDevN].noise = VAD_OLD;   /* until the floor is measured, the gate is the old 0.02 */
    return &sDev[sDevN++];
}

static int bank_has(const char *name) {
    int i;

    for (i = 0; i < sDevN; i++) {
        if (nameeq(sDev[i].name, name)) {
            return 1;
        }
    }
    return 0;
}

static void ring_push(Dev *d, float s) {
    d->ring[d->ring_at] = s;
    d->ring_at = (d->ring_at + 1) % PRE_N;
    if (d->ring_n < PRE_N) {
        d->ring_n++;
    }
}

static void clip_add(Dev *d, float s) {
    if (d->clip == NULL) {
        d->clip = (float *)malloc((size_t)MAX_N * sizeof(float));
        if (d->clip == NULL) {
            return;
        }
    }
    if (d->clip_n < MAX_N) {
        d->clip[d->clip_n++] = s;
    }
}

static void preroll(Dev *d) {
    int i, n = d->ring_n;
    int start = (d->ring_at - n + PRE_N) % PRE_N;

    d->clip_n = 0;
    d->energy = 0;
    for (i = 0; i < n; i++) {
        clip_add(d, d->ring[(start + i) % PRE_N]);
    }
}

static int emit_rate(Dev *d, const float *mono, int n, int rate, int to_clip, int to_energy) {
    int out = 0;
    int i;

    if (n <= 0 || rate <= 0) {
        return 0;
    }
    if (rate == RATE) {
        for (i = 0; i < n; i++) {
            ring_push(d, mono[i]);
            if (to_clip) {
                clip_add(d, mono[i]);
            }
            if (to_energy) {
                d->energy += (double)mono[i] * (double)mono[i];
            }
            out++;
        }
        return out;
    }
    {
        double step = (double)rate / (double)RATE;
        double pos = d->pos;

        while (pos < (double)n) {
            int i0 = (int)pos;
            float frac = (float)(pos - (double)i0);
            float a = (i0 == 0 && d->have_prev) ? d->prev : mono[i0 > 0 ? i0 - 1 : 0];
            float b = mono[i0 < n ? i0 : n - 1];
            float s = a + (b - a) * frac;

            ring_push(d, s);
            if (to_clip) {
                clip_add(d, s);
            }
            if (to_energy) {
                d->energy += (double)s * (double)s;
            }
            out++;
            pos += step;
        }
        d->prev = mono[n - 1];
        d->have_prev = 1;
        d->pos = pos - (double)n;
    }
    return out;
}

static float packet_rms(const float *m, int n) {
    double a = 0.0;
    int i;

    if (n <= 0) {
        return 0.0f;
    }
    for (i = 0; i < n; i++) {
        a += (double)m[i] * (double)m[i];
    }
    return (float)sqrt(a / (double)n);
}

static void measure(const float *s, int n, float *peak, float *rms) {
    double a = 0.0;
    float p = 0.0f;
    int i;

    for (i = 0; i < n; i++) {
        float v = s[i] >= 0.0f ? s[i] : -s[i];

        if (v > p) {
            p = v;
        }
        a += (double)s[i] * (double)s[i];
    }
    *peak = p;
    *rms = n > 0 ? (float)sqrt(a / (double)n) : 0.0f;
}

static int too_quiet(float peak, float rms) {
    return peak < SILENCE_PEAK || rms < SILENCE_RMS;
}

static float vad_threshold(const Dev *d) {
    float rel;

    if (d->loud_left > 0) {
        return VAD_OLD;
    }
    rel = d->noise * VAD_RATIO;
    if (rel < VAD_MIN) {
        rel = VAD_MIN;
    }
    if (rel > VAD_OLD) {
        rel = VAD_OLD;
    }
    return rel;
}

static int eligible(const Dev *d) {
    if (!sPreferOn) {
        return 1;
    }
    return nameeq(d->name, sPrefer);
}

static void decided_clip(Dev *d) {
    float peak = 0.0f, rms = 0.0f;

    if (d->clip == NULL || d->clip_n <= 0) {
        return;
    }
    measure(d->clip, d->clip_n, &peak, &rms);
    sDec.have = 1;
    sDec.peak = peak;
    sDec.rms = rms;
    copy_str(sDec.dev, MIC_NAME, d->name);
    if (too_quiet(peak, rms)) {
        sDec.miss = 1;
        voice_submit_miss(d->name, peak, rms);
    } else {
        sDec.miss = 0;
        voice_submit_clip(d->clip, d->clip_n, peak, rms, d->name);
    }
}

static void finish_ptt(void) {
    Dev *best = NULL;
    int i;

    for (i = 0; i < sDevN; i++) {
        Dev *d = &sDev[i];

        if (!eligible(d) || d->clip_n < MIN_N) {
            continue;
        }
        if (best == NULL || d->energy > best->energy) {
            best = d;
        }
    }
    if (best != NULL) {
        decided_clip(best);
    }
    for (i = 0; i < sDevN; i++) {
        sDev[i].clip_n = 0;
        sDev[i].energy = 0.0;
        sDev[i].quiet = 0;
    }
    sOwner = -1;
}

static void finish_open(void) {
    Dev *d;

    if (sOwner < 0 || sOwner >= sDevN) {
        sOwner = -1;
        return;
    }
    d = &sDev[sOwner];
    if (d->clip_n >= MIN_N) {
        decided_clip(d);
    }
    d->clip_n = 0;
    d->energy = 0.0;
    d->quiet = 0;
    sOwner = -1;
}

#if defined(VOICE_CAPTURE)
/* The capture thread drops a device that was unplugged. A phrase it already finished is kept. */
static void voice_logic_remove(const char *name) {
    int i, owner;

    for (i = 0; i < sDevN; i++) {
        if (!nameeq(sDev[i].name, name)) {
            continue;
        }
        owner = sOwner;
        if (owner == i) {
            if (!sPtt && sDev[i].clip_n >= MIN_N) {
                decided_clip(&sDev[i]);
            }
            sOwner = -1;
            owner = -1;
        }
        free(sDev[i].clip);
        if (i != sDevN - 1) {
            sDev[i] = sDev[sDevN - 1];
            if (owner == sDevN - 1) {
                sOwner = i;
            }
        }
        sDevN--;
        return;
    }
}
#endif

static void voice_logic_frame(int talk, int open_mic, int present) {
    char pref[MIC_NAME];

    voice_mic_get(pref, (int)sizeof pref);
    copy_str(sPrefer, MIC_NAME, pref);
    sPreferOn = pref[0] != 0 && present;
    if (pref[0] != 0 && !present) {
        if (strcmp(sMissPref, pref) != 0) {
            VRLOG("voice: saved microphone \"%s\" is not connected; using Auto\n", pref);
            copy_str(sMissPref, MIC_NAME, pref);
        }
    } else {
        sMissPref[0] = 0;
    }
    sHoldLatch = 0;
    sFrameTalk = talk ? 1 : 0;
    sOpenMic = open_mic ? 1 : 0;
    if (sFrameTalk && !sPtt) {
        int i;

        sOwner = -1;   /* the button takes the clip; an open-mic phrase in progress is let go */
        for (i = 0; i < sDevN; i++) {
            sDev[i].quiet = 0;
            preroll(&sDev[i]);
        }
        sPtt = 1;
    }
}

static void voice_logic_end(void) {
    if (!sFrameTalk && sPtt) {
        finish_ptt();
        sPtt = 0;
    }
}

static void note_level(Dev *d, float rms, int n16) {
    if (rms >= VAD_OLD) {
        d->loud_left = LOUD_HOLD;
    } else if (d->loud_left > 0) {
        d->loud_left -= n16 > 0 ? n16 : 1;
        if (d->loud_left < 0) {
            d->loud_left = 0;
        }
    }
}

static void voice_logic_push(const char *name, const float *mono, int n, int rate) {
    Dev *d;
    int idx, n16;
    float rms, thr;

    if (name == NULL || name[0] == 0 || mono == NULL || n <= 0 || rate <= 0) {
        return;
    }
    d = dev_get(name);
    if (d == NULL) {
        return;
    }
    idx = (int)(d - sDev);
    if (d->in_rate != rate) {
        d->in_rate = rate;
        d->pos = 0.0;
        d->have_prev = 0;
    }
    n16 = rate == RATE ? n : (int)((double)n * (double)RATE / (double)rate);
    if (n16 < 1) {
        n16 = 1;
    }
    rms = packet_rms(mono, n);
    note_level(d, rms, n16);
    if (sHoldLatch && !sPtt) {
        emit_rate(d, mono, n, rate, 0, 0);
        return;
    }
    if (sPtt) {
        emit_rate(d, mono, n, rate, 1, 1);
        if (d->clip_n >= MAX_N) {
            finish_ptt();
            sPtt = 0;
            sHoldLatch = 1;
        }
        return;
    }
    thr = vad_threshold(d);
    if (sOpenMic && sOwner < 0 && eligible(d) && rms >= thr) {
        preroll(d);
        sOwner = idx;
        d->quiet = 0;
        emit_rate(d, mono, n, rate, 1, 0);
        return;
    }
    if (sOwner == idx) {
        int emitted = emit_rate(d, mono, n, rate, 1, 0);

        if (rms < thr) {
            d->quiet += emitted;
        } else {
            d->quiet = 0;
        }
        if (d->quiet >= RATE * 45 / 100 || d->clip_n >= MAX_N) {
            finish_open();
        }
        return;
    }
    emit_rate(d, mono, n, rate, 0, 0);
    /* Learn the floor from quiet packets only, so a soft phrase is not mistaken for the noise. */
    if (rms < thr && (d->noise_n < RATE || rms <= d->noise * 1.5f)) {
        float a = d->noise_n < RATE ? 0.35f : 0.05f;

        d->noise = d->noise * (1.0f - a) + rms * a;
        if (d->noise < 1.0e-6f) {
            d->noise = 1.0e-6f;
        }
        d->noise_n += n16;
    }
}

static void logic_reset(void) {
    int i;

    for (i = 0; i < sDevN; i++) {
        free(sDev[i].clip);
    }
    memset(sDev, 0, sizeof sDev);
    sDevN = 0;
    sPtt = 0;
    sOwner = -1;
    sFrameTalk = 0;
    sOpenMic = 0;
    sHoldLatch = 0;
    sPreferOn = 0;
    sPrefer[0] = 0;
    sMissPref[0] = 0;
    sHaveFrame = 0;
    memset(&sDec, 0, sizeof sDec);
    voice_mic_set(NULL, 0);
}

void voice_test_reset(void) {
    logic_reset();
}

void voice_test_device(const char *name) {
    (void)dev_get(name);
}

void voice_test_frame(int talk, int open_mic) {
    char pref[MIC_NAME];
    int present = 1;

    if (sHaveFrame) {
        voice_logic_end();
    }
    voice_mic_get(pref, (int)sizeof pref);
    if (pref[0] != 0) {
        present = bank_has(pref);
    }
    voice_logic_frame(talk, open_mic, present);
    sHaveFrame = 1;
}

void voice_test_push(const char *device, const float *mono, int n, int rate) {
    voice_logic_push(device, mono, n, rate);
}

int voice_test_take(char *device, int cap, int *miss, float *peak, float *rms) {
    if (sHaveFrame) {
        voice_logic_end();
        sHaveFrame = 0;
    }
    if (!sDec.have) {
        return 0;
    }
    if (device != NULL && cap > 0) {
        copy_str(device, cap, sDec.dev);
    }
    if (miss != NULL) {
        *miss = sDec.miss;
    }
    if (peak != NULL) {
        *peak = sDec.peak;
    }
    if (rms != NULL) {
        *rms = sDec.rms;
    }
    sDec.have = 0;
    return 1;
}

#if !defined(VOICE_CAPTURE)

static void voice_submit_clip(const float *samples, int n, float peak, float rms, const char *dev) {
    (void)samples;
    (void)n;
    (void)peak;
    (void)rms;
    (void)dev;
}

static void voice_submit_miss(const char *dev, float peak, float rms) {
    (void)dev;
    (void)peak;
    (void)rms;
}

void voice_init(void) {}
void voice_shutdown(void) {}
void voice_tick(int talk_held) { (void)talk_held; }
int voice_take(void) { return VOICE_NONE; }
int voice_gen(void) { return 0; }
int voice_kind(void) { return VOICE_NONE; }
void voice_copy(char *dst, int cap) { if (dst != NULL && cap > 0) dst[0] = 0; }
void voice_set_debug(int on) { (void)on; }
int voice_debug(void) { return 0; }
void voice_set_open_mic(int on) { (void)on; }
int voice_open_mic(void) { return 0; }
int voice_miss(void) { return 0; }

#else

/* The current Windows SDK declares these and does not put them in uuid.lib. */
const IID IID_IMMDeviceEnumerator = {0xA95664D2, 0x9614, 0x4F35, {0xA7, 0x46, 0xDE, 0x8D, 0xB6, 0x36, 0x17, 0xE6}};
const CLSID CLSID_MMDeviceEnumerator = {0xBCDE0395, 0xE52F, 0x467C, {0x8E, 0x3D, 0xC4, 0x57, 0x92, 0x91, 0x69, 0x2E}};
const IID IID_IAudioClient = {0x1CB9AD4C, 0xDBFA, 0x4c32, {0xB1, 0x78, 0xC2, 0xF5, 0x68, 0xA7, 0x03, 0xB2}};
const IID IID_IAudioCaptureClient = {0xC8ADBD64, 0xE71E, 0x48a0, {0xA4, 0xDE, 0x18, 0x5C, 0x39, 0x5C, 0xD3, 0x17}};
const GUID KSDATAFORMAT_SUBTYPE_PCM = {0x00000001, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};
const GUID KSDATAFORMAT_SUBTYPE_IEEE_FLOAT = {0x00000003, 0x0000, 0x0010, {0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}};

static const PROPERTYKEY kFriendly = {
    {0xA45C254E, 0xDF1C, 0x4EFD, {0x80, 0x20, 0x67, 0xD1, 0x46, 0xA8, 0x50, 0xE0}},
    14
};

static const char *kModelNames[] = {
    "models/ggml-tiny.en.bin", "models/ggml-tiny.bin", "models/ggml-base.en.bin", "models/ggml-base.bin",
    "ggml-tiny.en.bin", "ggml-tiny.bin", "ggml-base.en.bin", "ggml-base.bin"
};

static const char *kPrompt =
    "come here. go. stay. stop. sit. good boy. bad dog. shake. heel. follow. hang on. nice one. naughty. fuck her up. you e. pukui. queep. queen. hee. cut.";
static const char *kMiss = "didn't catch that";

static float clip_gain(float peak) {
    float g;

    if (!(peak > 1.0e-6f && peak < GAIN_BELOW)) {
        return 1.0f;
    }
    g = GAIN_TARGET / peak;
    if (g > GAIN_MAX) {
        g = GAIN_MAX;
    }
    return g;
}

static HANDLE sCapture;
static HANDLE sWorker;
static HANDLE sJobEv;
static volatile LONG sQuit;
static volatile LONG sTalk;

static float sJob[MAX_N];
static int sJobN;
static int sJobReady;
static float sJobPeak, sJobRms;
static char sJobDev[MIC_NAME];

static char sText[192];
static int sCmd;
static int sKind;
static int sMiss;
static int sGen;
static char sModel[1024];

static int mic_open(void) {
    return InterlockedCompareExchange((volatile LONG *)&gVrOptions.whisper_open, 0, 0) != 0;
}

static void voice_submit_clip(const float *samples, int n, float peak, float rms, const char *dev) {
    float gain = clip_gain(peak);
    int i;

    if (n > MAX_N) {
        n = MAX_N;
    }
    if (gain > 1.01f) {
        VRLOG("voice: clip \"%s\" peak %.4f rms %.4f gain %.1f\n", dev, (double)peak, (double)rms, (double)gain);
    } else {
        VRLOG("voice: clip \"%s\" peak %.4f rms %.4f\n", dev, (double)peak, (double)rms);
    }
    EnterCriticalSection(&sMu);
    for (i = 0; i < n; i++) {
        sJob[i] = samples[i] * gain;
    }
    sJobN = n;
    sJobPeak = peak;
    sJobRms = rms;
    copy_str(sJobDev, MIC_NAME, dev);
    sJobReady = 1;
    LeaveCriticalSection(&sMu);
    if (sJobEv != NULL) {
        SetEvent(sJobEv);
    }
}

static void store_phrase(const char *text, int kind, int miss, const char *dev, float peak, float rms) {
    char line[192];

    copy_str(line, (int)sizeof line, text != NULL ? text : "");
    EnterCriticalSection(&sMu);
    copy_str(sText, (int)sizeof sText, line);
    sCmd = miss ? VOICE_NONE : kind;
    sKind = sCmd;
    sMiss = miss ? 1 : 0;
    sGen++;
    LeaveCriticalSection(&sMu);
    if (miss) {
        VRLOG("voice: didn't catch that from \"%s\" (peak %.4f, rms %.4f)\n",
              dev != NULL ? dev : "", (double)peak, (double)rms);
    } else if (kind != VOICE_NONE) {
        VRLOG("voice: \"%s\" from \"%s\" (peak %.4f, rms %.4f)\n",
              line, dev != NULL ? dev : "", (double)peak, (double)rms);
    } else {
        VRLOG("voice: \"%s\" from \"%s\" (no command, peak %.4f, rms %.4f)\n",
              line, dev != NULL ? dev : "", (double)peak, (double)rms);
    }
}

static void voice_submit_miss(const char *dev, float peak, float rms) {
    store_phrase(kMiss, VOICE_NONE, 1, dev, peak, rms);
}

static void quiet_log(enum ggml_log_level level, const char *text, void *user) {
    (void)level;
    (void)text;
    (void)user;
}

static DWORD WINAPI worker_main(LPVOID unused) {
    struct whisper_context_params cp;
    struct whisper_context *ctx;

    (void)unused;
    whisper_log_set(quiet_log, NULL);
    cp = whisper_context_default_params();
    cp.use_gpu = false;
    ctx = whisper_init_from_file_with_params(sModel, cp);
    if (ctx == NULL) {
        fprintf(stderr, "voice: could not load %s\n", sModel);
        return 0;
    }
    VRLOG("voice: %s ready (B talks, F8 open mic, Home hides the transcript)\n", sModel);
    while (!sQuit) {
        float local[MAX_N];
        int n = 0;
        float peak = 0.0f, rms = 0.0f;
        char dev[MIC_NAME];
        struct whisper_full_params p;
        int got;

        dev[0] = 0;
        if (WaitForSingleObject(sJobEv, 100) == WAIT_FAILED) {
            break;
        }
        if (sQuit) {
            break;
        }
        EnterCriticalSection(&sMu);
        if (sJobReady) {
            n = sJobN;
            memcpy(local, sJob, (size_t)n * sizeof(float));
            peak = sJobPeak;
            rms = sJobRms;
            copy_str(dev, MIC_NAME, sJobDev);
            sJobReady = 0;
        }
        LeaveCriticalSection(&sMu);
        if (n < MIN_N) {
            continue;
        }
        if (too_quiet(peak, rms)) {
            store_phrase(kMiss, VOICE_NONE, 1, dev, peak, rms);
            continue;
        }
        p = whisper_full_default_params(WHISPER_SAMPLING_GREEDY);
        p.n_threads = 2;
        p.print_progress = false;
        p.print_realtime = false;
        p.print_timestamps = false;
        p.print_special = false;
        p.translate = false;
        p.no_context = true;
        p.no_timestamps = true;
        p.single_segment = true;
        p.suppress_blank = true;
        p.language = "en";
        p.initial_prompt = kPrompt;
        p.temperature = 0.0f;
        p.temperature_inc = 0.0f;
        p.audio_ctx = 512;
        p.max_tokens = 24;
        got = whisper_full(ctx, p, local, n);
        if (got == 0 && whisper_full_n_segments(ctx) > 0) {
            const char *text = whisper_full_get_segment_text(ctx, 0);
            char norm[192];
            int kind = VOICE_NONE;
            int use;

            normalize(norm, (int)sizeof norm, text != NULL ? text : "");
            use = classify_text(norm, peak, rms, &kind);
            if (use < 0) {
                store_phrase(kMiss, VOICE_NONE, 1, dev, peak, rms);
            } else {
                store_phrase(norm, kind, 0, dev, peak, rms);
            }
        } else {
            store_phrase(kMiss, VOICE_NONE, 1, dev, peak, rms);
        }
    }
    whisper_free(ctx);
    return 0;
}

static int file_ok(const char *path) {
    FILE *f = fopen(path, "rb");

    if (f == NULL) {
        return 0;
    }
    fclose(f);
    return 1;
}

static int find_model(char *out, int cap) {
    const char *base = SDL_GetBasePath();
    const char *user = disc_user_dir();
    int i;

    if (base == NULL) {
        base = ".\\";
    }
    for (i = 0; i < (int)(sizeof kModelNames / sizeof kModelNames[0]); i++) {
        snprintf(out, (size_t)cap, "%s%s", base, kModelNames[i]);
        if (file_ok(out)) {
            return 1;
        }
        if (user != NULL && user[0] != 0) {
            snprintf(out, (size_t)cap, "%s%s", user, kModelNames[i]);
            if (file_ok(out)) {
                return 1;
            }
        }
    }
    return 0;
}

/* ---- every active capture endpoint, reopened when the set or the choice changes ---- */

typedef struct End {
    wchar_t id[128];
    char name[MIC_NAME];
    IAudioClient *client;
    IAudioCaptureClient *cap;
    int rate, channels, bits, is_float;
    int logged;
    int failed_fmt;
    int logged_fail;
    DWORD retry_at;
} End;

static End sEnd[MAX_DEV];
static int sEndN;
static char sListen[MIC_NAME + 16];
static int sNoMic;
static DWORD sSyncAt;
static char sSyncPref[MIC_NAME];

static const char *fmt_desc(int bits, int is_float) {
    if (is_float) {
        return "32-bit float";
    }
    if (bits == 16) {
        return "16-bit pcm";
    }
    if (bits == 24) {
        return "24-bit pcm";
    }
    if (bits == 32) {
        return "32-bit pcm";
    }
    return "pcm";
}

static int format_of(const WAVEFORMATEX *fmt, int *rate, int *channels, int *bits, int *is_float) {
    int stride = 0;

    *rate = (int)fmt->nSamplesPerSec;
    *channels = (int)fmt->nChannels;
    *bits = (int)fmt->wBitsPerSample;
    *is_float = fmt->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
    if (fmt->wFormatTag == WAVE_FORMAT_EXTENSIBLE) {
        const WAVEFORMATEXTENSIBLE *ex = (const WAVEFORMATEXTENSIBLE *)fmt;

        *is_float = IsEqualGUID(&ex->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
        if (IsEqualGUID(&ex->SubFormat, &KSDATAFORMAT_SUBTYPE_PCM)) {
            *is_float = 0;
        }
    }
    /* The buffer's stride is what we read. A "24-bit" endpoint is often 24 valid bits
     * left-aligned in a 32-bit container; that is 32-bit integer PCM, not 3-byte samples. */
    if (*channels > 0 && fmt->nBlockAlign > 0 && (fmt->nBlockAlign % (WORD)*channels) == 0) {
        stride = (int)(fmt->nBlockAlign / (WORD)*channels);
    } else if (*bits == 16 || *bits == 24 || *bits == 32) {
        stride = *bits / 8;
    }
    if (*rate <= 0 || *channels <= 0 || *channels > 16) {
        return 0;
    }
    if (*is_float && (*bits == 32 || stride == 4)) {
        *bits = 32;
        return 1;
    }
    if (!*is_float && stride == 2) {
        *bits = 16;
        return 1;
    }
    if (!*is_float && stride == 3) {
        *bits = 24;
        return 1;
    }
    if (!*is_float && stride == 4) {
        *bits = 32;
        return 1;
    }
    return 0;
}

static void end_close_client(End *e) {
    if (e->client != NULL && e->cap != NULL) {
        IAudioClient_Stop(e->client);
    }
    if (e->cap != NULL) {
        IAudioCaptureClient_Release(e->cap);
        e->cap = NULL;
    }
    if (e->client != NULL) {
        IAudioClient_Release(e->client);
        e->client = NULL;
    }
}

static void end_remove_at(int i) {
    voice_logic_remove(sEnd[i].name);
    end_close_client(&sEnd[i]);
    if (i != sEndN - 1) {
        sEnd[i] = sEnd[sEndN - 1];
    }
    sEndN--;
}

static void wchar_copy(wchar_t *dst, int cap, const wchar_t *src) {
    int i = 0;

    if (cap <= 0) {
        return;
    }
    if (src == NULL) {
        dst[0] = 0;
        return;
    }
    while (src[i] != 0 && i < cap - 1) {
        dst[i] = src[i];
        i++;
    }
    dst[i] = 0;
}

static void device_name(IMMDevice *dev, char *dst, int cap) {
    IPropertyStore *store = NULL;
    PROPVARIANT v;

    dst[0] = 0;
    if (FAILED(IMMDevice_OpenPropertyStore(dev, STGM_READ, &store))) {
        copy_str(dst, cap, "Microphone");
        return;
    }
    PropVariantInit(&v);
    if (SUCCEEDED(IPropertyStore_GetValue(store, &kFriendly, &v)) && v.vt == VT_LPWSTR && v.pwszVal != NULL) {
        WideCharToMultiByte(CP_UTF8, 0, v.pwszVal, -1, dst, cap, NULL, NULL);
    }
    PropVariantClear(&v);
    IPropertyStore_Release(store);
    if (dst[0] == 0) {
        copy_str(dst, cap, "Microphone");
    }
}

static void unique_name(char *name) {
    char base[MIC_NAME];
    int n = 2;
    int i, used;

    used = 0;
    for (i = 0; i < sEndN; i++) {
        if (strcmp(sEnd[i].name, name) == 0) {
            used = 1;
        }
    }
    if (!used) {
        return;
    }
    copy_str(base, MIC_NAME, name);
    while (n < 10) {
        int clash = 0;

        snprintf(name, MIC_NAME, "%s (%d)", base, n);
        for (i = 0; i < sEndN; i++) {
            if (strcmp(sEnd[i].name, name) == 0) {
                clash = 1;
            }
        }
        if (!clash) {
            return;
        }
        n++;
    }
}

static int end_find(const wchar_t *id) {
    int i;

    for (i = 0; i < sEndN; i++) {
        if (wcscmp(sEnd[i].id, id) == 0) {
            return i;
        }
    }
    return -1;
}

static int end_open(End *e, IMMDevice *dev) {
    IAudioClient *client = NULL;
    IAudioCaptureClient *cap = NULL;
    WAVEFORMATEX *fmt = NULL;
    int rate = 0, channels = 0, bits = 0, is_float = 0;
    HRESULT hr;

    hr = IMMDevice_Activate(dev, &IID_IAudioClient, CLSCTX_ALL, NULL, (void **)&client);
    if (FAILED(hr)) {
        if (!e->logged_fail) {
            VRLOG("voice: capture \"%s\" could not be opened\n", e->name);
            e->logged_fail = 1;
        }
        e->retry_at = GetTickCount() + 2000;
        return 0;
    }
    hr = IAudioClient_GetMixFormat(client, &fmt);
    if (FAILED(hr) || fmt == NULL) {
        if (fmt != NULL) {
            CoTaskMemFree(fmt);
        }
        IAudioClient_Release(client);
        if (!e->logged_fail) {
            VRLOG("voice: capture \"%s\" could not be opened\n", e->name);
            e->logged_fail = 1;
        }
        e->retry_at = GetTickCount() + 2000;
        return 0;
    }
    if (!format_of(fmt, &rate, &channels, &bits, &is_float)) {
        CoTaskMemFree(fmt);
        IAudioClient_Release(client);
        if (!e->failed_fmt) {
            VRLOG("voice: capture \"%s\" skipped (format is not 16/24/32-bit pcm or float)\n", e->name);
            e->failed_fmt = 1;
        }
        e->retry_at = GetTickCount() + 2000;
        return 0;
    }
    e->rate = rate;
    e->channels = channels;
    e->bits = bits;
    e->is_float = is_float;
    if (!e->logged) {
        VRLOG("voice: capture \"%s\" %d Hz, %d ch, %s\n", e->name, rate, channels, fmt_desc(bits, is_float));
        e->logged = 1;
    }
    hr = IAudioClient_Initialize(client, AUDCLNT_SHAREMODE_SHARED, 0, 2000000, 0, fmt, NULL);
    CoTaskMemFree(fmt);
    if (FAILED(hr)) {
        IAudioClient_Release(client);
        if (!e->logged_fail) {
            VRLOG("voice: capture \"%s\" could not be opened\n", e->name);
            e->logged_fail = 1;
        }
        e->retry_at = GetTickCount() + 2000;
        return 0;
    }
    hr = IAudioClient_GetService(client, &IID_IAudioCaptureClient, (void **)&cap);
    if (FAILED(hr) || FAILED(IAudioClient_Start(client))) {
        if (cap != NULL) {
            IAudioCaptureClient_Release(cap);
        }
        IAudioClient_Release(client);
        if (!e->logged_fail) {
            VRLOG("voice: capture \"%s\" could not be opened\n", e->name);
            e->logged_fail = 1;
        }
        e->retry_at = GetTickCount() + 2000;
        return 0;
    }
    e->client = client;
    e->cap = cap;
    e->failed_fmt = 0;
    e->logged_fail = 0;
    e->retry_at = 0;
    return 1;
}

static int name_wanted(const char *name, const char *pref, int present) {
    if (pref[0] == 0 || !present) {
        return 1;   /* Auto, or the saved name is gone: every mic, and the loud one is chosen */
    }
    return nameeq(name, pref);
}

static void publish_list(void) {
    int i;

    mic_lock();
    sListN = sEndN;
    for (i = 0; i < sEndN; i++) {
        copy_str(sList[i], MIC_NAME, sEnd[i].name);
    }
    mic_unlock();
}

static void log_listening(const char *pref, int present) {
    char line[MIC_NAME + 16];

    if (pref[0] != 0 && present) {
        snprintf(line, sizeof line, "\"%s\"", pref);
    } else {
        snprintf(line, sizeof line, "Auto");
    }
    if (strcmp(line, sListen) != 0) {
        VRLOG("voice: listening %s\n", line);
        copy_str(sListen, (int)sizeof sListen, line);
    }
}

static void reconcile(IMMDeviceEnumerator *en) {
    IMMDeviceCollection *col = NULL;
    char pref[MIC_NAME];
    wchar_t seen[MAX_DEV][128];
    int seen_n = 0;
    int present = 0;
    UINT count = 0, i;
    HRESULT hr;

    voice_mic_get(pref, (int)sizeof pref);
    copy_str(sSyncPref, MIC_NAME, pref);
    hr = IMMDeviceEnumerator_EnumAudioEndpoints(en, eCapture, DEVICE_STATE_ACTIVE, &col);
    if (FAILED(hr) || col == NULL) {
        return;
    }
    IMMDeviceCollection_GetCount(col, &count);
    for (i = 0; i < count && seen_n < MAX_DEV; i++) {
        IMMDevice *dev = NULL;
        LPWSTR id = NULL;
        int at;

        if (FAILED(IMMDeviceCollection_Item(col, i, &dev)) || dev == NULL) {
            continue;
        }
        if (FAILED(IMMDevice_GetId(dev, &id)) || id == NULL) {
            IMMDevice_Release(dev);
            continue;
        }
        at = end_find(id);
        if (at < 0 && sEndN < MAX_DEV) {
            at = sEndN;
            memset(&sEnd[at], 0, sizeof sEnd[0]);
            wchar_copy(sEnd[at].id, 128, id);
            device_name(dev, sEnd[at].name, MIC_NAME);
            unique_name(sEnd[at].name);
            sEndN++;
            /* Log the format even when this pass will not keep the client (a pinned other mic). */
            if (!end_open(&sEnd[at], dev)) {
                /* The name is still listed. A later pass retries the open. */
            } else if (!name_wanted(sEnd[at].name, pref, 1)) {
                /* Opened so the format could be logged; not the one the player picked. */
                end_close_client(&sEnd[at]);
            }
        }
        if (at >= 0 && seen_n < MAX_DEV) {
            wchar_copy(seen[seen_n], 128, id);
            seen_n++;
        }
        CoTaskMemFree(id);
        IMMDevice_Release(dev);
    }
    IMMDeviceCollection_Release(col);
    for (i = 0; i < (UINT)sEndN; ) {
        int keep = 0;
        int s;

        for (s = 0; s < seen_n; s++) {
            if (wcscmp(sEnd[i].id, seen[s]) == 0) {
                keep = 1;
            }
        }
        if (!keep) {
            end_remove_at((int)i);
        } else {
            i++;
        }
    }
    present = pref[0] == 0;
    for (i = 0; i < (UINT)sEndN; i++) {
        if (pref[0] != 0 && nameeq(sEnd[i].name, pref)) {
            present = 1;
        }
    }
    if (sEndN == 0) {
        if (!sNoMic) {
            fprintf(stderr, "voice: no microphone\n");
            sNoMic = 1;
        }
    } else {
        sNoMic = 0;
    }
    for (i = 0; i < (UINT)sEndN; i++) {
        int want = name_wanted(sEnd[i].name, pref, present);

        if (want && sEnd[i].cap == NULL && (sEnd[i].retry_at == 0 || GetTickCount() >= sEnd[i].retry_at)) {
            IMMDevice *dev = NULL;

            if (SUCCEEDED(IMMDeviceEnumerator_GetDevice(en, sEnd[i].id, &dev)) && dev != NULL) {
                end_open(&sEnd[i], dev);
                IMMDevice_Release(dev);
            }
        } else if (!want && sEnd[i].cap != NULL) {
            end_close_client(&sEnd[i]);
        }
    }
    publish_list();
    log_listening(pref, present);
}

static int prefer_listed(void) {
    char pref[MIC_NAME];
    int i;

    voice_mic_get(pref, (int)sizeof pref);
    if (pref[0] == 0) {
        return 1;
    }
    for (i = 0; i < sEndN; i++) {
        if (nameeq(sEnd[i].name, pref)) {
            return 1;
        }
    }
    return 0;
}

static void drain_end(End *e) {
    HRESULT hr;
    UINT32 packet = 0;

    if (e->cap == NULL) {
        return;
    }
    hr = IAudioCaptureClient_GetNextPacketSize(e->cap, &packet);
    if (FAILED(hr)) {
        end_close_client(e);
        e->retry_at = GetTickCount() + 1000;
        return;
    }
    while (packet > 0 && !sQuit) {
        BYTE *data = NULL;
        UINT32 frames = 0;
        DWORD flags = 0;
        float stack[2048];
        float *mono;
        int heap = 0;

        hr = IAudioCaptureClient_GetBuffer(e->cap, &data, &frames, &flags, NULL, NULL);
        if (FAILED(hr)) {
            end_close_client(e);
            e->retry_at = GetTickCount() + 1000;
            return;
        }
        if (frames > 2048) {
            mono = (float *)malloc((size_t)frames * sizeof(float));
            heap = 1;
        } else {
            mono = stack;
        }
        if (mono != NULL &&
            pcm_mono((flags & AUDCLNT_BUFFERFLAGS_SILENT) ? NULL : data, (int)frames, e->channels, e->bits,
                     e->is_float, mono) > 0) {
            voice_logic_push(e->name, mono, (int)frames, e->rate);
        }
        if (heap) {
            free(mono);
        }
        IAudioCaptureClient_ReleaseBuffer(e->cap, frames);
        hr = IAudioCaptureClient_GetNextPacketSize(e->cap, &packet);
        if (FAILED(hr)) {
            packet = 0;
        }
    }
}

static DWORD WINAPI capture_main(LPVOID unused) {
    IMMDeviceEnumerator *en = NULL;
    HRESULT hr;

    (void)unused;
    CoInitializeEx(NULL, COINIT_MULTITHREADED);
    hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en);
    while (!sQuit) {
        char pref[MIC_NAME];
        DWORD now = GetTickCount();
        int i, got = 0;

        voice_mic_get(pref, (int)sizeof pref);
        if (en == NULL || now - sSyncAt >= 500 || strcmp(pref, sSyncPref) != 0) {
            if (en == NULL) {
                hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void **)&en);
            }
            if (en != NULL) {
                reconcile(en);
            }
            sSyncAt = now;
        }
        voice_logic_frame(InterlockedCompareExchange(&sTalk, 0, 0) != 0, mic_open(), prefer_listed());
        for (i = 0; i < sEndN && !sQuit; i++) {
            UINT32 pending = 0;

            if (sEnd[i].cap == NULL) {
                continue;
            }
            if (SUCCEEDED(IAudioCaptureClient_GetNextPacketSize(sEnd[i].cap, &pending)) && pending > 0) {
                got = 1;
            }
            drain_end(&sEnd[i]);
        }
        voice_logic_end();
        if (!got) {
            Sleep(8);   /* idle mics stay asleep; a few devices cost one poll, not a core */
        }
    }
    while (sEndN > 0) {
        end_remove_at(0);
    }
    if (en != NULL) {
        IMMDeviceEnumerator_Release(en);
    }
    CoUninitialize();
    return 0;
}

void voice_init(void) {
    if (sStarted) {
        return;
    }
    if (!find_model(sModel, (int)sizeof sModel)) {
        fprintf(stderr, "voice: no model (ggml-tiny.en.bin or ggml-base.en.bin beside the game, or in models/ or user/)\n");
        return;
    }
    InitializeCriticalSection(&sMu);
    sJobEv = CreateEvent(NULL, FALSE, FALSE, NULL);
    sQuit = 0;
    sStarted = 1;
    sCapture = CreateThread(NULL, 0, capture_main, NULL, 0, NULL);
    sWorker = CreateThread(NULL, 0, worker_main, NULL, 0, NULL);
}

void voice_shutdown(void) {
    if (!sStarted) {
        return;
    }
    InterlockedExchange(&sQuit, 1);
    if (sJobEv != NULL) {
        SetEvent(sJobEv);
    }
    if (sCapture != NULL) {
        WaitForSingleObject(sCapture, 3000);
        CloseHandle(sCapture);
        sCapture = NULL;
    }
    if (sWorker != NULL) {
        WaitForSingleObject(sWorker, 15000);   /* one tiny pass can still be inside whisper */
        CloseHandle(sWorker);
        sWorker = NULL;
    }
    if (sJobEv != NULL) {
        CloseHandle(sJobEv);
        sJobEv = NULL;
    }
    sStarted = 0;
    DeleteCriticalSection(&sMu);
}

void voice_tick(int talk_held) {
    InterlockedExchange(&sTalk, talk_held ? 1 : 0);
}

int voice_take(void) {
    int id = VOICE_NONE;

    if (!sStarted) {
        return VOICE_NONE;
    }
    EnterCriticalSection(&sMu);
    id = sCmd;
    sCmd = VOICE_NONE;
    LeaveCriticalSection(&sMu);
    return id;
}

int voice_gen(void) {
    int g = 0;

    if (!sStarted) {
        return 0;
    }
    EnterCriticalSection(&sMu);
    g = sGen;
    LeaveCriticalSection(&sMu);
    return g;
}

int voice_kind(void) {
    int k = VOICE_NONE;

    if (!sStarted) {
        return VOICE_NONE;
    }
    EnterCriticalSection(&sMu);
    k = sKind;
    LeaveCriticalSection(&sMu);
    return k;
}

void voice_copy(char *dst, int cap) {
    if (dst == NULL || cap <= 0) {
        return;
    }
    dst[0] = 0;
    if (!sStarted) {
        return;
    }
    EnterCriticalSection(&sMu);
    copy_str(dst, cap, sText);
    LeaveCriticalSection(&sMu);
}

void voice_set_debug(int on) {
    gVrOptions.whisper_debug = on ? 2 : 0;
    VRLOG("voice: subtitles %s\n", voice_debug() ? "on" : "off");
}

int voice_debug(void) { return gVrOptions.whisper_debug; }

void voice_set_open_mic(int on) {
    InterlockedExchange((volatile LONG *)&gVrOptions.whisper_open, on ? 1 : 0);
    VRLOG("voice: open mic %s\n", voice_open_mic() ? "on" : "off");
}

int voice_open_mic(void) {
    return mic_open();
}

int voice_miss(void) {
    int m = 0;

    if (!sStarted) {
        return 0;
    }
    EnterCriticalSection(&sMu);
    m = sMiss;
    LeaveCriticalSection(&sMu);
    return m;
}

#endif
