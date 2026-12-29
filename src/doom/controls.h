/* iDrive controller, steering wheel and pedals -> Doom. No I/O and no Doom headers here, so it is tested on the PC
 * (tests/test_logic.c). */
#ifndef CONTROLS_H
#define CONTROLS_H
#include "../common/link.h"
#include <stdint.h>

/* IN_OPTION: MENU or OPTION, for Doom's menu. IN_LEAVE: BACK or COM. iDrive handles it, which leaves Doom. */
enum input_kind { IN_ROTATE, IN_PUSH, IN_UP, IN_DOWN, IN_LEFT, IN_RIGHT, IN_NAV, IN_MEDIA, IN_OPTION, IN_MAP, IN_LEAVE, IN_RELEASE_ALL };
struct input_event { enum input_kind kind; int value; /* detents (+ clockwise), or 1 down / 0 up */ };

/* What Doom is showing, which decides what the controller means. */
enum context { CTX_GAME, CTX_DEAD, CTX_TITLE, CTX_MENU, CTX_SLIDER, CTX_ADJUST, CTX_QUESTION, CTX_SAVE_NAME, CTX_MAP };
/* CTX_SLIDER: a menu, on a line with a slider. CTX_ADJUST: the same after a push, until the next one: the knob moves it.
 * CTX_MAP: only for the legend. To the controller the map is CTX_GAME with map_open. */

struct key_event { unsigned char key; int pressed; };

enum { HELD_FORWARD, HELD_BACK, HELD_FIRE, HELD_USE, HELD_LEFT, HELD_RIGHT, HELD_STRAFE, HELD_COUNT };
struct held { int wanted, down; uint32_t since; };

struct controls {
    int turn_per_detent;            /* Doom mouse units */
    int invert;
    uint32_t last_rotate;
    int turn;                       /* turning not yet handed to the game */
    int pedals;                     /* the car reports its pedals and is parked: they walk, tilting strafes */
    int run;                        /* accelerator to the floor */
    int walking, steer, centre;     /* centre: where the steering wheel was when Doom started */
    struct held held[HELD_COUNT];
    int map_open;                   /* set by the caller: the knob zooms the map instead of turning the player */
    int zoom;                       /* clicks not yet handed to the map */
    int adjusting;                  /* a push has taken hold of a slider */
    struct key_event queue[64];
    unsigned head, count;
};

#define KEY_NEXT_WEAPON ']'

void controls_init(struct controls *c, int degrees_per_detent, int invert);
void controls_input(struct controls *c, enum context ctx, struct input_event e, uint32_t now_ms);
/* The pedals and the steering wheel, as last reported. Ignored unless the car is parked. */
void controls_car(struct controls *c, enum context ctx, const struct link_car *car, int parked, uint32_t now_ms);
/* Next key change for the game; 0 when there is none now. */
int controls_key(struct controls *c, enum context ctx, uint32_t now_ms, struct key_event *out);
/* Turning for one game tic, in Doom mouse units (+ is right). */
int controls_turn(struct controls *c, enum context ctx);
void controls_release(struct controls *c);
#endif
