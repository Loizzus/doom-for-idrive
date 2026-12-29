/* Doom on a BMW NBT Evo head unit: ties the engine (doomgeneric) to the display, the iDrive controller and the car. */
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "../common/link.h"
#include "audio.h"
#include "automap.h"
#include "carbus.h"
#include "cheats.h"
#include "controls.h"
#include "display.h"
#include "doom_menu.h"
#include "most.h"
#include "panel.h"
#include "sound.h"
#include "unpack.h"

#include "d_event.h"
#include "d_main.h"
#include "doomgeneric.h"
#include "doomstat.h"
#include "g_game.h"
#include "i_system.h"
#include "i_video.h"
#include "m_config.h"
#include "m_controls.h"

#ifndef LOG_FILE
#define LOG_FILE "/dev/shmem/nbt-doom.log"
#endif
#define AUTOSAVE "7"                    /* the menu shows slots 0 to 5, and the engine has three bits for the slot */
#define AUTOSAVE_SLOT 7
#define AUTOSAVE_FILE "./.savegame/doomsav" AUTOSAVE ".dsg"
#define AUTOSAVE_DELAY_TICS (2 * TICRATE)

enum { EXIT_FAILED = 1, EXIT_NO_WAD = 3, EXIT_NO_DISPLAY = 4 };     /* the menu page explains these */

/* Not declared in any engine header. */
extern boolean messageNeedsInput, sendsave;
extern int messageToPrint, saveStringEnter, vanilla_savegame_limit, key_nextweapon, joybspeed, show_endoom;

extern int sfxVolume, musicVolume, mouseSensitivity, showMessages, screenblocks;

/* ---- settings: doom.conf next to the program ---- */

enum { SOUND_OFF, SOUND_EFFECTS, SOUND_ALL };
static struct { char wad[64]; int degrees, invert, run, sound, show_controls; enum screen_mode screen; } conf =
    { "", 5, 0, 1, SOUND_ALL, 1, SCREEN_ORIGINAL };

/* A person may have written anything into the file. */
static int yes(const char *value, int otherwise)
{
    static const char *const words[] = { "0", "off", "no", "false", "1", "on", "yes", "true" };
    for (int i = 0; i < 8; ++i) if (!strcasecmp(value, words[i])) return i > 3;
    return otherwise;
}

static void read_conf(const char *home)
{
    char path[512], line[400];
    snprintf(path, sizeof path, "%s/doom.conf", home);
    FILE *f = fopen(path, "r");
    if (!f) return;
    while (fgets(line, sizeof line, f)) {
        char *value = strchr(line, '=');
        for (int c = 0; !strchr(line, '\n') && c != '\n' && c != EOF;) c = fgetc(f);     /* the rest of a line too long */
        line[strcspn(line, "\r\n")] = 0;
        if (line[0] == '#' || !value) continue;
        *value++ = 0;
        if (!strcmp(line, "WAD") && strlen(value) < sizeof conf.wad && !strchr(value, '/')) strcpy(conf.wad, value);
        else if (!strcmp(line, "TURN_DEGREES") && atoi(value) >= 1 && atoi(value) <= 45) conf.degrees = atoi(value);
        else if (!strcmp(line, "INVERT_TURN")) conf.invert = yes(value, conf.invert);
        else if (!strcmp(line, "ALWAYS_RUN")) conf.run = yes(value, conf.run);
        else if (!strcmp(line, "SHOW_CONTROLS")) conf.show_controls = yes(value, conf.show_controls);
        else if (!strcmp(line, "SOUND"))
            conf.sound = !strcmp(value, "off") ? SOUND_OFF : !strcmp(value, "effects") ? SOUND_EFFECTS : SOUND_ALL;
        else if (!strcmp(line, "SCREEN"))
            conf.screen = !strcmp(value, "wide") ? SCREEN_WIDE : !strcmp(value, "full") ? SCREEN_FULL : SCREEN_ORIGINAL;
        else fprintf(stderr, "doom.conf: ignored %s=%s\n", line, value);
    }
    fclose(f);
}

/* A WAD of the player's own is in home. The store's package has Freedoom beside the program. */
static int find_wad(const char *home, const char *program, char *path, size_t size)
{
    const char *const folders[] = { home, program };
    static const char *const known[] = { "doom2.wad", "doom.wad", "tnt.wad", "plutonia.wad", "doom1.wad", "freedoom2.wad", "freedoom1.wad" };
    if (conf.wad[0]) {
        snprintf(path, size, "%s/%s", home, conf.wad);
        if (!access(path, R_OK)) return 0;
        fprintf(stderr, "no %s, looking for another WAD\n", path);
    }
    for (unsigned i = 0; i < 2 * sizeof known / sizeof known[0]; ++i) {
        snprintf(path, size, "%s/%s", folders[i % 2], known[i / 2]);
        if (!access(path, R_OK)) return 0;
    }
    return -1;
}

/* ---- what the player changes in Doom's own options, kept for next time (the engine does not) ---- */

static const struct option { const char *name; int *value, least, most; } options[] = {
    { "sfx_volume", &sfxVolume, 0, 15 }, { "music_volume", &musicVolume, 0, 15 }, { "turn_speed", &mouseSensitivity, 0, 9 },
    { "show_messages", &showMessages, 0, 1 }, { "screen_size", &screenblocks, 3, 11 } };
enum { OPTIONS = sizeof options / sizeof options[0] };
static char options_file[430];
static int kept[OPTIONS];

static void load_options(const char *home)
{
    char name[32];
    int value;
    snprintf(options_file, sizeof options_file, "%s/data/options", home);
    FILE *f = fopen(options_file, "r");
    while (f && fscanf(f, "%31s %d", name, &value) == 2)
        for (int i = 0; i < OPTIONS; ++i)
            if (!strcmp(name, options[i].name) && value >= options[i].least && value <= options[i].most) *options[i].value = value;
    if (f) fclose(f);
    for (int i = 0; i < OPTIONS; ++i) kept[i] = *options[i].value;
}

static void keep_options(void)
{
    int changed = 0;
    for (int i = 0; i < OPTIONS; ++i) { changed |= kept[i] != *options[i].value; kept[i] = *options[i].value; }
    if (!changed) return;
    FILE *f = fopen(options_file, "w");
    for (int i = 0; f && i < OPTIONS; ++i) fprintf(f, "%s %d\n", options[i].name, kept[i]);
    if (!f || fclose(f)) fprintf(stderr, "cannot keep the options\n");
}

/* ---- the car: messages arrive on the MOST thread, the game reads them on its own ---- */

static pthread_mutex_t lock;
static struct carbus bus;
static struct input_event inputs[64];
static uint32_t input_at[64];           /* when each came: the game may be busy for a moment, saving for example */
static unsigned input_count;
static volatile sig_atomic_t stop;
static struct controls controls;
static struct link_car car = { 0, UNKNOWN, UNKNOWN, UNKNOWN, UNKNOWN, UNKNOWN, UNKNOWN };
static int car_file = -1, keys_file = -1;
static const char *volatile blocked;    /* why the game must wait, or NULL */
static int reversing;

static uint32_t now_ms(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (uint32_t)t.tv_sec * 1000u + (uint32_t)(t.tv_nsec / 1000000);
}

static void add_input(struct input_event e)
{
    if (input_count < sizeof inputs / sizeof inputs[0]) { input_at[input_count] = now_ms(); inputs[input_count++] = e; }
    else inputs[input_count - 1].kind = IN_RELEASE_ALL;     /* events were lost: let go of everything */
}

static void write_keys(uint32_t at)
{
    struct link_keys k = { LINK_MAGIC, at };
    if (keys_file < 0) return;
    lseek(keys_file, 0, SEEK_SET);
    if (write(keys_file, &k, sizeof k) != sizeof k) fprintf(stderr, "cannot reach the menu page\n");
}

/* iDrive acts on these buttons as well and leaves Doom's page. The menu page goes straight back when it sees here that the
 * press was meant for the game, and ends Doom when it was not. */
static void tell_menu_page(enum input_kind kind)
{
    if (kind == IN_NAV || kind == IN_MEDIA || kind == IN_OPTION || kind == IN_MAP || (kind == IN_LEFT && controls.pedals)) write_keys(blocked ? 0 : now_ms() | 1);
    else if (kind == IN_LEAVE || kind == IN_LEFT) {
        write_keys(0);
        if (keys_file < 0) stop = 1;    /* started from a shell: no menu page will end the game */
    }
}

/* iDrive may answer a change of the sound source with a screen of its own. That is no reason to end the game either. */
static void on_sound_switch(void) { if (!stop && !blocked) write_keys(now_ms() | 1); }

static void on_message(uint8_t fblock, uint8_t inst, uint16_t fkt, uint8_t op, const uint8_t *d, size_t n)
{
    struct input_event e[CARBUS_EVENTS];
    pthread_mutex_lock(&lock);
    int count = carbus_message(&bus, fblock, inst, fkt, op, d, n, e);
    for (int i = 0; i < count; ++i) add_input(e[i]);
    pthread_mutex_unlock(&lock);
    for (int i = 0; i < count; ++i) {
        if (!e[i].value) continue;
        if (e[i].kind >= IN_NAV) {      /* only buttons: together with the page's log this shows who left whom */
            static const char *const names[] = { "NAV", "MEDIA", "MENU or OPTION", "MAP", "BACK or COM" };
            fprintf(stderr, "%u button: %s (%x)\n", now_ms(), names[e[i].kind - IN_NAV], bus.keys);
        }
        tell_menu_page(e[i].kind);
    }
}

static void on_link(int up)
{
    struct input_event release = { IN_RELEASE_ALL, 0 };
    pthread_mutex_lock(&lock);
    if (!up) { bus.push = bus.tilt = bus.keys = 0; bus.pos_new = bus.pos_old = -1; }
    add_input(release);
    pthread_mutex_unlock(&lock);
}

/* The menu page passes on what iDrive knows of the pedals, the steering wheel, the gear and the speed. */
static void read_car(void)
{
    struct link_car now;
    if (car_file < 0) return;
    lseek(car_file, 0, SEEK_SET);
    if (read(car_file, &now, sizeof now) == sizeof now && now.magic == LINK_MAGIC) car = now;
}

static int gear(void)
{
    if (car.gear != UNKNOWN) return car.gear;
    pthread_mutex_lock(&lock);
    int g = bus.gear;
    pthread_mutex_unlock(&lock);
    return g;
}

/* Only then may the pedals play. The parking brake alone is not enough: in D the car lets go of it when you accelerate. */
static int parked(void)
{
    int g = gear();
    return !blocked && (g == GEAR_PARK || (g == GEAR_NEUTRAL && car.parking_brake == 1));
}

/* Doom is for a parked car. Without any report (a car on a bench, or the page has just opened) it may start. */
static void check_car(void)
{
    static const char *last = "";
    read_car();
    pthread_mutex_lock(&lock);
    int moving = bus.moving;
    pthread_mutex_unlock(&lock);
    int g = gear();
    const char *why = NULL;
    if (moving || (car.speed != UNKNOWN && car.speed > 3)) why = "Paused while the car is moving";
    else if (g != UNKNOWN && g != GEAR_PARK && g != GEAR_NEUTRAL) why = "Shift to P to play";
    if (strcmp(why ? why : "", last)) fprintf(stderr, "car: %s\n", why ? why : "parked");
    last = why ? why : "";
    blocked = why;
    audio_want(!why);
    if (g == GEAR_REVERSE) reversing = 1;
}

static void on_signal(int sig) { (void)sig; stop = 1; }

/* ---- what the engine asks for ---- */

static uint32_t paused_ms;              /* time the game must not notice */
static int shown = 1, display_broken;

uint32_t DG_GetTicksMs(void) { return now_ms() - paused_ms; }
void DG_SleepMs(uint32_t ms) { usleep(ms * 1000); }
void DG_SetWindowTitle(const char *title) { fprintf(stderr, "game: %s\n", title); }

static enum context context(void)
{
    if (messageToPrint) return messageNeedsInput ? CTX_QUESTION : CTX_MENU;
    if (saveStringEnter) return CTX_SAVE_NAME;
    if (menuactive) return currentMenu->items[itemOn].status != 2 ? CTX_MENU : controls.adjusting ? CTX_ADJUST : CTX_SLIDER;
    if (gamestate == GS_DEMOSCREEN || demoplayback) return CTX_TITLE;
    if (gamestate == GS_LEVEL && players[consoleplayer].playerstate == PST_DEAD) return CTX_DEAD;
    return CTX_GAME;
}

static void hide(void)
{
    audio_end();
    if (shown) display_close();
    shown = 0;
}

static void take_inputs(int use)
{
    struct input_event batch[sizeof inputs / sizeof inputs[0]];
    uint32_t at[sizeof input_at / sizeof input_at[0]];
    pthread_mutex_lock(&lock);
    unsigned count = input_count;
    memcpy(batch, inputs, count * sizeof batch[0]);
    memcpy(at, input_at, count * sizeof at[0]);
    input_count = 0;
    pthread_mutex_unlock(&lock);
    for (unsigned i = 0; use && i < count; ++i) controls_input(&controls, context(), batch[i], at[i]);
}

int DG_GetKey(int *pressed, unsigned char *key)
{
    struct key_event e;
    controls.map_open = automapactive;
    take_inputs(1);
    automap_zoom(controls.zoom);
    controls.zoom = 0;
    check_car();
    controls_car(&controls, context(), &car, parked(), now_ms());
    joybspeed = (controls.pedals ? controls.run : conf.run) ? 29 : 2;     /* 29: vanilla's "always run" setting */
    if (controls_key(&controls, context(), now_ms(), &e)) { *pressed = e.pressed; *key = e.key; return 1; }
    int turn = controls_turn(&controls, context());
    if (turn) {
        event_t mouse = { .type = ev_mouse, .data2 = turn };
        D_PostEvent(&mouse);
    }
    return 0;
}

static void show_locked(void)
{
    panel_message(display_frame(), blocked, "Press BACK to save and quit");
    if (display_post()) display_broken = 1;
}

/* Also called inside long engine steps such as the screen melt, so the car is looked at here too. */
void DG_DrawFrame(void)
{
    uint32_t palette[256];
    check_car();
    if (stop || reversing) hide();
    if (!shown || display_broken) return;
    if (blocked) { show_locked(); return; }
    for (int i = 0; i < 256; ++i)
        palette[i] = 0xFF000000u | (uint32_t)colors[i].r << 16 | (uint32_t)colors[i].g << 8 | colors[i].b;
    enum context ctx = context();
    if (ctx == CTX_GAME && automapactive) ctx = CTX_MAP;
    panel_game(display_frame(), DG_ScreenBuffer, palette, ctx, controls.pedals);
    if (display_post()) display_broken = 1;
}

/* "Quit game" in the menu. I_Quit would return into the running engine, so leave from here. */
static void on_quit(void)
{
    hide();
    keep_options();
    remove(AUTOSAVE_FILE);              /* quitting on purpose ends the game: next time starts at the title */
    fprintf(stderr, "quit from the menu\n");
    audio_wait_end();
    exit(0);
}

static void on_exit_any(void) { hide(); audio_wait_end(); }

void DG_Init(void)
{
    I_AtExit(on_quit, false);           /* runs last, after the settings are saved */
    I_AtExit(on_exit_any, true);        /* also after I_Error */
}

/* ---- saving ---- */

static int can_save(void)
{
    return gamestate == GS_LEVEL && usergame && !demoplayback && gameaction == ga_nothing &&
        players[consoleplayer].playerstate == PST_LIVE;
}

static void autosave(void) { G_SaveGame(AUTOSAVE_SLOT, "BMW AUTOSAVE"); }

/* A new level is saved too, because turning the car off ends Doom without warning. */
static void autosave_level(void)
{
    static int episode, map, last;
    if (gamestate == GS_LEVEL) {
        if (leveltime < last) episode = map = 0;        /* begun again, or another game on the same level */
        last = leveltime;
    }
    if (gamestate != GS_LEVEL || !usergame || demoplayback) return;
    if ((episode == gameepisode && map == gamemap) || leveltime < AUTOSAVE_DELAY_TICS || !can_save()) return;
    episode = gameepisode;
    map = gamemap;
    autosave();
}

/* Left between two levels: go on to the next one first, or the finished one would have to be played again. */
static void finish_intermission(void)
{
    uint32_t start = now_ms();
    if (!usergame || demoplayback) return;
    if (gamestate == GS_INTERMISSION) G_WorldDone();            /* may lead to a page of story in Doom II */
    if (gamestate == GS_FINALE && gamemode == commercial && gamemap != 30) gameaction = ga_worlddone;
    while (gameaction == ga_worlddone && now_ms() - start < 3000) doomgeneric_Tick();
}

static void save_and_exit(int status)
{
    hide();
    controls_release(&controls);
    keep_options();
    finish_intermission();
    if (can_save()) {
        uint32_t start = now_ms();
        autosave();
        /* The request travels in the next tic's commands and is carried out in the tic after it. */
        while (sendsave && now_ms() - start < 2000) doomgeneric_Tick();
        int done = gametic + 4;          /* the engine prepares at most 3 tics ahead */
        while ((gametic <= done || gameaction != ga_nothing) && now_ms() - start < 2000) doomgeneric_Tick();
        fprintf(stderr, "autosave: %s\n", sendsave || gametic <= done ? "FAILED" : "done");
    }
    M_SaveDefaults();
    audio_wait_end();
    exit(status);
}

/* Before every game: what each control does, until the knob is pushed. */
static void show_controls(void)
{
    uint32_t start = now_ms();
    int pushed = 0;
    while (!pushed && !stop && !reversing && !display_broken) {
        check_car();
        controls_car(&controls, CTX_TITLE, &car, parked(), now_ms());
        pthread_mutex_lock(&lock);
        for (unsigned i = 0; i < input_count; ++i) pushed |= !blocked && inputs[i].kind == IN_PUSH && inputs[i].value;
        input_count = 0;
        pthread_mutex_unlock(&lock);
        if (blocked) show_locked();
        else {
            panel_controls(display_frame(), controls.pedals, !most_messages() && now_ms() - start > 9000);
            if (display_post()) display_broken = 1;
        }
        usleep(50000);
    }
    controls_release(&controls);
    paused_ms += now_ms() - start;
}

static void start_log(int child)
{
    int fd = child ? creat(LOG_FILE, 0644) : -1;
    if (fd < 0) return;
    dup2(fd, 2);
    close(fd);
}

/* For doom.sh, which runs each part on its own: one that crashes must not hide the others. */
static int check(const char *part)
{
    int bad = 0;
    printf("%s ...\n", part);
    fflush(stdout);
    if (!strcmp(part, "display")) bad = display_check();
    else if (!strcmp(part, "controller")) bad = most_check();
    else if (!strcmp(part, "sound")) bad = audio_check();
    else if (strcmp(part, "program")) return 2;
    if (!bad) printf("%s: ok\n", part);
    return bad ? EXIT_FAILED : 0;
}

int main(int argc, char **argv)
{
    static char home[400], program[400], wad[512], data[512], *args[14];
    int child = 0, count = 0;
    const char *slash = strrchr(argv[0], '/');
    if (argc == 3 && !strcmp(argv[1], "--unpack")) return unpack(argv[0], argv[2]);
    if (argc == 3 && !strcmp(argv[1], "--check")) return check(argv[2]);
    snprintf(home, sizeof home, "%.*s", slash ? (int)(slash - argv[0]) : 1, slash ? argv[0] : ".");
    snprintf(program, sizeof program, "%s", home);
    for (int i = 1; i < argc; ++i) {
        if (!strcmp(argv[i], "--child")) child = 1;     /* started by the menu page */
        else if (!strcmp(argv[i], "--home") && i + 1 < argc) snprintf(home, sizeof home, "%s", argv[++i]);
        else { fprintf(stderr, "usage: %s [--home DIR]\n", argv[0]); return 2; }
    }
    start_log(child);
    if (home[0] != '/') {               /* the program changes directory below */
        char relative[200], here[190];
        snprintf(relative, sizeof relative, "%s", home);
        if (!getcwd(here, sizeof here)) return EXIT_FAILED;
        snprintf(home, sizeof home, "%s/%s", here, relative);
    }
    mkdir(home, 0755);
    read_conf(home);
    if (find_wad(home, program, wad, sizeof wad)) { fprintf(stderr, "no WAD in %s\n", home); return EXIT_NO_WAD; }

    /* Settings and saves are kept per WAD: a save only fits the game it came from. */
    snprintf(data, sizeof data, "%s/data", home);
    mkdir(data, 0755);
    snprintf(data, sizeof data, "%s/data/%s", home, strrchr(wad, '/') + 1);
    mkdir(data, 0755);
    load_options(home);
    if (chdir(data)) { fprintf(stderr, "cannot use %s (errno %d)\n", data, errno); return EXIT_FAILED; }
    fprintf(stderr, "WAD %s, data %s\n", wad, data);

    signal(SIGTERM, on_signal);
    signal(SIGINT, on_signal);
    signal(SIGHUP, on_signal);
    signal(SIGPIPE, SIG_IGN);
    pid_t parent = getppid();

    if (child) {
        car_file = open(LINK_CAR_FILE, O_RDONLY);
        keys_file = creat(LINK_KEYS_FILE, 0644);
    }
    pthread_mutex_init(&lock, NULL);
    carbus_init(&bus);
    controls_init(&controls, conf.degrees, conf.invert);
    if (most_start(on_message, on_link)) fprintf(stderr, "the iDrive controller will not work\n");
    if (display_open()) return EXIT_NO_DISPLAY;
    struct frame f = display_frame();
    if (panel_init(f.width, f.height, conf.screen)) { hide(); return EXIT_NO_DISPLAY; }

    sound_init();
    if (conf.sound != SOUND_OFF) audio_start(sound_render, on_sound_switch);

    args[count++] = argv[0];
    args[count++] = "-iwad";
    args[count++] = wad;
    args[count++] = "-nogui";
    args[count++] = "-mb";
    args[count++] = "32";
    if (conf.sound != SOUND_ALL) args[count++] = conf.sound ? "-nomusic" : "-nosound";
    if (!access(AUTOSAVE_FILE, R_OK)) { args[count++] = "-loadgame"; args[count++] = AUTOSAVE; }
    doomgeneric_Create(count, args);

    cheats_init();
    vanilla_savegame_limit = 0;
    show_endoom = 0;                    /* its exit function would end the program before on_quit runs */
    key_nextweapon = KEY_NEXT_WEAPON;

    if (conf.show_controls) show_controls();
    while (!stop && !reversing && !display_broken && (!child || getppid() == parent)) {
        check_car();
        if (blocked) {
            uint32_t start = now_ms();
            show_locked();
            take_inputs(0);
            controls_release(&controls);
            usleep(200000);
            paused_ms += now_ms() - start;
            continue;
        }
        doomgeneric_Tick();
        autosave_level();
        if (!menuactive) keep_options();
    }
    fprintf(stderr, "leaving: %s\n", stop ? "asked to" : display_broken ? "display lost" :
        reversing ? "reverse gear" : "iDrive is gone");
    most_report();
    save_and_exit(display_broken ? EXIT_FAILED : 0);
    return 0;
}
