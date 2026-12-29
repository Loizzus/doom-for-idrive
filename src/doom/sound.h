/* Doom's sound effects and music, mixed into one stream. The engine calls DG_sound_module and music_opl_module. */
#ifndef SOUND_H
#define SOUND_H
#include <stdint.h>
void sound_init(void);
void sound_render(int16_t *stereo, int frames);
#endif
