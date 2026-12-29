/* Doom's menu, from m_menu.c, which keeps its types to itself. */
#ifndef DOOM_MENU_H
#define DOOM_MENU_H
#include "doomtype.h"

typedef struct { short status; char name[10]; void (*routine)(int); char key; } menu_item;       /* status 2: a slider */
struct menu_page {
    short count;
    struct menu_page *back;
    menu_item *items;
    void (*draw)(void);
    short x, y, last;               /* last: the line it was left on */
};
extern struct menu_page *currentMenu, MainDef;
extern short itemOn;
#endif
