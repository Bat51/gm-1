/* SPDX-License-Identifier: GPL-3.0-only
 * gm_skip et gm_overload derivent de fm1-ctl (app/dsp/gm.c, MPL-2.0, Copyright (C) 2026 Charles Vestal) */
/* Le module GM (gm.h) : Sonivox EAS derriere une file MIDI, ses 22,05 kHz doubles vers 44,1. Une unite, -O2.
 * Repris de fm1-polly (dsp/gm.c) ; GM-1 : sans l'arrangeur (arr_late_offs, arr_block, gm_midi_now), avec la
 * polyphonie de GM_VOICES et la protection de surcharge de CTL-1 (gm_overload, gm_skip), plus sa remontee, le GM
 * reset en une entree de file (gm_reset_all) et le compte des pertes (gm_dropped). */
#include "gm.h"
#include "bankmix.h"
#include "eas/eas.h"
#include "eas/eas_data.h"
#include "eas/eas_synth.h"
#include "eas/eas_reverb.h"
#include "eas/eas_chorus.h"

#define BARRIER() __asm__ volatile("" ::: "memory")
#define EAS_FRAMES BUFFER_SIZE_IN_MONO_SAMPLES        /* 128 at 22.05 kHz: half of the FM-1's 256 */

volatile uint32_t gm_dropped;
volatile uint8_t gm_voices;
volatile uint8_t gm_poly = GM_VOICES;
volatile uint8_t gm_program[GM_NCH];
volatile float gm_level;

static EAS_DATA_HANDLE eas;
static EAS_HANDLE stream;
static int ready;
static int skipped;                               /* gm_skip ran: every note off at the next render */
/* the overload guard. EAS fades the voices it takes away (VMMuteVoice): they still render in the next blocks, so
 * the overloads signalled during the GUARD_BLOCKS renders after a drop are ignored (one drop of 4, not a cascade).
 * calm: frames since the last overload signal (any, ignored or not); after RECOVER_FRAMES of it, one voice back
 * every STEP_FRAMES (up: frames towards the next) */
#define GUARD_BLOCKS 2u
#define RECOVER_FRAMES (2u * 44100u)
#define STEP_FRAMES (44100u / 5u)                 /* 200 ms */
static uint32_t calm, up, since_drop = GUARD_BLOCKS + 1u;

/* the queue: 3-byte messages, the main loop writes, the render reads; Q_RESET (no message packs to it: bit 31) is
 * a GM reset, applied where it stands */
#define QN 256u
#define Q_RESET 0x80000000u
static uint32_t q[QN];
static volatile uint32_t q_w, q_r;
static void q_put(uint32_t m)
{
    uint32_t w = q_w;
    if (w - q_r >= QN) {
        gm_dropped++;
        return;
    }
    q[w % QN] = m;
    BARRIER();
    q_w = w + 1;
}
void gm_midi(uint32_t st, uint32_t d1, uint32_t d2)
{
    q_put((st & 0xFFu) | (d1 & 0x7Fu) << 8 | (d2 & 0x7Fu) << 16);
}
void gm_reset_all(void) { q_put(Q_RESET); }
void gm_panic(void)
{
    for (uint32_t ch = 0; ch < GM_NCH; ch++) {
        gm_midi(0xB0u | ch, 123, 0);              /* all notes off */
        gm_midi(0xB0u | ch, 120, 0);              /* all sound off */
    }
}

/* the effects asked for, packed in one word (never torn), a count above them so a repeat is seen too */
static volatile uint32_t fx_req, fx_done;
void gm_fx(uint32_t rt, uint32_t rl, uint32_t ct, uint32_t cl)
{
    uint32_t seq = (fx_req >> 24) + 1u;
    fx_req = (rt > 4u ? 4u : rt) | (rl & 127u) << 3 | (ct & 3u) << 10 | (cl & 127u) << 12 | seq << 24;
}
/* a preset sets the module's own wet and dry: the dry goes back to none (the voices mix it: EAS's sends,
 * _CC_REVERB / _CC_CHORUS). The levels glide to what is asked over FX_RAMP blocks (no click). An effect off
 * (reverb type 0, or a level 0) is off in the synth too: the voices stop feeding it at once, its tail rings
 * while its level glides down, then it stops (idle, it costs nothing, and starts clean: eas_voicemgt.c) */
#define FX_RAMP 4
static int32_t rev_wet = -1, rev_to, rev_step, cho_lvl = -1, cho_to, cho_step;
static void fx_set(uint32_t v)
{
    uint32_t rt = v & 7u, rl = v >> 3 & 127u, ct = v >> 10 & 3u, cl = v >> 12 & 127u;
    rev_to = rt && rl ? (int32_t)(rl * 258u) : 0;
    cho_to = cl ? (int32_t)(cl * 258u) : 0;
    if (rev_wet < 0)                              /* the first: at once */
        rev_wet = rev_to;
    if (cho_lvl < 0)
        cho_lvl = cho_to;
    rev_step = (rev_to > rev_wet ? rev_to - rev_wet : rev_wet - rev_to) / FX_RAMP + 1;
    cho_step = (cho_to > cho_lvl ? cho_to - cho_lvl : cho_lvl - cho_to) / FX_RAMP + 1;
    if (rt)
        EAS_SetParameter(eas, EAS_MODULE_REVERB, EAS_PARAM_REVERB_PRESET, (EAS_I32)(rt - 1u));
    EAS_SetParameter(eas, EAS_MODULE_REVERB, EAS_PARAM_REVERB_DRY, 0);
    EAS_SetParameter(eas, EAS_MODULE_REVERB, EAS_PARAM_REVERB_WET, rev_wet);
    EAS_SetParameter(eas, EAS_MODULE_CHORUS, EAS_PARAM_CHORUS_PRESET, (EAS_I32)ct);
    EAS_SetParameter(eas, EAS_MODULE_CHORUS, EAS_PARAM_CHORUS_DRY, 0);
    EAS_SetParameter(eas, EAS_MODULE_CHORUS, EAS_PARAM_CHORUS_LEVEL, cho_lvl);
    if (!rev_to && !rev_wet)
        eas->pVoiceMgr->reverbTail = 0;           /* off already: nothing to ring out */
    if (!cho_to && !cho_lvl)
        eas->pVoiceMgr->chorusTail = 0;
    for (int i = 0; i < MAX_VIRTUAL_SYNTHESIZERS; i++) {
        S_SYNTH *s = eas->pVoiceMgr->pSynth[i];
        if (!s)
            continue;
        s->reverbEnabled = (EAS_BOOL)(rev_to != 0);
        s->chorusEnabled = (EAS_BOOL)(cho_to != 0);
    }
}
static int32_t glide(int32_t v, int32_t to, int32_t step)
{
    return v < to ? (v + step > to ? to : v + step) : (v - step < to ? to : v - step);
}
static void fx_ramp(void)                         /* each EAS block */
{
    if (rev_wet >= 0 && rev_wet != rev_to) {
        rev_wet = glide(rev_wet, rev_to, rev_step);
        EAS_SetParameter(eas, EAS_MODULE_REVERB, EAS_PARAM_REVERB_WET, rev_wet);
        if (!rev_wet)
            eas->pVoiceMgr->reverbTail = 0;       /* off and silent: idle now */
    }
    if (cho_lvl >= 0 && cho_lvl != cho_to) {
        cho_lvl = glide(cho_lvl, cho_to, cho_step);
        EAS_SetParameter(eas, EAS_MODULE_CHORUS, EAS_PARAM_CHORUS_LEVEL, cho_lvl);
        if (!cho_lvl)
            eas->pVoiceMgr->chorusTail = 0;
    }
}

/* what gm_skip set aside: programs, controllers and bends, in order (a full one keeps the first); a GM reset
 * empties it and stays as its first entry */
#define HELD_N 64u
static uint32_t held[HELD_N];
static uint32_t held_n;

static void synth_write(uint32_t m, uint32_t at)
{
    EAS_U8 b[3] = {(EAS_U8)m, (EAS_U8)(m >> 8), (EAS_U8)(m >> 16)};
    uint32_t st = b[0] & 0xF0u;
    if (st == 0xC0u)
        gm_program[b[0] & 15u] = b[1];
    /* a note-on's start within the next block: the voices it starts read it (WT_StartVoice); EAS parses the
     * message at once, so it is cleared again straight after */
    eas->pVoiceMgr->startDelay = (EAS_U8)(st == 0x90u && b[2] ? (at < EAS_FRAMES ? at : EAS_FRAMES - 1) : 0);
    EAS_WriteMIDIStream(eas, stream, b, (st == 0xC0u || st == 0xD0u) ? 2 : 3);
    eas->pVoiceMgr->startDelay = 0;
}
/* GM-1: the GM defaults on the 16 channels, straight to the synth (gm_reset_all; 224 messages that never queue) */
static void gm_defaults(void)
{
    static const uint8_t cc[][2] = {
        {120, 0}, {121, 0},                       /* all sound off, reset all controllers (then program 0) */
        {7, 100}, {10, 64}, {11, 127}, {91, 40}, {93, 0},
        {101, 0}, {100, 0}, {6, 2}, {38, 0},      /* RPN 0 (pitch bend range) = 2 semitones */
        {101, 127}, {100, 127},                   /* RPN null */
    };
    for (uint32_t ch = 0; ch < GM_NCH; ch++)
        for (uint32_t i = 0; i < sizeof cc / sizeof cc[0]; i++) {
            synth_write(0xB0u | ch | (uint32_t)cc[i][0] << 8 | (uint32_t)cc[i][1] << 16, 0);
            if (i == 1)
                synth_write(0xC0u | ch, 0);
        }
}
static void play(uint32_t m)
{
    if (m == Q_RESET)
        gm_defaults();
    else
        synth_write(m, 0);
}
static void drain(void)
{
    for (uint32_t i = 0; i < held_n; i++)
        play(held[i]);
    held_n = 0;
    while (q_r != q_w) {
        uint32_t m = q[q_r % QN];
        BARRIER();
        q_r++;
        play(m);
    }
}

/* Gain staging. EAS mixes its voices in 32 bits, then hard-clips to 16 at its master volume, before our
 * gain: at its default 0 dB, six loud notes reached the rail (ten: hundreds of samples a chord). So EAS runs
 * 6 dB down (ten notes at velocity 127 peak near -3 dBFS there), and the 24-bit stage here makes the 6 dB up,
 * through a soft knee above -2.5 dBFS instead of a hard edge. (As in Ctl.) */
#define GM_EAS_VOLUME 94                          /* EAS volume: 100 = 0 dB, 1 dB a step */
#define FS24 8388607                              /* 24-bit full scale */
#define KNEE 6291456                              /* 0.75 of it */
static inline int32_t soft24(int32_t x)
{
    int32_t a = x < 0 ? -x : x;
    float d, y;
    if (a <= KNEE)
        return x;
    d = (float)(a - KNEE) * (1.f / (float)(FS24 - KNEE));
    y = (float)KNEE + (float)(FS24 - KNEE) * d / (1.f + d);   /* slope 1 at the knee, never past full scale */
    return x < 0 ? -(int32_t)y : (int32_t)y;
}

EAS_I32 eas_pool_peak(void);                       /* (eas_host_fm1.c) */
EAS_I32 eas_pool_size(void);
uint32_t gm_mem_used(void) { return (uint32_t)eas_pool_peak(); }
uint32_t gm_mem_size(void) { return (uint32_t)eas_pool_size(); }
int gm_init(void)
{
    if (EAS_Init(&eas) != EAS_SUCCESS || EAS_OpenMIDIStream(eas, &stream, NULL) != EAS_SUCCESS)
        return -1;
    /* GM-1: la banque d'appoint (bankmix.c, validee avant) a la place de Sonivox seule ; refusee : Sonivox seule */
    if (bankmix_lib() && EAS_SetSoundLibrary(eas, stream, (EAS_SNDLIB_HANDLE)bankmix_lib()) != EAS_SUCCESS)
        bankmix_off(BANKMIX_E_ENGINE);
    EAS_SetVolume(eas, NULL, GM_EAS_VOLUME);
    EAS_SetSynthPolyphony(eas, 0, GM_VOICES);     /* not the library's 64: ~2.5% CPU a voice */
    gm_poly = GM_VOICES;
    ready = 1;
    return 0;
}

/* 2x up: each EAS sample and the halfway point to the next (linear), one sample late */
static EAS_PCM pcm[EAS_FRAMES * 2];
static int32_t prev_l, prev_r;
void gm_render(int32_t *out, uint32_t n, uint32_t gain_q12)
{
    const int32_t g = (int32_t)gain_q12;          /* Q12 */
    float peak = gm_level * 0.97f;
    if (!ready) {
        for (uint32_t i = 0; i < 2 * n; i++)
            out[i] = 0;
        return;
    }
    {
        uint32_t f = fx_req;
        if (f != fx_done) {
            fx_done = f;
            fx_set(f);
        }
    }
    if (skipped) {                                /* a note-off may have been dropped meanwhile */
        skipped = 0;
        for (uint32_t ch = 0; ch < GM_NCH; ch++)
            synth_write(0xB0u | ch | 120u << 8, 0);   /* all sound off */
    }
    if (since_drop <= GUARD_BLOCKS)               /* the overload guard: renders since the last drop */
        since_drop++;
    if (calm < RECOVER_FRAMES)                    /* 2 s calm, then a voice back every 200 ms */
        calm += n;
    else if (gm_poly < GM_VOICES && (up += n) >= STEP_FRAMES) {
        up -= STEP_FRAMES;
        gm_poly++;
        EAS_SetSynthPolyphony(eas, 0, gm_poly);
    }
    drain();
    while (n >= 2) {
        uint32_t k = n / 2 > EAS_FRAMES ? EAS_FRAMES : n / 2, i;
        EAS_I32 got = 0;
        fx_ramp();
        EAS_Render(eas, pcm, (EAS_I32)k, &got);
        for (i = 0; i < k; i++) {
            int32_t l = (i < (uint32_t)got) ? pcm[2 * i] : 0, r = (i < (uint32_t)got) ? pcm[2 * i + 1] : 0;
            int32_t ml = (l + prev_l) >> 1, mr = (r + prev_r) >> 1;
            int32_t a = l < 0 ? -l : l;
            if ((float)a * (1.f / 16384.f) > peak)    /* after the 6 dB made up, MASTER full */
                peak = (float)a * (1.f / 16384.f);
            out[0] = soft24((ml * g) >> 3);       /* 16-bit, gain Q12, to 24-bit (<< 8 >> 12), +6 dB */
            out[1] = soft24((mr * g) >> 3);
            out[2] = soft24((l * g) >> 3);
            out[3] = soft24((r * g) >> 3);
            out += 4;
            prev_l = l;
            prev_r = r;
        }
        n -= 2 * k;
    }
    gm_level = peak;
    gm_voices = (uint8_t)(eas->pVoiceMgr ? eas->pVoiceMgr->activeVoices : 0);
}

void gm_overload(void)
{
    calm = 0;                                     /* (the recovery waits 2 s from now) */
    up = 0;
    if (since_drop <= GUARD_BLOCKS)               /* the voices just taken still fading: not counted */
        return;
    if (ready && gm_poly > GM_VOICES_MIN) {
        since_drop = 0;
        gm_poly = (uint8_t)(gm_poly - 4u < GM_VOICES_MIN ? GM_VOICES_MIN : gm_poly - 4u);
        EAS_SetSynthPolyphony(eas, 0, gm_poly);   /* the oldest voices are stolen */
    }
}

void gm_skip(int32_t *out, uint32_t n)
{
    for (uint32_t i = 0; i < 2 * n; i++)
        out[i] = 0;
    while (q_r != q_w) {                          /* the notes dropped; programs and controllers kept for */
        uint32_t m = q[q_r % QN], st = m & 0xF0u;     /* the next render (EAS untouched here) */
        BARRIER();
        q_r++;
        if (m == Q_RESET) {                       /* a GM reset: what came before it no longer matters */
            held_n = 0;
            held[held_n++] = m;
            for (uint32_t ch = 0; ch < GM_NCH; ch++)
                gm_program[ch] = 0;
            continue;
        }
        if ((st == 0xB0u || st == 0xC0u || st == 0xE0u) && held_n < HELD_N)
            held[held_n++] = m;
        if (st == 0xC0u)
            gm_program[m & 15u] = (uint8_t)((m >> 8) & 0x7Fu);   /* what the channel will play, known now */
    }
    skipped = 1;
    gm_level = 0;
    gm_voices = 0;
}
