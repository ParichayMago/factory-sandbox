#include "grid.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

Grid *grid_new(int cols, int rows)
{
    if (cols <= 0 || rows <= 0)
        return NULL;

    Grid *grid = malloc(sizeof *grid);
    if (!grid)
        return NULL;

    grid->cols = cols;
    grid->rows = rows;
    grid->tiles = calloc((size_t)cols * (size_t)rows, sizeof *grid->tiles);
    if (!grid->tiles) {
        free(grid);
        return NULL;
    }
    return grid;
}

void grid_free(Grid *grid)
{
    if (!grid)
        return;
    free(grid->tiles);
    free(grid);
}

Grid *grid_copy(const Grid *grid)
{
    Grid *copy = grid_new(grid->cols, grid->rows);
    if (copy)
        memcpy(copy->tiles, grid->tiles, (size_t)grid->cols * (size_t)grid->rows * sizeof *grid->tiles);
    return copy;
}

bool grid_contains(const Grid *grid, int col, int row)
{
    return col >= 0 && col < grid->cols && row >= 0 && row < grid->rows;
}

Tile grid_get(const Grid *grid, int col, int row)
{
    if (!grid_contains(grid, col, row))
        return (Tile){.kind = TILE_EMPTY};
    return grid->tiles[row * grid->cols + col];
}

bool grid_set(Grid *grid, int col, int row, Tile tile)
{
    if (!grid_contains(grid, col, row))
        return false;
    grid->tiles[row * grid->cols + col] = tile;
    return true;
}

void grid_clear_belts(Grid *grid)
{
    size_t count = (size_t)grid->cols * (size_t)grid->rows;
    for (size_t i = 0; i < count; i++) {
        if (grid->tiles[i].kind == TILE_BELT)
            grid->tiles[i] = (Tile){.kind = TILE_EMPTY};
    }
}

/* What is done to each cell a segment passes through, which may be outside
   the grid. Returns whether it changed the cell. */
typedef bool SegmentStep(Grid *grid, int col, int row, Tile tile);

static bool fill_if_empty(Grid *grid, int col, int row, Tile tile)
{
    return grid_contains(grid, col, row) && grid_get(grid, col, row).kind == TILE_EMPTY &&
           grid_set(grid, col, row, tile);
}

static bool clear_if_belt(Grid *grid, int col, int row, Tile tile)
{
    return grid_get(grid, col, row).kind == TILE_BELT && grid_set(grid, col, row, (Tile){.kind = TILE_EMPTY});
}

/* Takes a step on every cell the segment passes through, in order. Returns
   whether any of them changed its cell. */
static bool along_segment(Grid *grid, double x0, double y0, double x1, double y1, SegmentStep *step, Tile tile)
{
    int col = (int)floor(x0);
    int row = (int)floor(y0);
    int col_steps = abs((int)floor(x1) - col);
    int row_steps = abs((int)floor(y1) - row);

    double dx = x1 - x0;
    double dy = y1 - y0;
    int col_dir = dx > 0 ? 1 : -1;
    int row_dir = dy > 0 ? 1 : -1;

    /* How far along the segment, from 0 at the start to 1 at the end, it next
       crosses into another column or another row. */
    double next_col = col_steps ? ((dx > 0 ? col + 1 : col) - x0) / dx : INFINITY;
    double next_row = row_steps ? ((dy > 0 ? row + 1 : row) - y0) / dy : INFINITY;

    bool changed = step(grid, col, row, tile);
    /* Counting the steps down, rather than comparing against the end cell,
       guarantees this ends there even if rounding reorders two crossings. */
    while (col_steps > 0 || row_steps > 0) {
        if (row_steps == 0 || (col_steps > 0 && next_col < next_row)) {
            col += col_dir;
            col_steps--;
            next_col += 1 / fabs(dx);
        } else {
            row += row_dir;
            row_steps--;
            next_row += 1 / fabs(dy);
        }
        if (step(grid, col, row, tile))
            changed = true;
    }
    return changed;
}

void grid_fill_segment(Grid *grid, double x0, double y0, double x1, double y1, Tile tile)
{
    along_segment(grid, x0, y0, x1, y1, fill_if_empty, tile);
}

bool grid_clear_segment(Grid *grid, double x0, double y0, double x1, double y1)
{
    return along_segment(grid, x0, y0, x1, y1, clear_if_belt, (Tile){.kind = TILE_EMPTY});
}

bool grid_rotate_belt(Grid *grid, int col, int row)
{
    Tile tile = grid_get(grid, col, row);
    if (tile.kind != TILE_BELT)
        return false;

    tile.direction = (Direction)((tile.direction + 1) % 4);
    return grid_set(grid, col, row, tile);
}
