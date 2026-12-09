#include "parts.h"

#include <stdlib.h>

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

/* Finds the places parts could come to a belt from: each belt that carries
   parts onto it and each source beside it. Returns how many there are. */
static int ways_back(const Grid *grid, Part belt, Part from[4])
{
    int count = 0;
    for (int direction = DIR_RIGHT; direction <= DIR_UP; direction++) {
        Part behind = {.col = belt.col - COL_STEP[direction], .row = belt.row - ROW_STEP[direction]}, to;
        Tile tile = grid_get(grid, behind.col, behind.row);
        bool sends_this_way = tile.kind == TILE_SOURCE ||
                              (tile.kind == TILE_BELT && tile.direction == (Direction)direction);
        if (sends_this_way && way_towards(grid, behind, (Direction)direction, false, &to))
            from[count++] = behind;
    }
    return count;
}

static int index_of(const Grid *grid, Part cell)
{
    return cell.row * grid->cols + cell.col;
}

static Part cell_at(const Grid *grid, int index)
{
    return (Part){.col = index % grid->cols, .row = index / grid->cols};
}

/* Whether a cell can have a part moved back to it: it is a belt or a source
   and no part is on it. */
static bool has_room(const Parts *parts, const Grid *grid, Part cell)
{
    TileKind kind = grid_get(grid, cell.col, cell.row).kind;
    return (kind == TILE_BELT || kind == TILE_SOURCE) && !any_on(parts->items, parts->count, cell);
}

/* Finds the nearest place behind a stranded part that has room for a part,
   going back cell by cell from the part's own by the belts as they were
   before. Returns the index of its cell, or -1 if there is none. For that
   cell and every cell gone over to reach it, nearer[] is left holding the
   index of the cell it was reached from, one nearer the part.

   nearer[] and queue[] each have room for an index for every cell. */
static int room_behind(const Parts *parts, const Grid *before, const Grid *grid, Part part, int *nearer, int *queue)
{
    int cells = grid->cols * grid->rows;
    for (int i = 0; i < cells; i++)
        nearer[i] = -1;

    int start = index_of(grid, part);
    nearer[start] = start;
    queue[0] = start;
    for (int next = 0, end = 1; next < end; next++) {
        Part from[4];
        int count = ways_back(before, cell_at(grid, queue[next]), from);

        /* The cell the part came from goes first of those behind its own. */
        for (int i = 1; i < count && queue[next] == start; i++) {
            if (from[i].col == part.col + part.back_col && from[i].row == part.row + part.back_row) {
                Part came_from = from[i];
                from[i] = from[0];
                from[0] = came_from;
            }
        }

        for (int i = 0; i < count; i++) {
            int index = index_of(grid, from[i]);
            if (nearer[index] != -1)
                continue;
            nearer[index] = queue[next];
            if (has_room(parts, grid, from[i]))
                return index;
            queue[end++] = index;
        }
    }
    return -1;
}

/* Moves the parts on the way from a stranded part to the room found behind
   it each one place back, the furthest first, into the place the part before
   it has left, and the stranded part into the last. If another stranded part
   is on the way, on a cleared belt, that one gets the last place instead, so
   that it stays behind the part it was behind. Returns whether the stranded
   part itself was moved. */
static bool move_back(Parts *parts, const Grid *grid, Part *stranded, int room, const int *nearer)
{
    int start = index_of(grid, *stranded);
    Part free_place = cell_at(grid, room);
    for (int index = nearer[room]; index != start; index = nearer[index]) {
        Part cell = cell_at(grid, index);
        for (int i = 0; i < parts->count; i++) {
            Part *queued = &parts->items[i];
            if (queued->col != cell.col || queued->row != cell.row)
                continue;
            *queued = free_place;
            if (grid_get(grid, cell.col, cell.row).kind == TILE_EMPTY)
                return false;
            free_place = cell;
            break;
        }
    }
    *stranded = free_place;
    return true;
}

bool parts_move_stranded(Parts *parts, const Grid *before, const Grid *grid)
{
    /* Two lists with an index for every cell, for finding the way back.
       Without the memory for them the stranded parts have no way back, and
       go. */
    int *scratch = NULL;
    size_t cells = (size_t)grid->cols * (size_t)grid->rows;

    /* A part that has yet to move, or has nowhere to, is on no belt, so it
       keeps no place from another. */
    for (int i = 0; i < parts->count; i++) {
        Part *part = &parts->items[i];
        if (grid_get(grid, part->col, part->row).kind != TILE_EMPTY)
            continue;
        if (!scratch && !(scratch = malloc(2 * cells * sizeof *scratch)))
            break;

        /* Room that goes to a stranded part behind this one leaves this one
           to look again. */
        int room;
        do {
            room = room_behind(parts, before, grid, *part, scratch, scratch + cells);
        } while (room != -1 && !move_back(parts, grid, part, room, scratch));
    }
    bool changed = scratch != NULL;
    free(scratch);

    /* Those still stranded leave the grid, the rest packed down over them. */
    int kept = 0;
    for (int i = 0; i < parts->count; i++) {
        Part part = parts->items[i];
        if (grid_get(grid, part.col, part.row).kind != TILE_EMPTY)
            parts->items[kept++] = part;
    }
    changed = changed || kept != parts->count;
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
