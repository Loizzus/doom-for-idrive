#include "controls.h"
#include "doomkeys.h"
#include <string.h>

/* Doom samples keys once a tic (28 ms): a shorter tap would never be seen, so a key stays down this long. */
#define MIN_HOLD_MS 70
#define MAX_TURN 6000               /* about a full turn waiting; half of it still fits the engine's 16-bit angle step */

/* The accelerator walks from here, with a little slack so a resting foot does not flicker. */
#define WALK_ON 25
#define WALK_OFF 18
#define RUN_ON 85
#define RUN_OFF 75

/* Steering wheel, tenths of a degree away from where it was at the start: ignored up to DEAD, fastest from FULL on. */
#define STEER_DEAD 80
#define STEER_FULL 1200
#define STEER_MAX 160               /* mouse units a tic: as fast as Doom's own turn key */

static const unsigned char held_key[HELD_COUNT] = {
    KEY_UPARROW, KEY_DOWNARROW, KEY_FIRE, KEY_USE, KEY_STRAFE_L, KEY_STRAFE_R, KEY_RALT
};

void controls_init(struct controls *c, int degrees, int invert)
{
    memset(c, 0, sizeof *c);
    /* G_BuildTiccmd turns 8 angle units per mouse unit; a full circle is 65536. */
    c->turn_per_detent = degrees * 65536 / 360 / 8;
    c->invert = invert;
    c->steer = c->centre = UNKNOWN;
}

static void put(struct controls *c, unsigned char key, int pressed)
{
    const unsigned size = sizeof c->queue / sizeof c->queue[0];
    if (c->count == size) return;
    struct key_event *e = &c->queue[(c->head + c->count++) % size];
    e->key = key;
    e->pressed = pressed;
}

static void tap(struct controls *c, unsigned char key)
{
    /* Room for both halves, or neither: a key must never be left down. */
    if (c->count + 2 > sizeof c->queue / sizeof c->queue[0]) return;
    put(c, key, 1);
    put(c, key, 0);
}

static void hold(struct controls *c, int which, int down, uint32_t now)
{
    struct held *h = &c->held[which];
    if (down && !h->wanted) h->since = now;
    h->wanted = down;
    if (down && !h->down) { h->down = 1; put(c, held_key[which], 1); }
}

void controls_release(struct controls *c)
{
    for (int i = 0; i < HELD_COUNT; ++i) c->held[i].wanted = 0;
    c->zoom = c->turn = c->run = c->walking = 0;
}

void controls_car(struct controls *c, enum context ctx, const struct link_car *car, int parked, uint32_t now)
{
    int pedals = parked && car->pedal != UNKNOWN;
    if (pedals != c->pedals) {              /* tilting means something else now */
        controls_release(c);
        c->pedals = pedals;
    }
    c->steer = parked ? car->steering : UNKNOWN;
    if (c->steer != UNKNOWN && c->centre == UNKNOWN) c->centre = c->steer;
    if (!pedals) return;
    int pedal = ctx == CTX_GAME ? car->pedal : 0;
    c->walking = pedal >= (c->walking ? WALK_OFF : WALK_ON);
    c->run = pedal >= (c->run ? RUN_OFF : RUN_ON);
    hold(c, HELD_FORWARD, c->walking, now);
    hold(c, HELD_BACK, ctx == CTX_GAME && car->brake == 1, now);
}

/* A slow click is a fine correction; spinning the knob turns further per click. */
static void rotate(struct controls *c, int detents, uint32_t now)
{
    uint32_t gap = (now - c->last_rotate) / (detents < 0 ? -detents : detents ? detents : 1);
    int faster = gap < 40 ? 3 : gap < 100 ? 2 : 1;
    c->last_rotate = now;
    c->turn += (c->invert ? -detents : detents) * faster * c->turn_per_detent;
    if (c->turn > MAX_TURN) c->turn = MAX_TURN;
    if (c->turn < -MAX_TURN) c->turn = -MAX_TURN;
}

static void game_input(struct controls *c, struct input_event e, uint32_t now)
{
    switch (e.kind) {
    case IN_ROTATE:
        if (c->map_open && !c->held[HELD_STRAFE].wanted) c->zoom += e.value;
        else rotate(c, e.value, now);
        break;
    case IN_NAV: hold(c, HELD_USE, e.value, now); break;
    case IN_MEDIA: hold(c, HELD_STRAFE, e.value, now); break;
    case IN_MAP: if (e.value) tap(c, KEY_TAB); break;
    case IN_PUSH:
        hold(c, HELD_FIRE, e.value, now);
        if (!c->pedals) hold(c, HELD_USE, e.value, now);
        break;
    /* With pedals the tilts are free to strafe; without them they have to walk. */
    case IN_UP: if (!c->pedals) hold(c, HELD_FORWARD, e.value, now); else if (e.value) tap(c, KEY_NEXT_WEAPON); break;
    case IN_DOWN: hold(c, c->pedals ? HELD_FIRE : HELD_BACK, e.value, now); break;
    case IN_LEFT: if (c->pedals) hold(c, HELD_LEFT, e.value, now); break;
    case IN_RIGHT: if (c->pedals) hold(c, HELD_RIGHT, e.value, now); else if (e.value) tap(c, KEY_NEXT_WEAPON); break;
    default: break;
    }
}

void controls_input(struct controls *c, enum context ctx, struct input_event e, uint32_t now)
{
    if (e.kind == IN_RELEASE_ALL) { controls_release(c); return; }
    if (e.kind == IN_LEAVE) return;
    if (ctx != CTX_SLIDER && ctx != CTX_ADJUST) c->adjusting = 0;
    if (e.kind == IN_OPTION) {              /* Doom's menu, and back to the game */
        if (!e.value) return;
        controls_release(c);
        c->adjusting = 0;
        tap(c, ctx == CTX_QUESTION ? 'n' : KEY_ESCAPE);
        return;
    }
    if (ctx == CTX_GAME) { game_input(c, e, now); return; }
    if (ctx == CTX_DEAD && e.kind == IN_PUSH) { hold(c, HELD_USE, e.value, now); return; }      /* starts the level again */
    if (e.kind != IN_ROTATE && !e.value) {
        /* Let go of whatever was held when the menu opened. The pedals look after themselves. */
        for (int i = 0; i < HELD_COUNT; ++i) c->held[i].wanted = 0;
        return;
    }
    if (e.kind == IN_NAV && ctx == CTX_DEAD) { hold(c, HELD_USE, 1, now); return; }
    if (e.kind == IN_NAV || e.kind == IN_MEDIA || e.kind == IN_MAP || ctx == CTX_DEAD) return;
    if (e.kind == IN_LEFT) {
        if (!c->pedals) return;         /* leaves Doom */
        e.kind = IN_RIGHT;
    }
    if (ctx == CTX_TITLE) {
        if (e.kind != IN_ROTATE) tap(c, KEY_ESCAPE);    /* any press opens the menu */
    } else if (ctx == CTX_QUESTION) {
        if (e.kind == IN_PUSH) tap(c, 'y');
        else if (e.kind == IN_RIGHT) tap(c, 'n');
    } else if (ctx == CTX_SAVE_NAME) {
        if (e.kind == IN_PUSH) { tap(c, 'b'); tap(c, 'm'); tap(c, 'w'); tap(c, KEY_ENTER); }
        else if (e.kind == IN_RIGHT) tap(c, KEY_ESCAPE);
    } else {
        int steps = 0, up = KEY_UPARROW, down = KEY_DOWNARROW;
        if (ctx == CTX_ADJUST) {
            up = KEY_LEFTARROW;
            down = KEY_RIGHTARROW;
            if (e.kind == IN_PUSH || e.kind == IN_RIGHT) { c->adjusting = 0; return; }
        } else if (ctx == CTX_SLIDER && e.kind == IN_PUSH) { c->adjusting = 1; return; }
        if (e.kind == IN_ROTATE) steps = e.value;
        else if (e.kind == IN_UP) steps = -1;
        else if (e.kind == IN_DOWN) steps = 1;
        else if (e.kind == IN_PUSH) tap(c, KEY_ENTER);
        else if (e.kind == IN_RIGHT) tap(c, KEY_ESCAPE);
        if (steps > 8) steps = 8;
        if (steps < -8) steps = -8;
        for (; steps > 0; --steps) tap(c, down);
        for (; steps < 0; ++steps) tap(c, up);
    }
}

int controls_key(struct controls *c, enum context ctx, uint32_t now, struct key_event *out)
{
    for (int i = 0; i < HELD_COUNT; ++i) {
        struct held *h = &c->held[i];
        if (h->down && !h->wanted && now - h->since >= MIN_HOLD_MS) { h->down = 0; put(c, held_key[i], 0); }
    }
    if (!c->count) return 0;
    *out = c->queue[c->head];
    c->head = (c->head + 1) % (sizeof c->queue / sizeof c->queue[0]);
    --c->count;
    return 1;
}

int controls_turn(struct controls *c, enum context ctx)
{
    if (ctx != CTX_GAME) { c->turn = 0; return 0; }
    /* Half of what is left each tic: quick to answer, and it glides instead of jumping. */
    int step = c->turn / 2;
    if (!step) step = c->turn;
    c->turn -= step;
    if (c->steer != UNKNOWN) {
        int off = c->steer - c->centre, size = off < 0 ? -off : off;
        if (size > STEER_FULL) size = STEER_FULL;
        if (size > STEER_DEAD) {
            int rate = (size - STEER_DEAD) * STEER_MAX / (STEER_FULL - STEER_DEAD);
            step += off < 0 ? -rate : rate;
        }
    }
    return step;
}
