#include "layout.h"

#include <ctype.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* What each tile is written as, for reading pictures and for writing them. */
static const struct {
    char symbol;
    Tile tile;
} SYMBOLS[] = {
    {'.', {.kind = TILE_EMPTY}},
    {'S', {.kind = TILE_SOURCE}},
    {'B', {.kind = TILE_BIN}},
    {'>', {TILE_BELT, DIR_RIGHT}},
    {'v', {TILE_BELT, DIR_DOWN}},
    {'<', {TILE_BELT, DIR_LEFT}},
    {'^', {TILE_BELT, DIR_UP}},
};
#define SYMBOL_COUNT (sizeof SYMBOLS / sizeof SYMBOLS[0])

static bool tile_for(char symbol, Tile *tile)
{
    for (size_t i = 0; i < SYMBOL_COUNT; i++) {
        if (SYMBOLS[i].symbol == symbol) {
            *tile = SYMBOLS[i].tile;
            return true;
        }
    }
    return false;
}

static char symbol_for(Tile tile)
{
    for (size_t i = 0; i < SYMBOL_COUNT; i++) {
        /* Only a belt's direction means anything. */
        if (SYMBOLS[i].tile.kind == tile.kind &&
            (tile.kind != TILE_BELT || SYMBOLS[i].tile.direction == tile.direction))
            return SYMBOLS[i].symbol;
    }
    return '.';
}

/* How many cells the line starting here holds: its length without the line
   ending or any spaces trailing it. */
static size_t row_width(const char *line)
{
    size_t width = strcspn(line, "\n");
    while (width > 0 && strchr(" \t\r", line[width - 1]))
        width--;
    return width;
}

static const char *next_line(const char *line)
{
    line += strcspn(line, "\n");
    return *line ? line + 1 : line;
}

bool layout_place(Grid *grid, const char *text, char *error, size_t error_size)
{
    size_t cols = 0;
    size_t rows = 0;
    for (const char *line = text; row_width(line) > 0; line = next_line(line)) {
        size_t width = row_width(line);
        if (rows == 0) {
            cols = width;
        } else if (width != cols) {
            snprintf(error, error_size, "row %zu is %zu cells wide, but the rows above it are %zu", rows + 1, width,
                     cols);
            return false;
        }

        for (size_t col = 0; col < width; col++) {
            Tile tile;
            if (tile_for(line[col], &tile))
                continue;
            if (isprint((unsigned char)line[col]))
                snprintf(error, error_size, "row %zu, column %zu: '%c' is not a tile", rows + 1, col + 1, line[col]);
            else
                snprintf(error, error_size, "row %zu, column %zu: byte 0x%02x is not a tile", rows + 1, col + 1,
                         (unsigned char)line[col]);
            return false;
        }
        rows++;
    }

    if (rows == 0) {
        snprintf(error, error_size, "there is no layout before the first blank line");
        return false;
    }
    if (cols > (size_t)grid->cols || rows > (size_t)grid->rows) {
        snprintf(error, error_size, "the layout is %zu x %zu, but the grid is only %d x %d", cols, rows, grid->cols,
                 grid->rows);
        return false;
    }

    int first_col = (grid->cols - (int)cols) / 2;
    int first_row = (grid->rows - (int)rows) / 2;
    const char *line = text;
    for (int row = 0; row < (int)rows; row++, line = next_line(line)) {
        for (int col = 0; col < (int)cols; col++) {
            Tile tile;
            tile_for(line[col], &tile);
            grid_set(grid, first_col + col, first_row + row, tile);
        }
    }
    return true;
}

/* Along one side of a grid this many cells long, with something on the cells
   from first to last: where the shortest stretch starts that covers those
   cells and is where layout_place puts a picture of its length, and how long
   it is. layout_place leaves as many cells before a picture as after it, or
   one fewer. */
static void middle_stretch(int size, int first, int last, int *start, int *length)
{
    int after = size - 1 - last;
    int before = first < after ? first : after;
    *start = before;
    *length = size - 2 * before - (after > before ? 1 : 0);
}

char *layout_picture(const Grid *grid)
{
    /* The cells that hold something lie within these rows and columns. With
       nothing on the grid, the picture is of the cell layout_place puts a
       single cell on. */
    int first_col = (grid->cols - 1) / 2, last_col = first_col;
    int first_row = (grid->rows - 1) / 2, last_row = first_row;
    bool found = false;
    for (int row = 0; row < grid->rows; row++) {
        for (int col = 0; col < grid->cols; col++) {
            if (grid_get(grid, col, row).kind == TILE_EMPTY)
                continue;
            if (!found || col < first_col)
                first_col = col;
            if (!found || col > last_col)
                last_col = col;
            if (!found)
                first_row = row;
            last_row = row;
            found = true;
        }
    }

    int left, top, cols, rows;
    middle_stretch(grid->cols, first_col, last_col, &left, &cols);
    middle_stretch(grid->rows, first_row, last_row, &top, &rows);

    char *picture = malloc((size_t)rows * ((size_t)cols + 1) + 1);
    if (!picture)
        return NULL;

    char *end = picture;
    for (int row = 0; row < rows; row++) {
        for (int col = 0; col < cols; col++)
            *end++ = symbol_for(grid_get(grid, left + col, top + row));
        *end++ = '\n';
    }
    *end = '\0';
    return picture;
}
