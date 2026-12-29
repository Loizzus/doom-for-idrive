/* The music driver (i_oplmusic.c) and the AdLib synthesiser (dbopl.c) are Chocolate Doom's. This is what they need in place
 * of SDL: a clock that counts samples, and a mixer. */
#include "sound.h"
#include "audio.h"
#include <pthread.h>
#include <stdio.h>
#include <string.h>

#include "dbopl.h"
#include "opl.h"
#include "opl_queue.h"

#include "doomtype.h"
#include "i_sound.h"
#include "m_misc.h"
#include "w_wad.h"
#include "z_zone.h"

#define VOICES 16

int use_libsamplerate;                  /* the engine's settings file names these */
float libsamplerate_scale;

/* ---- effects ---- */

struct voice { const uint8_t *data; uint32_t length, step; uint64_t at; int left, right; };     /* at, step: 16.16 */
static struct voice voices[VOICES];     /* data NULL: silent */
static pthread_mutex_t mix_lock;        /* voices, the chip and the queue */
static int prefix;

static boolean sfx_init(boolean use_prefix) { prefix = use_prefix; return true; }
static void sfx_nothing(void) {}

static int sfx_lump(sfxinfo_t *s)
{
    char name[9];
    if (s->link) s = s->link;
    M_snprintf(name, sizeof name, "%s%s", prefix ? "ds" : "", s->name);
    return W_CheckNumForName(name);
}

static void volume(struct voice *v, int vol, int sep)
{
    v->left = (254 - sep) * vol / 127;
    v->right = sep * vol / 127;
}

static void sfx_params(int channel, int vol, int sep)
{
    if (channel < 0 || channel >= VOICES) return;
    pthread_mutex_lock(&mix_lock);
    volume(&voices[channel], vol, sep);
    pthread_mutex_unlock(&mix_lock);
}

static void sfx_stop(int channel)
{
    if (channel < 0 || channel >= VOICES) return;
    pthread_mutex_lock(&mix_lock);
    voices[channel].data = NULL;
    pthread_mutex_unlock(&mix_lock);
}

static int sfx_start(sfxinfo_t *s, int channel, int vol, int sep)
{
    struct voice v = { 0 };
    if (channel < 0 || channel >= VOICES) return -1;
    sfx_stop(channel);
    if (s->lumpnum < 0 || !audio_playing()) return channel;        /* not later, all at once, when the speakers are ours */
    int size = W_LumpLength(s->lumpnum);
    const uint8_t *lump = W_CacheLumpNum(s->lumpnum, PU_STATIC);
    /* Format 3, rate, length, and the sound between two paddings of 16 bytes. */
    if (size < 48 || lump[0] != 3 || lump[1]) return channel;
    uint32_t rate = lump[2] | lump[3] << 8, length = lump[4] | lump[5] << 8 | lump[6] << 16 | (uint32_t)lump[7] << 24;
    if (length > (uint32_t)size - 8 || length <= 48 || rate < 2000 || rate > 48000) return channel;
    v.data = lump + 24;
    v.length = length - 32;
    v.step = (rate << 16) / AUDIO_RATE;
    volume(&v, vol, sep);
    pthread_mutex_lock(&mix_lock);
    voices[channel] = v;
    pthread_mutex_unlock(&mix_lock);
    return channel;
}

static boolean sfx_playing(int channel)
{
    if (channel < 0 || channel >= VOICES) return false;
    pthread_mutex_lock(&mix_lock);
    boolean r = voices[channel].data != NULL;
    pthread_mutex_unlock(&mix_lock);
    return r;
}

static void sfx_cache(sfxinfo_t *all, int count) { (void)all; (void)count; }

static snddevice_t sfx_devices[] = { SNDDEVICE_SB };
sound_module_t DG_sound_module = { sfx_devices, 1, sfx_init, sfx_nothing, sfx_lump, sfx_nothing, sfx_params, sfx_start,
                                   sfx_stop, sfx_playing, sfx_cache };

static void add_voice(struct voice *v, int32_t *mix, int frames)
{
    for (int i = 0; i < frames; ++i, v->at += v->step) {
        uint32_t n = (uint32_t)(v->at >> 16);
        if (n + 1 >= v->length) { v->data = NULL; return; }
        int a = v->data[n] - 128, b = v->data[n + 1] - 128;
        int s = a * 256 + (((b - a) * (int)(v->at & 0xFFFF)) >> 8);
        mix[2 * i] += s * v->left / 255;
        mix[2 * i + 1] += s * v->right / 255;
    }
}

/* ---- music: opl.h for the driver ---- */

static pthread_mutex_t callback_lock;   /* always taken before mix_lock */
static opl_callback_queue_t *queue;
static Chip chip;
static uint64_t samples;                /* of music so far; stands still while it is paused */
static int music_on, music_paused;

static uint64_t music_us(void) { return samples * 1000000 / AUDIO_RATE; }

void OPL_Lock(void) { pthread_mutex_lock(&callback_lock); }
void OPL_Unlock(void) { pthread_mutex_unlock(&callback_lock); }
void OPL_SetSampleRate(unsigned int rate) { (void)rate; }

void OPL_WriteRegister(int reg, int value)
{
    pthread_mutex_lock(&mix_lock);
    Chip__WriteReg(&chip, reg, value);
    pthread_mutex_unlock(&mix_lock);
}

void OPL_InitRegisters(void)
{
    static const int operators[] = { OPL_REGS_TREMOLO, OPL_REGS_ATTACK, OPL_REGS_SUSTAIN, OPL_REGS_WAVEFORM };
    for (int r = 0; r <= OPL_NUM_OPERATORS; ++r) {
        OPL_WriteRegister(OPL_REGS_LEVEL + r, 0x3F);
        for (int i = 0; i < 4; ++i) OPL_WriteRegister(operators[i] + r, 0);
    }
    for (int r = 0; r < OPL_NUM_VOICES; ++r) {
        OPL_WriteRegister(OPL_REGS_FREQ_1 + r, 0);
        OPL_WriteRegister(OPL_REGS_FREQ_2 + r, 0);
        OPL_WriteRegister(OPL_REGS_FEEDBACK + r, 0);
    }
    OPL_WriteRegister(OPL_REG_WAVEFORM_ENABLE, 0x20);
    OPL_WriteRegister(OPL_REG_FM_MODE, 0x40);
}

int OPL_Init(unsigned int port)
{
    (void)port;
    if (!queue && !(queue = OPL_Queue_Create())) return 0;
    DBOPL_InitTables();
    Chip__Chip(&chip);
    Chip__Setup(&chip, AUDIO_RATE);
    OPL_InitRegisters();
    pthread_mutex_lock(&mix_lock);
    music_on = 1;
    pthread_mutex_unlock(&mix_lock);
    return 1;
}

void OPL_Shutdown(void)
{
    pthread_mutex_lock(&mix_lock);
    music_on = 0;
    pthread_mutex_unlock(&mix_lock);
}

void OPL_SetCallback(uint64_t us, opl_callback_t callback, void *data)
{
    pthread_mutex_lock(&mix_lock);
    OPL_Queue_Push(queue, callback, data, music_us() + us);
    pthread_mutex_unlock(&mix_lock);
}

void OPL_ClearCallbacks(void)
{
    pthread_mutex_lock(&mix_lock);
    OPL_Queue_Clear(queue);
    pthread_mutex_unlock(&mix_lock);
}

void OPL_AdjustCallbacks(float factor)
{
    pthread_mutex_lock(&mix_lock);
    OPL_Queue_AdjustCallbacks(queue, music_us(), factor);
    pthread_mutex_unlock(&mix_lock);
}

void OPL_SetPaused(int paused)
{
    pthread_mutex_lock(&mix_lock);
    music_paused = paused;
    pthread_mutex_unlock(&mix_lock);
}

/* Plays every note that is due, then says how many samples there are until the next one. */
static int run_music(int frames)
{
    for (;;) {
        opl_callback_t callback = NULL;
        void *data;
        int64_t wait = frames;
        OPL_Lock();                     /* before looking: the song must not be taken away in between */
        pthread_mutex_lock(&mix_lock);
        if (music_on && !music_paused && !OPL_Queue_IsEmpty(queue)) {
            uint64_t due = (OPL_Queue_Peek(queue) * AUDIO_RATE + 999999) / 1000000;
            wait = (int64_t)(due - samples);
            if (wait <= 0 && !OPL_Queue_Pop(queue, &callback, &data)) callback = NULL;
        }
        pthread_mutex_unlock(&mix_lock);
        if (callback) callback(data);
        OPL_Unlock();
        if (!callback) return wait < 1 ? 1 : wait < frames ? (int)wait : frames;
    }
}

void sound_render(int16_t *out, int frames)
{
    static int32_t mix[AUDIO_FRAMES * 2];
    static Bit32s music[AUDIO_FRAMES];
    memset(mix, 0, sizeof mix);
    for (int done = 0; done < frames;) {
        int n = run_music(frames - done);
        pthread_mutex_lock(&mix_lock);
        if (music_on && !music_paused) {
            Chip__GenerateBlock2(&chip, n, music);
            samples += n;
            for (int i = 0; i < n; ++i) { mix[2 * (done + i)] += music[i]; mix[2 * (done + i) + 1] += music[i]; }
        }
        for (int i = 0; i < VOICES; ++i) if (voices[i].data) add_voice(&voices[i], mix + 2 * done, n);
        pthread_mutex_unlock(&mix_lock);
        done += n;
    }
    for (int i = 0; i < 2 * frames; ++i) out[i] = mix[i] > 32767 ? 32767 : mix[i] < -32768 ? -32768 : mix[i];
}

void sound_init(void)
{
    pthread_mutex_init(&mix_lock, NULL);
    pthread_mutex_init(&callback_lock, NULL);
}
