/* Doom's map with a zoom that follows the knob. It is compiled in here because it keeps its scale to itself; its own zoom
 * works by holding a key. */
#include "am_map.c"
#include "automap.h"

void automap_zoom(int clicks)
{
    if (!automapactive || !clicks) return;
    fixed_t closest = max_scale_mtof / 6;       /* at the engine's own limit the player's arrow fills the display */
    for (; clicks > 0 && scale_mtof < closest; --clicks) scale_mtof += scale_mtof / 4;
    for (; clicks < 0 && scale_mtof > min_scale_mtof; ++clicks) scale_mtof -= scale_mtof / 5;
    if (scale_mtof > closest) scale_mtof = closest;
    if (scale_mtof < min_scale_mtof) scale_mtof = min_scale_mtof;
    scale_ftom = FixedDiv(FRACUNIT, scale_mtof);
    AM_activateNewScale();
}

void automap_reveal(void) { cheating = (cheating + 1) % 3; }
int automap_revealed(void) { return cheating; }
