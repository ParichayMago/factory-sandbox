#include "parts.h"

static const int COL_STEP[] = {[DIR_RIGHT] = 1, [DIR_DOWN] = 0, [DIR_LEFT] = -1, [DIR_UP] = 0};
static const int ROW_STEP[] = {[DIR_RIGHT] = 0, [DIR_DOWN] = 1, [DIR_LEFT] = 0, [DIR_UP] = -1};

static Direction opposite(Direction direction)
{
    return (Direction)((direction + 2) % 4);
}

/* Finds the next cell in a direction from a part, if that cell would have the
   part: a belt that doesn't point back the way the part came, or a bin if
   bins are allowed. */
static bool way_towards(const Grid *grid, Part from, Direction direction, bool into_bins, Part *to)
{
    *to = (Part){from.col + COL_STEP[direction], from.row + ROW_STEP[direction]};
    Tile next = grid_get(grid, to->col, to->row);
    if (next.kind == TILE_BELT)
        return next.direction != opposite(direction);
    return next.kind == TILE_BIN && into_bins;
}

static bool leads_to_a_bin(const Grid *grid, Part belt);

/* Finds the cell a part on a source or a belt goes to next, if the grid gives
   it one. Other parts are not looked at. */
static bool way_on(const Grid *grid, Part from, Part *to)
{
    Tile under = grid_get(grid, from.col, from.row);
    switch (under.kind) {
    case TILE_SOURCE:
        /* Only belts carry parts, so a bin right beside the source gets none.
           And only a belt that leads to a bin will do, so that a source sends
           nothing towards a gap. */
        for (int direction = DIR_RIGHT; direction <= DIR_UP; direction++) {
            if (way_towards(grid, from, (Direction)direction, false, to) && leads_to_a_bin(grid, *to))
                return true;
        }
        return false;
    case TILE_BELT:
        return way_towards(grid, from, under.direction, true, to);
    case TILE_BIN:
    case TILE_EMPTY:
        break;
    }
    return false;
}

/* Whether a part on this belt would be carried to a bin by the belts as they
   are, rather than stop short of one or go round in circles for ever. */
static bool leads_to_a_bin(const Grid *grid, Part belt)
{
    /* Where a part is settles where it goes next, so a part that hasn't got
       to a bin after a step for every cell is going round in circles. */
    for (int steps = grid->cols * grid->rows; steps > 0; steps--) {
        if (!way_on(grid, belt, &belt))
            return false;
        if (grid_get(grid, belt.col, belt.row).kind == TILE_BIN)
            return true;
    }
    return false;
}

/* Whether any of count parts is on a cell. */
static bool any_on(const Part *items, int count, Part cell)
{
    for (int i = 0; i < count; i++) {
        if (items[i].col == cell.col && items[i].row == cell.row)
            return true;
    }
    return false;
}

void parts_clear(Parts *parts, const Grid *grid)
{
    for (int i = 0; i < parts->count; i++) {
        if (grid_get(grid, parts->items[i].col, parts->items[i].row).kind == TILE_BIN)
            parts->binned++;
    }
    parts->count = 0;
}

bool parts_feed(Parts *parts, const Grid *grid)
{
    bool fed = false;
    for (int row = 0; row < grid->rows; row++) {
        for (int col = 0; col < grid->cols; col++) {
            Part source = {col, row}, first_belt;
            if (grid_get(grid, col, row).kind != TILE_SOURCE || !way_on(grid, source, &first_belt))
                continue;
            if (any_on(parts->items, parts->count, source) || parts->count == parts->room)
                continue;
            parts->items[parts->count++] = source;
            fed = true;
        }
    }
    return fed;
}

bool parts_step(Parts *parts, const Grid *grid)
{
    bool changed = false;

    /* Parts that stay on the grid are packed down over those that leave it. */
    int kept = 0;
    for (int i = 0; i < parts->count; i++) {
        Part part = parts->items[i];
        TileKind under = grid_get(grid, part.col, part.row).kind;
        if (under == TILE_BIN || under == TILE_EMPTY) {
            if (under == TILE_BIN)
                parts->binned++;
            changed = true;
            continue;
        }

        /* The cell ahead must be clear of the parts already moved this step
           and of those still to move. The oldest going first, a part can
           follow straight into the cell the part ahead of it has just left. */
        Part to;
        if (way_on(grid, part, &to) && !any_on(parts->items, kept, to) &&
            !any_on(parts->items + i + 1, parts->count - i - 1, to)) {
            part = to;
            changed = true;
        }
        parts->items[kept++] = part;
    }
    parts->count = kept;
    return changed;
}
