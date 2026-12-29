/* Turns Doom's 320x200 picture into a full head-unit frame, with a legend of the controls beside it. */
#ifndef PANEL_H
#define PANEL_H
#include "controls.h"
#include "display.h"

#define TEXT_WHITE 0xFFFFFFFFu
#define TEXT_ORANGE 0xFFFF9A30u         /* the controls; what they do is white */

enum screen_mode { SCREEN_ORIGINAL, SCREEN_WIDE, SCREEN_FULL };     /* 4:3, 16:9, everything */

int panel_init(int width, int height, enum screen_mode mode);
/* Needs the WAD to be loaded, for its logo. */
void panel_game(struct frame out, const uint8_t *pixels, const uint32_t palette[256], enum context ctx,
                int pedals);
/* A full screen with all the controls. */
void panel_controls(struct frame out, int pedals, int no_signal);
void panel_message(struct frame out, const char *line1, const char *line2);

/* Text over the game's picture, for the next frame, in the smooth letters. The place is given in Doom's 320x200 and is the
 * top of the capitals; the size is a line's height there. */
enum text_side { TEXT_FROM, TEXT_UP_TO };       /* begins or ends at x */
void panel_text_clear(void);
void panel_text(enum text_side side, int x, int y, int size, uint32_t color, const char *s);
#endif
