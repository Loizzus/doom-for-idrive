/* The page of cheat codes in Doom's menu. It types the codes into the engine, so they do exactly what they always did. */
#include "cheats.h"
#include <ctype.h>
#include <stdio.h>
#include <string.h>

#include "automap.h"
#include "d_event.h"
#include "deh_str.h"
#include "doom_menu.h"
#include "doomstat.h"
#include "hu_stuff.h"
#include "i_swap.h"
#include "i_video.h"
#include "m_menu.h"
#include "panel.h"
#include "st_stuff.h"
#include "v_patch.h"
#include "w_wad.h"

/* Not declared in any engine header. */
extern patch_t *hu_font[HU_FONTSIZE];
extern char *mapnames[], *mapnames_commercial[];
extern boolean inhelpscreens;
void M_SetupNextMenu(struct menu_page *page);
void M_StartMessage(char *string, void *routine, boolean input);
void M_ClearMenus(void);

#define ROW 16                      /* the engine's distance between lines */
#define VISIBLE 8
#define TOP 38
#define LEVELS 36
#define PASS_WALLS "IDCLIP"
#define PASS_WALLS_DOOM1 "IDSPISPOPD"

enum { NO_STATE = -100, GOD, NOCLIP, WHOLE_MAP, POWER };        /* what the last column shows; POWER + n is power n */
static void type_code(int line), reveal(int line), open_levels(int line), open_music(int line);
static const struct { const char *label, *code; void (*routine)(int); int state; } cheats[] = {
    { "God mode", "IDDQD", type_code, GOD },
    { "Weapons and keys", "IDKFA", type_code, NO_STATE },
    { "Weapons, no keys", "IDFA", type_code, NO_STATE },
    { "Walk through walls", PASS_WALLS, type_code, NOCLIP },
    { "Go to level", "IDCLEV", open_levels, NO_STATE },
    { "Show whole map", "IDDT", reveal, WHOLE_MAP },
    { "Berserk fists", "IDBEHOLDS", type_code, POWER + pw_strength },
    { "Invulnerable", "IDBEHOLDV", type_code, POWER + pw_invulnerability },
    { "Invisible", "IDBEHOLDI", type_code, POWER + pw_invisibility },
    { "Radiation suit", "IDBEHOLDR", type_code, POWER + pw_ironfeet },
    { "Computer map", "IDBEHOLDA", type_code, POWER + pw_allmap },
    { "Light goggles", "IDBEHOLDL", type_code, POWER + pw_infrared },
    { "Chainsaw", "IDCHOPPERS", type_code, NO_STATE },
    { "Change music", "IDMUS", open_music, NO_STATE },
    { "Show position", "IDMYPOS", type_code, NO_STATE }
};
enum { CHEATS = sizeof cheats / sizeof cheats[0] };

static void draw_cheats(void), draw_levels(void), draw_main(void), open_cheats(int line);
static menu_item main_items[8], cheat_items[CHEATS], level_items[LEVELS];
static struct menu_page cheat_page = { CHEATS, &MainDef, cheat_items, draw_cheats, 52, TOP, 0 };
static struct menu_page level_page = { 0, &cheat_page, level_items, draw_levels, 52, TOP, 0 };
static void (*engine_draw_main)(void);
static int cheat_line;              /* where CHEAT CODES is in the main menu */
static int for_music;               /* what the list of levels is open for */
static char level_digits[LEVELS][3];
static const char *level_names[LEVELS];
static const char *answer = "";     /* what the game said to the last code */

static const char *code_of(int line)
{
    int walls = cheats[line].state == NOCLIP && logical_gamemission == doom;
    return walls ? PASS_WALLS_DOOM1 : cheats[line].code;
}

/* ---- what a push does ---- */

static void type(const char *text)
{
    /* The engine may still be counting on from the last code, IDBEHOLDI for one ends as the next begins. */
    event_t e = { .type = ev_keydown, .data2 = ' ' };
    ST_Responder(&e);
    for (; *text; ++text) {
        e.data2 = tolower((unsigned char)*text);
        ST_Responder(&e);
    }
}

static int refused(void)
{
    if (gameskill != sk_nightmare) return 0;
    answer = "Not in Nightmare, says Doom";
    return 1;
}

static void type_and_listen(const char *text)
{
    player_t *player = &players[consoleplayer];
    player->message = NULL;
    type(text);
    answer = player->message ? player->message : "";
}

static void type_code(int line) { if (!refused()) type_and_listen(code_of(line)); }

static void reveal(int line) { (void)line; automap_reveal(); answer = ""; }

static void choose_level(int line)
{
    char text[12];
    snprintf(text, sizeof text, "%s%s", for_music ? "IDMUS" : "IDCLEV", level_digits[line]);
    if (for_music) { type_and_listen(text); return; }
    M_ClearMenus();
    type(text);
}

static void list_levels(int music)
{
    int last_episode = gamemode == commercial ? 1 : music ? 3 : 4, maps = gamemode == commercial ? 32 : 9;
    int names = logical_gamemission == pack_plut ? 32 : logical_gamemission == pack_tnt ? 64 : 0;
    level_page.count = level_page.last = 0;
    for (int e = 1; e <= last_episode; ++e)
        for (int m = 1; m <= maps && level_page.count < LEVELS; ++m) {
            char lump[9];
            int n = level_page.count;
            if (gamemode == commercial) snprintf(lump, sizeof lump, "MAP%02d", m);
            else snprintf(lump, sizeof lump, "E%dM%d", e, m);
            if (W_CheckNumForName(lump) < 0) continue;          /* the engine would end with an error */
            level_digits[n][0] = '0' + (gamemode == commercial ? m / 10 : e);
            level_digits[n][1] = '0' + m % 10;
            level_names[n] = DEH_String(gamemode == commercial ? mapnames_commercial[names + m - 1] : mapnames[(e - 1) * 9 + m - 1]);
            level_items[n] = (menu_item){ 1, "", choose_level, 0 };
            if (e == gameepisode && m == gamemap) level_page.last = n;
            ++level_page.count;
        }
    for_music = music;
    answer = "";
    if (level_page.count) M_SetupNextMenu(&level_page);
}

static void open_levels(int line) { (void)line; list_levels(0); }
static void open_music(int line) { (void)line; if (!refused()) list_levels(1); }

static void open_cheats(int line)
{
    (void)line;
    if (!usergame || demoplayback || gamestate != GS_LEVEL || players[consoleplayer].playerstate != PST_LIVE) {
        M_StartMessage("CHEAT CODES ONLY WORK\nWHILE YOU ARE PLAYING.\n\nPUSH THE KNOB.", NULL, false);
        return;
    }
    answer = "";
    M_SetupNextMenu(&cheat_page);
}

/* ---- drawing, in Doom's own 320x200 picture ---- */

/* The game's letters at twice the size, as large as the pictures the menu is made of. */
static void write_menu_line(int x, int y, const char *s)
{
    for (; *s; ++s) {
        int i = toupper((unsigned char)*s) - HU_FONTSTART;
        if (i < 0 || i >= HU_FONTSIZE) { x += 8; continue; }
        const patch_t *g = hu_font[i];
        for (int c = 0; c < SHORT(g->width); ++c)
            for (const byte *post = (const byte *)g + LONG(g->columnofs[c]); *post != 0xFF; post += post[1] + 4)
                for (int down = 0; down < post[1] * 2; ++down) {
                    int py = y + post[0] * 2 + down;
                    for (int px = x + c * 2; px < x + (c + 1) * 2; ++px)
                        if (px >= 0 && px < SCREENWIDTH && py >= 0 && py < SCREENHEIGHT) I_VideoBuffer[py * SCREENWIDTH + px] = post[3 + down / 2];
                }
        x += SHORT(g->width) * 2;
    }
}

static void draw_main(void)
{
    engine_draw_main();
    write_menu_line(MainDef.x, MainDef.y + cheat_line * ROW + 1, "CHEAT CODES");
}

/* A list on a page of its own, black behind the letters. It scrolls by moving the page up under
 * the engine, which draws its skull at the page's position plus the line's. Returns the first line in sight. */
static int draw_list(struct menu_page *page, const char *title)
{
    char place[16];
    int first = itemOn - VISIBLE / 2;
    if (first > page->count - VISIBLE) first = page->count - VISIBLE;
    if (first < 0) first = 0;
    inhelpscreens = true;           /* as for the engine's own full pages: the status bar is drawn afresh afterwards */
    memset(I_VideoBuffer, 0, SCREENWIDTH * SCREENHEIGHT);
    panel_text_clear();
    panel_text(TEXT_FROM, 20, 11, 15, TEXT_WHITE, title);
    snprintf(place, sizeof place, "%d / %d", itemOn + 1, page->count);
    panel_text(TEXT_UP_TO, 312, 13, 11, TEXT_ORANGE, place);
    page->y = TOP - first * ROW;
    panel_text(TEXT_FROM, 20, 184, 11, TEXT_ORANGE, answer);
    return first;
}

static const char *state_of(int state)
{
    const player_t *player = &players[consoleplayer];
    int on = 0;
    if (state == NO_STATE) return "";
    if (state == WHOLE_MAP) { static const char *const words[] = { "Off", "On", "All" }; return words[automap_revealed()]; }
    if (state == GOD) on = (player->cheats & CF_GODMODE) != 0;
    else if (state == NOCLIP) on = (player->cheats & CF_NOCLIP) != 0;
    else {
        int power = state - POWER;
        /* The engine ends one of the timed powers by leaving it a single tic. */
        on = player->powers[power] > (power == pw_strength || power == pw_allmap ? 0 : 1);
    }
    return on ? "On" : "Off";
}

static void draw_cheats(void)
{
    int first = draw_list(&cheat_page, "Cheat codes");
    for (int i = first; i < first + VISIBLE && i < CHEATS; ++i) {
        int y = cheat_page.y + i * ROW + 2;
        panel_text(TEXT_FROM, cheat_page.x, y, 11, TEXT_WHITE, cheats[i].label);
        panel_text(TEXT_FROM, 196, y, 11, TEXT_ORANGE, code_of(i));
        panel_text(TEXT_UP_TO, 312, y, 11, TEXT_WHITE, state_of(cheats[i].state));
    }
}

static void draw_levels(void)
{
    int first = draw_list(&level_page, for_music ? "Change music" : "Go to level");
    for (int i = first; i < first + VISIBLE && i < level_page.count; ++i)
        panel_text(TEXT_FROM, level_page.x, level_page.y + i * ROW + 2, 11, TEXT_WHITE, level_names[i]);
}

void cheats_init(void)
{
    enum { AFTER_SAVE_GAME = 4 };
    int count = MainDef.count;
    if (count + 1 > (int)(sizeof main_items / sizeof main_items[0])) return;
    cheat_line = AFTER_SAVE_GAME;
    memcpy(main_items, MainDef.items, cheat_line * sizeof main_items[0]);
    main_items[cheat_line] = (menu_item){ 1, "", open_cheats, 'c' };
    memcpy(main_items + cheat_line + 1, MainDef.items + cheat_line, (count - cheat_line) * sizeof main_items[0]);
    MainDef.items = main_items;
    MainDef.count = count + 1;
    engine_draw_main = MainDef.draw;
    MainDef.draw = draw_main;
    for (int i = 0; i < CHEATS; ++i) cheat_items[i] = (menu_item){ 1, "", cheats[i].routine, 0 };
}
