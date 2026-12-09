#ifndef GRID_H
#define GRID_H

#include <stdbool.h>

typedef enum {
    TILE_EMPTY = 0,
    TILE_BELT,
    TILE_SOURCE, /* where items come onto the line */
    TILE_BIN,    /* where items leave it */
} TileKind;

/* Clockwise from right, so each value is its number of quarter turns. */
typedef enum {
    DIR_RIGHT = 0,
    DIR_DOWN,
    DIR_LEFT,
    DIR_UP,
} Direction;

typedef struct {
    TileKind kind;
    Direction direction; /* which way a belt carries items; unused by other kinds */
} Tile;

typedef struct {
    int cols;
    int rows;
    Tile *tiles; /* row-major, cols * rows entries */
} Grid;

/* Returns a grid of empty tiles, or NULL if the size is not positive. */
Grid *grid_new(int cols, int rows);
void grid_free(Grid *grid);

/* Returns a grid of the same size holding the same tiles, or NULL if there is
   no memory for it. */
Grid *grid_copy(const Grid *grid);

bool grid_contains(const Grid *grid, int col, int row);

/* Cells outside the grid read as empty. */
Tile grid_get(const Grid *grid, int col, int row);

/* Returns false, changing nothing, if the cell is outside the grid. */
bool grid_set(Grid *grid, int col, int row, Tile tile);

/* Empties every cell that holds a belt. Sources and bins stay. */
void grid_clear_belts(Grid *grid);

/* Puts the tile on every empty cell the straight segment from (x0, y0) to
   (x1, y1) passes through. Cells that already hold something keep it, and
   parts of the segment outside the grid are skipped. Coordinates are in cell
   units: cell (col, row) covers [col, col + 1) x [row, row + 1). Consecutive
   cells always share a side, so the run has no diagonal gaps. */
void grid_fill_segment(Grid *grid, double x0, double y0, double x1, double y1, Tile tile);

/* Empties every cell holding a belt that the straight segment from (x0, y0)
   to (x1, y1) passes through: the same cells grid_fill_segment would go over.
   Sources and bins stay, as does every belt the segment misses. Returns
   whether any belt was cleared. */
bool grid_clear_segment(Grid *grid, double x0, double y0, double x1, double y1);

/* Turns the belt in a cell a quarter turn clockwise. Returns false, changing
   nothing, if there is no belt there. */
bool grid_rotate_belt(Grid *grid, int col, int row);

#endif
