#include "panel.h"
#include <stdlib.h>
#include <string.h>

#include "doomtype.h"
#include "i_swap.h"
#include "v_patch.h"
#include "w_wad.h"
#include "z_zone.h"
#include "font.h"

#define BLACK 0xFF000000u
#define MAX_SIDE 4096

/* Everything is composed in ordinary memory and copied: the screen's own buffers are slow to touch pixel by pixel. */
static uint32_t *backdrop, *overlay;
static uint32_t *canvas;            /* which of the two is drawn on */
static uint32_t row[MAX_SIDE];
static int width, height, game_x, game_y, game_w, game_h;
static uint16_t column_of[MAX_SIDE], row_of[MAX_SIDE];
static int drawn = -1;              /* which legend is in backdrop */

int panel_init(int w, int h, enum screen_mode mode)
{
    if (w < 320 || h < 200 || w > MAX_SIDE || h > MAX_SIDE || !(backdrop = malloc((size_t)w * h * 4)) ||
        !(overlay = malloc((size_t)w * h * 4))) return -1;
    canvas = backdrop;
    width = w;
    height = h;
    game_w = w;
    game_h = h;
    if (mode != SCREEN_FULL) {
        int across = mode == SCREEN_WIDE ? 16 : 4, down = mode == SCREEN_WIDE ? 9 : 3;
        game_w = h * across / down;
        if (game_w > w) { game_w = w; game_h = w * down / across; }
    }
    game_x = (w - game_w) / 2;
    game_y = (h - game_h) / 2;
    for (int x = 0; x < game_w; ++x) column_of[x] = x * 320 / game_w;
    for (int y = 0; y < game_h; ++y) row_of[y] = y * 200 / game_h;
    return 0;
}

static void clear(void) { for (int i = 0; i < width * height; ++i) backdrop[i] = BLACK; }

static void draw_patch(const patch_t *patch, const uint8_t *playpal, int x, int y, int scale)
{
    for (int c = 0; c < SHORT(patch->width); ++c) {
        const uint8_t *post = (const uint8_t *)patch + LONG(patch->columnofs[c]);
        for (; *post != 0xFF; post += post[1] + 4)
            for (int i = 0; i < post[1]; ++i) {
                const uint8_t *rgb = playpal + post[3 + i] * 3;
                uint32_t color = BLACK | rgb[0] << 16 | rgb[1] << 8 | rgb[2];
                for (int dy = 0; dy < scale; ++dy)
                    for (int dx = 0; dx < scale; ++dx) {
                        int px = x + c * scale + dx, py = y + (post[0] + i) * scale + dy;
                        if (px >= 0 && px < width && py >= 0 && py < height) backdrop[py * width + px] = color;
                    }
            }
    }
}

static int letter(char ch) { return ch >= 32 && ch < 127 ? ch - 32 : '?' - 32; }

/* Sizes are the height of a line in pixels; a capital letter is about 0.7 of that. */
static int text_width(const char *s, int size)
{
    int w = 0;
    for (; *s; ++s) w += font[letter(*s)].advance;
    return (w * size + FONT_SIZE - 1) / FONT_SIZE;
}

static int ink(int g, int x, int y)     /* 0 to 15 */
{
    x -= font[g].left;
    y -= font[g].top;
    if (x < 0 || y < 0 || x >= font[g].width || y >= font[g].height) return 0;
    int i = y * font[g].width + x, two = font_pixels[font[g].at + i / 2];
    return i & 1 ? two & 15 : two >> 4;
}

/* Smooth letters on black, y being the top of the capitals. Every pixel is the average of 4 x 4 points of the large letter. */
static void draw_text(const char *s, int x, int y, int size, uint32_t color)
{
    for (int pen = 0; *s; pen += font[letter(*s++)].advance) {
        int g = letter(*s), at = pen * size / FONT_SIZE;
        for (int py = -size / 3; py < size; ++py)
            for (int px = -2; px <= font[g].advance * size / FONT_SIZE + 2; ++px) {
                int sum = 0, tx = x + at + px, ty = y + py;
                if (tx < 0 || tx >= width || ty < 0 || ty >= height) continue;
                for (int i = 0; i < 16; ++i)
                    sum += ink(g, ((px * 8 + i % 4 * 2 + 17) * FONT_SIZE / size >> 3) - 2 * FONT_SIZE / size,
                               (((py + size) * 8 + i / 4 * 2 + 1) * FONT_SIZE / size >> 3) - FONT_SIZE + FONT_TOP);
                if (!sum) continue;
                uint32_t under = canvas[ty * width + tx], mixed = BLACK;
                for (int shift = 0; shift < 24; shift += 8)
                    mixed |= ((color >> shift & 255) * sum + (under >> shift & 255) * (240 - sum)) / 240 << shift;
                canvas[ty * width + tx] = mixed;
            }
    }
}

static void draw_centred(const char *s, int y, int size, uint32_t color)
{
    draw_text(s, (width - text_width(s, size)) / 2, y, size, color);
}

static const uint8_t *base_palette(void) { return W_CacheLumpName("PLAYPAL", PU_STATIC); }

/* What each control does now: pairs of control and meaning. */
#define LEGEND 20
static const char *const with_pedals[LEGEND] = {
    "Knob / wheel", "Turn", "Pedals", "Go / back up", "MAP", "Map", "Tilt < >", "Strafe", "Push knob", "Fire",
    "NAV", "Open", "Hold MEDIA", "Turn = strafe", "Tilt up", "Weapon", "MENU", "Doom menu", "BACK", "Save + quit"
};
static const char *const map_with_pedals[LEGEND] = {
    "Knob", "Zoom", "Wheel", "Turn", "Pedals", "Go / back up", "Tilt < >", "Strafe", "MAP", "Close map", "BACK", "Save + quit"
};
static const char *const legend[][LEGEND] = {
    [CTX_GAME] = { "Knob", "Turn", "Tilt up / down", "Walk", "Push knob", "Fire / open", "Tilt right", "Weapon",
                   "MAP", "Map", "MENU", "Doom menu", "BACK", "Save + quit" },
    [CTX_MAP] = { "Knob", "Zoom", "Tilt up / down", "Walk", "MAP", "Close map", "BACK", "Save + quit" },
    [CTX_DEAD] = { "Push knob", "Try again", "MENU", "Doom menu", "BACK", "Quit" },
    [CTX_TITLE] = { "Push knob", "Start", "BACK", "Quit" },
    [CTX_MENU] = { "Knob", "Choose", "Push knob", "Select", "Tilt right", "Close", "BACK", "Save + quit" },
    [CTX_SLIDER] = { "Knob", "Choose", "Push knob", "Change", "Tilt right", "Close", "BACK", "Save + quit" },
    [CTX_ADJUST] = { "Knob", "Less / more", "Push knob", "Done" },
    [CTX_QUESTION] = { "Push knob", "Yes", "Tilt right", "No" },
    [CTX_SAVE_NAME] = { "Push knob", "Save", "Tilt right", "Cancel" }
};

static void draw_legend(enum context ctx, int pedals)
{
    const char *const *words = !pedals ? legend[ctx] : ctx == CTX_GAME ? with_pedals : ctx == CTX_MAP ? map_with_pedals : legend[ctx];
    const uint8_t *playpal = base_palette();
    int side = width - game_x - game_w, size = 30, items = 0;
    clear();
    if (side < 130) return;                     /* a narrow display has no room beside the game */
    while (items < LEGEND && words[items]) ++items;
    /* As large as fits: a pair is two lines and a gap. */
    for (int widest = side; size > 13; --size) {
        widest = 0;
        for (int i = 0; i < items; ++i) {
            int w = text_width(words[i], size) + i % 2 * size / 2;
            if (w > widest) widest = w;
        }
        if (widest <= side - 28 && items * 5 * size / 4 <= height - 12) break;
    }
    int line = size, pair = items ? (height - 12) / (items / 2) : 0;
    if (pair > line * 11 / 4) pair = line * 11 / 4;
    int x = game_x + game_w + 18, y = (height - items / 2 * pair) / 2 + (pair - line * 7 / 4) / 2;
    for (int i = 0; i < items; i += 2, y += pair) {
        draw_text(words[i], x, y, size, TEXT_ORANGE);
        draw_text(words[i + 1], x + size / 2, y + line, size, TEXT_WHITE);
    }
    int lump = W_CheckNumForName("M_DOOM");
    if (lump >= 0) {
        const patch_t *logo = W_CacheLumpNum(lump, PU_STATIC);
        int fit = (game_x - 16) / (SHORT(logo->width) ? SHORT(logo->width) : 1);
        if (fit > 0) draw_patch(logo, playpal, (game_x - SHORT(logo->width) * fit) / 2,
                                (height - SHORT(logo->height) * fit) / 2, fit);
    }
}

static struct text { int x, y, size; enum text_side side; uint32_t color; char s[44]; } texts[40], shown_texts[40];
static int text_count, shown_count;

void panel_text_clear(void) { memset(texts, 0, sizeof texts); text_count = 0; }

void panel_text(enum text_side side, int x, int y, int size, uint32_t color, const char *s)
{
    if (text_count == sizeof texts / sizeof texts[0]) return;
    struct text *t = &texts[text_count++];
    t->x = game_x + x * game_w / 320;
    t->y = game_y + y * game_h / 200;
    t->size = size * game_h / 200;
    t->side = side;
    t->color = color;
    for (int i = 0; s[i] && i < (int)sizeof t->s - 1; ++i) t->s[i] = s[i];
}

/* Letters take a while to draw, so only when they are not the ones of the last frame. */
static void draw_overlay(void)
{
    if (shown_count == text_count && !memcmp(texts, shown_texts, sizeof texts)) return;
    memcpy(shown_texts, texts, sizeof texts);
    shown_count = text_count;
    for (int i = 0; i < width * height; ++i) overlay[i] = BLACK;
    canvas = overlay;
    for (int i = 0; i < text_count; ++i) {
        const struct text *t = &texts[i];
        draw_text(t->s, t->x - (t->side == TEXT_UP_TO ? text_width(t->s, t->size) : 0), t->y, t->size, t->color);
    }
    canvas = backdrop;
}

void panel_game(struct frame out, const uint8_t *pixels, const uint32_t palette[256], enum context ctx, int pedals)
{
    int now = ctx * 2 + !!pedals;
    int source = -1;
    if (drawn != now) { draw_legend(ctx, pedals); drawn = now; }
    if (text_count) draw_overlay();
    for (int y = 0; y < height; ++y) {
        uint32_t *to = out.pixels + y * out.stride;
        const uint32_t *back = backdrop + y * width;
        int inside = y - game_y;
        if (inside < 0 || inside >= game_h) { memcpy(to, back, width * 4); continue; }
        if (row_of[inside] != source) {
            source = row_of[inside];
            const uint8_t *from = pixels + source * 320;
            for (int x = 0; x < game_w; ++x) row[x] = palette[from[column_of[x]]];
        }
        memcpy(to, back, game_x * 4);
        memcpy(to + game_x, row, game_w * 4);
        if (text_count) {
            const uint32_t *over = overlay + y * width + game_x;
            for (int x = 0; x < game_w; ++x) if (over[x] != BLACK) to[game_x + x] = over[x];
        }
        memcpy(to + game_x + game_w, back + game_x + game_w, (width - game_x - game_w) * 4);
    }
    panel_text_clear();
}

#define ROWS 11
static const char *const all_controls[2][ROWS][2] = {
    { { "Turn the knob", "Turn left / right" }, { "Tilt up", "Walk forward" }, { "Tilt down", "Walk back" },
      { "Push the knob", "Fire, open doors" }, { "NAV button", "Open doors" }, { "Hold MEDIA + turn", "Strafe" },
      { "Tilt right", "Next weapon" }, { "MAP button", "Map, knob zooms" }, { "MENU button", "Settings, saves, cheats" }, { "BACK", "Save and quit" } },
    { { "Knob or steering wheel", "Turn left / right" }, { "Accelerator halfway", "Walk forward" },
      { "Accelerator to the floor", "Run" }, { "Brake pedal", "Walk back" }, { "Tilt, or MEDIA + turn", "Strafe" }, { "MAP button", "Map, knob zooms" },
      { "Push the knob", "Fire" }, { "NAV button", "Open doors" }, { "Tilt up", "Next weapon" },
      { "MENU button", "Settings, saves, cheats" }, { "BACK", "Save and quit" } }
};

static void copy_out(struct frame out)
{
    for (int y = 0; y < height; ++y) memcpy(out.pixels + y * out.stride, backdrop + y * width, width * 4);
}

void panel_controls(struct frame out, int pedals, int no_signal)
{
    const char *const (*rows)[2] = all_controls[!!pedals];
    int left = 0, right = 0, count = 0, now = -2 - !!pedals - 2 * !!no_signal;
    if (drawn != now) {
        drawn = now;
        clear();
        while (count < ROWS && rows[count][0]) ++count;
        int lines = count + 3 + !!pedals, line = height / lines, size;     /* a title, how to start, some space, and a warning */
        if (line > 64) line = 64;
        for (size = line * 5 / 6; size > 13; --size) {
            left = right = 0;
            for (int i = 0; i < count; ++i) {
                int a = text_width(rows[i][0], size), b = text_width(rows[i][1], size);
                if (a > left) left = a;
                if (b > right) right = b;
            }
            if (left + size * 3 / 2 + right <= width - 40) break;
        }
        int x = (width - left - size * 3 / 2 - right) / 2, y = (height - lines * line) / 2 + line / 4;
        draw_centred("Controls", y, size * 7 / 6, TEXT_WHITE);
        y += line / 4;
        for (int i = 0; i < count; ++i) {
            y += line;
            draw_text(rows[i][0], x, y, size, TEXT_ORANGE);
            draw_text(rows[i][1], x + left + size * 3 / 2, y, size, TEXT_WHITE);
        }
        if (pedals) draw_centred("Engine off, ignition on", y += line, size, TEXT_ORANGE);
        y += line + line / 3;
        if (no_signal) draw_centred("No signal from the iDrive controller", y, size * 7 / 6, 0xFFFF5040u);
        else draw_centred("Push the knob to play", y, size * 7 / 6, TEXT_WHITE);
    }
    copy_out(out);
}

void panel_message(struct frame out, const char *line1, const char *line2)
{
    static const char *last;
    int size = height / 8;
    if (drawn == -9 && last == line1) { copy_out(out); return; }
    drawn = -9;
    last = line1;
    clear();
    while (size > 16 && text_width(line1, size) > width - 20) --size;
    draw_centred(line1, height / 2 - size, size, TEXT_WHITE);
    draw_centred(line2, height / 2 + size / 2, size * 2 / 3, TEXT_ORANGE);
    copy_out(out);
}
