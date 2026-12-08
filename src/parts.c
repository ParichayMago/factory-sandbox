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
    *to = (Part){.col = from.col + COL_STEP[direction], .row = from.row + ROW_STEP[direction]};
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

/* Finds the belt a part last stepped from, if it stepped from one that is
   still a belt and none of count parts is on it. */
static bool free_belt_behind(const Grid *grid, const Part *items, int count, Part part, Part *belt)
{
    if (part.back_col == 0 && part.back_row == 0)
        return false;

    *belt = (Part){.col = part.col + part.back_col, .row = part.row + part.back_row};
    return grid_get(grid, belt->col, belt->row).kind == TILE_BELT && !any_on(items, count, *belt);
}

/* Finds the belt nearest a cell that none of count parts is on, if there is
   one. Scanning row by row and keeping the first of those equally near
   settles which it is. */
static bool nearest_free_belt(const Grid *grid, const Part *items, int count, Part from, Part *belt)
{
    bool found = false;
    long nearest = 0;
    for (int row = 0; row < grid->rows; row++) {
        for (int col = 0; col < grid->cols; col++) {
            Part cell = {.col = col, .row = row};
            long across = col - from.col, down = row - from.row;
            long distance = across * across + down * down;
            if (grid_get(grid, col, row).kind != TILE_BELT || (found && distance >= nearest) ||
                any_on(items, count, cell))
                continue;
            *belt = cell;
            nearest = distance;
            found = true;
        }
    }
    return found;
}

bool parts_move_stranded(Parts *parts, const Grid *grid)
{
    bool changed = false;

    /* Each stranded part moves where it is in the list, so the parts stay
       oldest first. One that has yet to move, or has nowhere to, is on no
       belt, so it keeps no belt from another. */
    for (int i = 0; i < parts->count; i++) {
        Part *part = &parts->items[i];
        if (grid_get(grid, part->col, part->row).kind == TILE_EMPTY) {
            Part belt;
            if (free_belt_behind(grid, parts->items, parts->count, *part, &belt) ||
                nearest_free_belt(grid, parts->items, parts->count, *part, &belt))
                *part = belt;
            changed = true;
        }
    }

    /* Those still stranded leave the grid, the rest packed down over them. */
    int kept = 0;
    for (int i = 0; i < parts->count; i++) {
        Part part = parts->items[i];
        if (grid_get(grid, part.col, part.row).kind != TILE_EMPTY)
            parts->items[kept++] = part;
    }
    parts->count = kept;
    return changed;
}

bool parts_feed(Parts *parts, const Grid *grid)
{
    bool fed = false;
    for (int row = 0; row < grid->rows; row++) {
        for (int col = 0; col < grid->cols; col++) {
            Part source = {.col = col, .row = row}, first_belt;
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
            to.back_col = part.col - to.col;
            to.back_row = part.row - to.row;
            part = to;
            changed = true;
        }
        parts->items[kept++] = part;
    }
    parts->count = kept;
    return changed;
}
