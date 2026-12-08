#ifndef PARTS_H
#define PARTS_H

#include <stdbool.h>

#include "grid.h"

/* An item travelling the line. It is on exactly one cell and moves a whole
   cell at a time. */
typedef struct {
    int col;
    int row;
    /* How far across and down from the cell it is on is the cell it last
       stepped from. Both are 0 for a part that has not stepped since it was
       fed in, or since it was moved off a cleared belt. */
    int back_col;
    int back_row;
} Part;

/* The parts on a grid, oldest first. No two are ever on the same cell, so room
   for one part per cell of the grid is always enough. The caller provides the
   room: point items at it, set room to how many it holds, and count to 0.

   binned is how many parts the bins have taken. Stepping the parts counts it
   up and nothing counts it down: the caller sets it to 0 to start a count. */
typedef struct {
    Part *items;
    int count;
    int room;
    int binned;
} Parts;

/* Takes every part off the grid. A part that is on a bin counts as binned, as
   it would at its next step; the others go uncounted. */
void parts_clear(Parts *parts, const Grid *grid);

/* Moves every part that is on an empty cell, as when the belt under it has
   been cleared, onto a belt that has no part on it, the oldest first. A part
   goes back to the belt it last stepped from, if that is still a belt and
   free, rather than on past the gap. Failing that it goes to the nearest:
   nearest is in a straight line from cell to cell, and of belts equally near
   it is the one in the higher row, then the one further left. A part for
   which no belt is free goes off the grid, uncounted. The other parts stay as
   they are. Returns whether any part was moved or taken off. */
bool parts_move_stranded(Parts *parts, const Grid *grid);

/* Feeds parts in: puts a new part on every source that has a route, which is
   to say a belt beside it from which the belts as they are would carry a part
   all the way to a bin, unless the last part fed in there is still on it.
   Returns whether any part was fed in. */
bool parts_feed(Parts *parts, const Grid *grid);

/* Moves every part one step, the oldest first, each going by what is under it:

   - a source hands it to a belt beside it that leads to a bin, the first
     there is looking right, down, left, then up, and holds it for as long as
     there is none, so that nothing sets off towards a gap;
   - a belt carries it onto the cell the belt points at, if that is another
     belt or a bin;
   - a bin takes it off the grid, and it is counted as binned;
   - an empty cell drops it off the grid, uncounted, as when its belt has
     been wiped.

   A part never moves onto a belt that points straight back at the cell it is
   on, nor onto a cell another part is on. With nowhere to go it stays where it
   is, and goes on once there is a way, so parts held up queue one to a cell
   and set off again together.

   Returns whether any part moved or left the grid. */
bool parts_step(Parts *parts, const Grid *grid);

#endif
