/* The controller and car logic on its own. */
#include "../src/doom/carbus.h"
#include "../src/doom/controls.h"
#include "doomkeys.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int failures;
#define CHECK(x) do { if (!(x)) { printf("FAILED %s:%d %s\n", __FILE__, __LINE__, #x); ++failures; } } while (0)

static struct controls c;
static int down[256], presses[256];

static void run(enum context ctx, uint32_t from, uint32_t to)     /* as the game does: until empty, each tic */
{
    struct key_event e;
    for (uint32_t t = from; t < to; t += 28)
        while (controls_key(&c, ctx, t, &e)) { CHECK(down[e.key] != e.pressed); down[e.key] = e.pressed; presses[e.key] += e.pressed; }
}
static void in(enum context ctx, enum input_kind k, int v, uint32_t t) { struct input_event e = { k, v }; controls_input(&c, ctx, e, t); }
static void reset(void) { controls_init(&c, 5, 0); memset(down, 0, sizeof down); memset(presses, 0, sizeof presses); }
static int turned(enum context ctx, int tics) { int sum = 0; while (tics--) sum += controls_turn(&c, ctx); return sum; }
static int any_down(void) { int n = 0; for (int i = 0; i < 256; ++i) n += down[i]; return n; }

static void knob_only(void)
{
    reset();
    in(CTX_GAME, IN_PUSH, 1, 1000); in(CTX_GAME, IN_PUSH, 0, 1005);     /* a tap shorter than a tic still counts */
    run(CTX_GAME, 1005, 1300);
    CHECK(presses[KEY_FIRE] == 1 && presses[KEY_USE] == 1 && !any_down());
    in(CTX_GAME, IN_UP, 1, 2000); run(CTX_GAME, 2000, 4000); CHECK(down[KEY_UPARROW]);
    in(CTX_GAME, IN_UP, 0, 4000); run(CTX_GAME, 4000, 4200); CHECK(!any_down());
    in(CTX_GAME, IN_RIGHT, 1, 5000); run(CTX_GAME, 5000, 5200); in(CTX_GAME, IN_RIGHT, 0, 5200); run(CTX_GAME, 5200, 5400);
    CHECK(presses[KEY_NEXT_WEAPON] == 1 && !presses[KEY_ESCAPE]);
    in(CTX_GAME, IN_OPTION, 1, 6000); in(CTX_GAME, IN_OPTION, 0, 6100); run(CTX_GAME, 6000, 7000);
    CHECK(presses[KEY_ESCAPE] == 1);
    in(CTX_MENU, IN_RIGHT, 0, 7000); run(CTX_MENU, 7000, 7200);
    CHECK(presses[KEY_NEXT_WEAPON] == 1 && presses[KEY_ESCAPE] == 1);
    in(CTX_GAME, IN_LEFT, 1, 8000); run(CTX_GAME, 8000, 8200); CHECK(!any_down());
    in(CTX_GAME, IN_ROTATE, 1, 9000);
    int slow = turned(CTX_GAME, 40);
    CHECK(slow * 8 * 360 / 65536 >= 4 && slow * 8 * 360 / 65536 <= 5);
    in(CTX_GAME, IN_ROTATE, -1, 9500); CHECK(turned(CTX_GAME, 40) == -slow);
    in(CTX_GAME, IN_ROTATE, 1, 9520); CHECK(turned(CTX_GAME, 40) == 3 * slow);
    in(CTX_GAME, IN_ROTATE, 100, 9530); in(CTX_GAME, IN_ROTATE, 100, 9540);
    for (int i = 0; i < 40; ++i) CHECK(abs(controls_turn(&c, CTX_GAME)) * 8 < 32768);   /* the engine's 16-bit angle step */
}

static void map_zoom(void)
{
    reset();
    c.map_open = 1;
    in(CTX_GAME, IN_ROTATE, 2, 1000); in(CTX_GAME, IN_ROTATE, -5, 1100); CHECK(c.zoom == -3 && turned(CTX_GAME, 10) == 0);
    in(CTX_GAME, IN_MEDIA, 1, 1200); in(CTX_GAME, IN_ROTATE, 1, 1300); CHECK(c.zoom == -3 && turned(CTX_GAME, 10) > 0);
    in(CTX_GAME, IN_MEDIA, 0, 1400); in(CTX_GAME, IN_RELEASE_ALL, 0, 1500); CHECK(!c.zoom);
    c.map_open = 0;
    in(CTX_GAME, IN_ROTATE, 1, 2000); CHECK(!c.zoom && turned(CTX_GAME, 10) > 0);
}

static struct link_car car = { LINK_MAGIC, 0, 0, 0, GEAR_PARK, 0, 0 };
static void drive(int pedal, int brake, int steer, uint32_t t) {
    car.pedal = pedal; car.brake = brake; car.steering = steer; controls_car(&c, CTX_GAME, &car, 1, t); run(CTX_GAME, t, t + 200);
}

static void with_pedals(void)
{
    reset();
    drive(0, 0, 150, 1000); CHECK(c.pedals && !any_down() && !turned(CTX_GAME, 5));    /* the wheel may start off centre */
    drive(20, 0, 150, 2000); CHECK(!down[KEY_UPARROW]);
    drive(50, 0, 150, 3000); CHECK(down[KEY_UPARROW] && !c.run);
    drive(100, 0, 150, 4000); CHECK(down[KEY_UPARROW] && c.run);
    drive(80, 0, 150, 5000); CHECK(c.run);
    drive(50, 0, 150, 6000); CHECK(down[KEY_UPARROW] && !c.run);
    drive(0, 1, 150, 7000); CHECK(!down[KEY_UPARROW] && down[KEY_DOWNARROW]);
    drive(0, 0, 200, 8000); CHECK(!any_down() && !turned(CTX_GAME, 5));
    drive(0, 0, 750, 9000); int right = turned(CTX_GAME, 10); CHECK(right > 0);
    drive(0, 0, 5000, 9500); CHECK(turned(CTX_GAME, 10) == 1600);
    drive(0, 0, -450, 9800); CHECK(turned(CTX_GAME, 10) == -right);
    CHECK(turned(CTX_MENU, 10) == 0);
    drive(0, 0, 150, 10000);
    in(CTX_GAME, IN_LEFT, 1, 11000); run(CTX_GAME, 11000, 11200); CHECK(down[KEY_STRAFE_L]); in(CTX_GAME, IN_LEFT, 0, 11200);
    in(CTX_GAME, IN_RIGHT, 1, 11300); run(CTX_GAME, 11300, 11500); CHECK(down[KEY_STRAFE_R] && !down[KEY_STRAFE_L]);
    in(CTX_GAME, IN_RIGHT, 0, 11500);
    in(CTX_GAME, IN_NAV, 1, 11600); in(CTX_GAME, IN_MEDIA, 1, 11600); in(CTX_GAME, IN_DOWN, 1, 11600);
    run(CTX_GAME, 11600, 11800); CHECK(down[KEY_USE] && down[KEY_RALT] && down[KEY_FIRE]);
    in(CTX_GAME, IN_NAV, 0, 11800); in(CTX_GAME, IN_MEDIA, 0, 11800); in(CTX_GAME, IN_DOWN, 0, 11800);
    run(CTX_GAME, 11800, 12000); CHECK(!any_down());
    presses[KEY_USE] = 0;
    in(CTX_GAME, IN_PUSH, 1, 12000); run(CTX_GAME, 12000, 12200); CHECK(down[KEY_FIRE] && !presses[KEY_USE]);
    in(CTX_GAME, IN_PUSH, 0, 12200);
    in(CTX_GAME, IN_UP, 1, 13000); run(CTX_GAME, 13000, 13100); in(CTX_GAME, IN_UP, 0, 13100); run(CTX_GAME, 13100, 13300);
    CHECK(presses[KEY_NEXT_WEAPON] == 1);
    in(CTX_GAME, IN_UP, 1, 14000); run(CTX_GAME, 14000, 15000); CHECK(presses[KEY_NEXT_WEAPON] == 2 && !presses[KEY_ESCAPE]);
    in(CTX_MENU, IN_UP, 0, 15000);
    /* A pedal held down must do nothing once the car is no longer parked, or while a menu is open. */
    drive(100, 0, 150, 16000); CHECK(down[KEY_UPARROW]);
    controls_car(&c, CTX_MENU, &car, 1, 16500); run(CTX_MENU, 16500, 16700); CHECK(!any_down() && !c.run);
    drive(100, 0, 900, 17000); CHECK(down[KEY_UPARROW]);
    controls_car(&c, CTX_GAME, &car, 0, 17500); run(CTX_GAME, 17500, 17700);
    CHECK(!any_down() && !c.pedals && !c.run && !turned(CTX_GAME, 5));
}

static void menus(void)
{
    reset();
    in(CTX_TITLE, IN_PUSH, 1, 100); run(CTX_TITLE, 100, 200); CHECK(presses[KEY_ESCAPE] == 1);
    in(CTX_MENU, IN_ROTATE, 3, 300); in(CTX_MENU, IN_UP, 1, 300); in(CTX_MENU, IN_PUSH, 1, 300); run(CTX_MENU, 300, 500);
    CHECK(presses[KEY_DOWNARROW] == 3 && presses[KEY_UPARROW] == 1 && presses[KEY_ENTER] == 1);
    in(CTX_QUESTION, IN_PUSH, 1, 600); in(CTX_QUESTION, IN_RIGHT, 1, 600); run(CTX_QUESTION, 600, 700);
    CHECK(presses['y'] == 1 && presses['n'] == 1);
    in(CTX_SAVE_NAME, IN_PUSH, 1, 800); run(CTX_SAVE_NAME, 800, 900); CHECK(presses['w'] == 1 && presses[KEY_ENTER] == 2);
    for (int i = 0; i < 100; ++i) in(CTX_MENU, IN_ROTATE, 50, 1000);
    run(CTX_MENU, 1000, 1200); CHECK(!any_down());      /* a flood must not leave a key down */
    in(CTX_MENU, IN_LEFT, 1, 1300); run(CTX_MENU, 1300, 1400); CHECK(presses[KEY_ESCAPE] == 1);
}

static struct carbus b;
static struct input_event ev[CARBUS_EVENTS];
static int msg(int fblock, int inst, int fkt, int op, const char *hex)
{
    uint8_t d[16]; size_t n = 0; unsigned v;
    for (; sscanf(hex + 2 * n, "%2x", &v) == 1; ++n) d[n] = v;
    uint8_t *exact = malloc(n ? n : 1);
    memcpy(exact, d, n);
    int k = carbus_message(&b, fblock, inst, fkt, op, exact, n, ev);
    free(exact);
    return k;
}

static void bus(void)
{
    carbus_init(&b);
    CHECK(msg(0xE5, 3, 0xC46, 0xC, "01fffe0000000000ff") == 0);
    CHECK(msg(0xE5, 3, 0xC46, 0xC, "0200010000000000ff") == 1 && ev[0].kind == IN_ROTATE && ev[0].value == 3);
    CHECK(msg(0xE5, 3, 0xC46, 0xC, "0300000100000000ff") == 2 && ev[0].value == -1 && ev[1].kind == IN_PUSH && ev[1].value == 1);
    CHECK(msg(0xE5, 3, 0xC46, 0xC, "0400000004000000ff") == 2 && ev[0].kind == IN_RIGHT && ev[1].kind == IN_PUSH && !ev[1].value);
    CHECK(msg(0xE5, 3, 0xC46, 0xC, "050000000a000000ff") == 2 && ev[0].kind == IN_RIGHT && !ev[0].value && ev[1].kind == IN_LEFT);
    CHECK(msg(0xE5, 3, 0xC46, 0xC, "0600000000000000ff") == 1);
    CHECK(msg(0xE5, 3, 0xC47, 0xC, "00000000010000") == 1 && ev[0].kind == IN_MEDIA && ev[0].value == 1);
    CHECK(msg(0xE5, 3, 0xC4F, 0xC, "0000000001000007") == 0);          /* the same press, reported a second time */
    CHECK(msg(0xE5, 3, 0xC47, 0xC, "00000000000100") == 2 && ev[0].kind == IN_MEDIA && !ev[0].value && ev[1].kind == IN_NAV);
    CHECK(msg(0xE5, 3, 0xC47, 0xC, "00000000000000") == 1);
    CHECK(msg(0xE5, 3, 0xC47, 0xC, "00010000000000") == 1 && ev[0].kind == IN_LEAVE);
    msg(0xE5, 3, 0xC47, 0xC, "00000000000000");
    CHECK(msg(0xE5, 3, 0xC47, 0xC, "00000100000000") == 1 && ev[0].kind == IN_OPTION);
    CHECK(msg(0xE5, 1, 0xC20, 0xC, "011d0b01000001") == 1 && ev[0].kind == IN_OPTION && msg(0xE5, 1, 0xC20, 0xC, "011d0c00000001") == 1);  /* MENU */
    CHECK(msg(0xE5, 1, 0xC20, 0xC, "011d0b01000002") == 1 && ev[0].kind == IN_LEAVE && msg(0xE5, 1, 0xC20, 0xC, "011d0c00000002") == 1);   /* BACK */
    CHECK(msg(0xE5, 3, 0xC47, 0xC, "00000100000000") + 1 && msg(0xE5, 3, 0xC47, 0xC, "ffffffffffffff") == 6 && msg(0xE5, 3, 0xC47, 0xC, "00000000000000") == 7);
    CHECK(msg(0xE5, 1, 0xC10, 0xC, "011d0500101e00") == 0 && msg(0xE5, 1, 0xC10, 0xC, "011d0600121e00") == 1 && ev[0].value == 2);
    CHECK(msg(0xE5, 1, 0xC20, 0xC, "011d0701081d00") == 1 && ev[0].kind == IN_LEFT && msg(0xE5, 1, 0xC20, 0xC, "011d0800001d00") == 1);
    CHECK(msg(0xE5, 1, 0xC20, 0xC, "011d0901001e01") == 1 && ev[0].kind == IN_PUSH && msg(0xE5, 1, 0xC20, 0xC, "011d0a00001e01") == 1);
    CHECK(msg(0xE5, 1, 0xC20, 0xC, "011d0b01000020") == 1 && ev[0].kind == IN_NAV && msg(0xE5, 1, 0xC20, 0xC, "011d0c02000020") == 0);
    CHECK(msg(0xE5, 1, 0xC20, 0xC, "011d0d00000020") == 1 && ev[0].kind == IN_NAV && !ev[0].value);
    CHECK(msg(0xE5, 3, 0xC46, 2, "0600050000000000") == 0 && msg(0xE5, 3, 0xC46, 0xC, "06") == 0 && msg(0xE5, 3, 0xC46, 0xC, "") == 0);
    msg(5, 0, 0x621, 0xC, "0280"); CHECK(b.moving);
    msg(5, 0, 0x621, 0xC, "ffff"); CHECK(b.moving);
    msg(5, 0, 0x621, 0xC, "0000"); CHECK(!b.moving);
    msg(5, 0, 0x626, 0xC, "01"); CHECK(b.moving);
    msg(5, 0, 0x228, 0xC, "03"); CHECK(!b.moving && b.gear == GEAR_PARK);
    msg(5, 0, 0x228, 0xC, "02"); CHECK(b.gear == GEAR_REVERSE);
}

int main(void)
{
    knob_only(); map_zoom(); with_pedals(); menus(); bus();
    puts(failures ? "FAILED" : "ok   controls and car messages");
    return failures != 0;
}
