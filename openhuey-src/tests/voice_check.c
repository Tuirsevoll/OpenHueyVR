/* The device choice and the silence guard (platform/voice.c), fed buffers. No microphone is
 * opened and voice_init is not called.
 *
 *   voice-check
 */
#include <math.h>
#include <stdio.h>
#include <string.h>

#include "platform/vr.h"
#include "platform/voice.h"

VrOptions gVrOptions;

static int sFail;

static void expect(int cond, const char *msg) {
    if (!cond) {
        fprintf(stderr, "FAIL %s\n", msg);
        sFail++;
    }
}

static void sine(float *dst, int n, float amp) {
    int i;

    for (i = 0; i < n; i++) {
        dst[i] = amp * sinf(0.31f * (float)i);
    }
}

static void flat(float *dst, int n, float v) {
    int i;

    for (i = 0; i < n; i++) {
        dst[i] = v;
    }
}

static int near(float a, float b) {
    float d = a - b;

    if (d < 0.0f) {
        d = -d;
    }
    return d < 0.002f;
}

/* A hold, then the button up. The clip is decided on the release. */
static int hold(const char *a, const float *as, int an, const char *b, const float *bs, int bn,
                char *dev, int cap, int *miss, float *peak, float *rms) {
    voice_test_frame(1, 0);
    if (a != NULL && as != NULL && an > 0) {
        voice_test_push(a, as, an, 16000);
    }
    if (b != NULL && bs != NULL && bn > 0) {
        voice_test_push(b, bs, bn, 16000);
    }
    voice_test_frame(0, 0);
    return voice_test_take(dev, cap, miss, peak, rms);
}

static void test_ptt_picks_the_louder_mic(void) {
    float loud[8000], quiet[8000];
    char dev[64];
    int miss = 1, got;
    float peak = 0.0f, rms = 0.0f;

    sine(loud, 8000, 0.30f);
    sine(quiet, 8000, 0.01f);
    voice_test_reset();
    voice_test_device("Desktop");
    voice_test_device("Steam Frame");
    got = hold("Desktop", quiet, 8000, "Steam Frame", loud, 8000, dev, 64, &miss, &peak, &rms);
    expect(got, "ptt decided a clip");
    expect(strcmp(dev, "Steam Frame") == 0, "ptt picked the mic that was spoken into");
    expect(!miss, "a loud clip is not silence");
    expect(peak > 0.2f, "loud clip keeps its peak");
}

static void test_ptt_silence_is_not_a_command(void) {
    float quiet[8000];
    char dev[64];
    int miss = 0, got;

    flat(quiet, 8000, 0.0001f);
    voice_test_reset();
    voice_test_device("Desktop");
    got = hold("Desktop", quiet, 8000, NULL, NULL, 0, dev, 64, &miss, NULL, NULL);
    expect(got, "silence still decides a clip");
    expect(miss, "silence is didn't catch that, not a command");
    expect(strcmp(dev, "Desktop") == 0, "the silent clip names its device");
}

static void test_short_hold_is_dropped(void) {
    float loud[400];
    char dev[64];

    sine(loud, 400, 0.4f);
    voice_test_reset();
    voice_test_device("Desktop");
    expect(!hold("Desktop", loud, 400, NULL, NULL, 0, dev, 64, NULL, NULL, NULL), "a tap shorter than the minimum is not a phrase");
}

static void test_named_mic_wins_even_when_quieter(void) {
    float loud[8000], soft[8000];
    char dev[64];
    int miss = 1, got;

    sine(loud, 8000, 0.40f);
    sine(soft, 8000, 0.08f);
    voice_test_reset();
    voice_test_device("Desktop");
    voice_test_device("Steam Frame");
    voice_mic_set("steam frame", 11);   /* the saved name, any case */
    got = hold("Desktop", loud, 8000, "Steam Frame", soft, 8000, dev, 64, &miss, NULL, NULL);
    expect(got && !miss, "the named mic's speech is a clip");
    expect(strcmp(dev, "Steam Frame") == 0, "a chosen mic is not replaced by a louder one");
}

static void test_named_mic_silence_does_not_fall_through(void) {
    float loud[8000], quiet[8000];
    char dev[64];
    int miss = 0, got;

    sine(loud, 8000, 0.40f);
    flat(quiet, 8000, 0.0001f);
    voice_test_reset();
    voice_test_device("Desktop");
    voice_test_device("Steam Frame");
    voice_mic_set("Steam Frame", 11);
    got = hold("Desktop", loud, 8000, "Steam Frame", quiet, 8000, dev, 64, &miss, NULL, NULL);
    expect(got, "the named mic still decides");
    expect(miss, "its silence is not the other mic's command");
    expect(strcmp(dev, "Steam Frame") == 0, "the other mic is not used while the named one is here");
}

static void test_missing_name_falls_back_to_auto(void) {
    float loud[8000], quiet[8000];
    char dev[64];
    int miss = 1, got;

    sine(loud, 8000, 0.30f);
    flat(quiet, 8000, 0.0001f);
    voice_test_reset();
    voice_test_device("Desktop");
    voice_test_device("Steam Frame");
    voice_mic_set("Not plugged in", 14);
    got = hold("Desktop", quiet, 8000, "Steam Frame", loud, 8000, dev, 64, &miss, NULL, NULL);
    expect(got && !miss, "a missing saved mic falls back to a real clip");
    expect(strcmp(dev, "Steam Frame") == 0, "Auto then picks the mic that was spoken into");
}

static void test_open_mic_keeps_the_first_device(void) {
    float speech[6400], louder[6400], hush[8000];
    char dev[64];
    int miss = 1, got;
    float peak = 0.0f;

    sine(speech, 6400, 0.08f);
    sine(louder, 6400, 0.30f);
    flat(hush, 8000, 0.0f);
    voice_test_reset();
    voice_test_device("Headset");
    voice_test_device("Desktop");
    voice_test_frame(0, 1);
    voice_test_push("Headset", speech, 6400, 16000);   /* crosses first */
    voice_test_push("Desktop", louder, 6400, 16000);   /* louder, too late */
    voice_test_push("Headset", hush, 8000, 16000);     /* the pause that ends the clip */
    voice_test_push("Desktop", louder, 6400, 16000);
    got = voice_test_take(dev, 64, &miss, &peak, NULL);
    expect(got, "open mic ended a clip");
    expect(!miss && peak > 0.05f, "the clip is the speech, not the pause");
    expect(strcmp(dev, "Headset") == 0, "open mic stays with the device that started it");
}

static void test_open_mic_follows_a_quiet_noise_floor(void) {
    float noise[800], speech[6400], hush[8000];
    char dev[64];
    int miss = 1, got, i;

    flat(noise, 800, 0.001f);
    sine(speech, 6400, 0.015f);   /* rms about 0.01: under the old fixed 0.02, over a learned floor */
    flat(hush, 8000, 0.0f);
    voice_test_reset();
    voice_test_device("QuietMic");
    voice_test_frame(0, 1);
    for (i = 0; i < 20; i++) {
        voice_test_push("QuietMic", noise, 800, 16000);
    }
    voice_test_push("QuietMic", speech, 6400, 16000);
    voice_test_push("QuietMic", hush, 8000, 16000);
    got = voice_test_take(dev, 64, &miss, NULL, NULL);
    expect(got && !miss, "a quiet mic starts once its noise floor is known");
    expect(strcmp(dev, "QuietMic") == 0, "the quiet clip names that mic");

    /* The same level, before any floor is learned, stays under the old 0.02 gate. */
    voice_test_reset();
    voice_test_device("QuietMic");
    voice_test_frame(0, 1);
    voice_test_push("QuietMic", speech, 6400, 16000);
    voice_test_push("QuietMic", hush, 8000, 16000);
    expect(!voice_test_take(dev, 64, &miss, NULL, NULL), "before the floor is learned, 0.02 still holds");
}

static void test_classify(void) {
    int kind = 99;

    expect(voice_test_classify("come here", 0.001f, 0.0004f, &kind) < 0 && kind == VOICE_NONE,
           "a silent clip's \"come here\" is not a command");
    expect(voice_test_classify("", 0.4f, 0.1f, &kind) < 0, "an empty result is not Come");
    expect(voice_test_classify("queep", 0.01f, 0.004f, &kind) < 0 && kind == VOICE_NONE,
           "a quiet \"queep\" is the prompt, not the dog");
    expect(voice_test_classify("pukui", 0.01f, 0.004f, &kind) < 0, "quiet \"pukui\" is not Come");
    expect(voice_test_classify("hee", 0.01f, 0.004f, &kind) < 0, "quiet \"hee\" is not Come");
    expect(voice_test_classify("cut", 0.01f, 0.004f, &kind) < 0, "quiet \"cut\" is not Come");
    expect(voice_test_classify("you e", 0.01f, 0.004f, &kind) < 0, "quiet \"you e\" is not Come");
    expect(voice_test_classify("queep", 0.2f, 0.05f, &kind) > 0 && kind == VOICE_COME,
           "a loud \"queep\" is still his name");
    expect(voice_test_classify("hewie", 0.01f, 0.004f, &kind) > 0 && kind == VOICE_COME,
           "his name, even quiet, is Come");
    expect(voice_test_classify("come here queep", 0.2f, 0.05f, &kind) > 0 && kind == VOICE_COME,
           "a real phrase still matches with his name beside it");
    expect(voice_test_classify("good boy", 0.2f, 0.05f, &kind) > 0 && kind == VOICE_PRAISE, "good boy is praise");
    expect(voice_test_classify("hello there", 0.2f, 0.05f, &kind) == 0 && kind == VOICE_NONE,
           "other words are not a command and not a miss");
}

static void test_pcm_widths(void) {
    float mono[4];
    unsigned char pcm24[6];
    short pcm16[2];
    int pcm32[1];
    float pcmf[1];

    pcm16[0] = 16384;
    expect(voice_test_pcm(pcm16, 1, 1, 16, 0, mono) == 1 && near(mono[0], 0.5f), "16-bit pcm");
    pcm16[0] = 16384;
    pcm16[1] = -16384;
    expect(voice_test_pcm(pcm16, 1, 2, 16, 0, mono) == 1 && near(mono[0], 0.0f), "16-bit stereo averages");

    pcm24[0] = 0x00;
    pcm24[1] = 0x00;
    pcm24[2] = 0x40;   /* +0.5 */
    pcm24[3] = 0x00;
    pcm24[4] = 0x00;
    pcm24[5] = 0xC0;   /* -0.5 */
    expect(voice_test_pcm(pcm24, 2, 1, 24, 0, mono) == 2 && near(mono[0], 0.5f) && near(mono[1], -0.5f),
           "24-bit pcm");

    pcm32[0] = 1073741824;   /* +0.5 */
    expect(voice_test_pcm(pcm32, 1, 1, 32, 0, mono) == 1 && near(mono[0], 0.5f), "32-bit integer pcm");

    pcmf[0] = 0.25f;
    expect(voice_test_pcm(pcmf, 1, 1, 32, 1, mono) == 1 && near(mono[0], 0.25f), "32-bit float");
    expect(voice_test_pcm(pcm16, 1, 1, 8, 0, mono) < 0, "8-bit is not a capture format we pretend is silence");
    expect(voice_test_pcm(NULL, 2, 1, 16, 0, mono) == 2 && mono[0] == 0.0f && mono[1] == 0.0f,
           "a silent packet is zeros, not unread memory");
}

int main(void) {
    test_ptt_picks_the_louder_mic();
    test_ptt_silence_is_not_a_command();
    test_short_hold_is_dropped();
    test_named_mic_wins_even_when_quieter();
    test_named_mic_silence_does_not_fall_through();
    test_missing_name_falls_back_to_auto();
    test_open_mic_keeps_the_first_device();
    test_open_mic_follows_a_quiet_noise_floor();
    test_classify();
    test_pcm_widths();
    if (sFail != 0) {
        fprintf(stderr, "%d failed\n", sFail);
        return 1;
    }
    printf("voice-check: device choice and silence guard ok\n");
    return 0;
}
