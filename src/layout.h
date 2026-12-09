#ifndef LAYOUT_H
#define LAYOUT_H

#include <stdbool.h>
#include <stddef.h>

#include "grid.h"

/* Puts an ASCII picture of a layout in the middle of the grid.

   The picture is the text up to its first blank line, one line per row: 'S' is
   a source, 'B' a bin, '>' 'v' '<' '^' belts carrying items that way, and '.'
   an empty cell. Every row must be the same width. Whatever follows the blank
   line is ignored, so a file can keep notes under its picture.

   Each cell the picture covers takes what the picture shows there; the others
   keep what they hold. When the picture can't sit exactly in the middle, the
   odd column is left on its right and the odd row below it.

   Returns false, changing nothing, if the picture is malformed or larger than
   the grid, with the reason written to error. */
bool layout_place(Grid *grid, const char *text, char *error, size_t error_size);

/* Returns the grid as a picture layout_place reads: placed on an empty grid of
   the same size, it puts back everything the grid holds, each tile on the cell
   it is on now. Every row ends with a newline and nothing follows the picture.

   The picture is the smallest that does that. Empty rows and columns around
   what the grid holds are left out, but for those that keep the picture where
   it has to sit in the middle of the grid, and an empty grid is a single '.'.

   The caller frees the string. Returns NULL if there is no memory for it. */
char *layout_picture(const Grid *grid);

#endif
