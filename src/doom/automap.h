#ifndef AUTOMAP_H
#define AUTOMAP_H
/* Knob clicks, + is closer. Nothing happens while the map is closed. */
void automap_zoom(int clicks);
/* The cheat IDDT: what the player has seen (0), the whole level (1), with everything in it (2), and round again. */
void automap_reveal(void);
int automap_revealed(void);
#endif
