#include "layout.h"

#include <ctype.h>
#include <stdio.h>
#include <string.h>

static bool tile_for(char symbol, Tile *tile)
{
    switch (symbol) {
    case '.':
        *tile = (Tile){.kind = TILE_EMPTY};
        return true;
    case 'S':
        *tile = (Tile){.kind = TILE_SOURCE};
        return true;
    case 'B':
        *tile = (Tile){.kind = TILE_BIN};
        return true;
    case '>':
        *tile = (Tile){TILE_BELT, DIR_RIGHT};
        return true;
    case 'v':
        *tile = (Tile){TILE_BELT, DIR_DOWN};
        return true;
    case '<':
        *tile = (Tile){TILE_BELT, DIR_LEFT};
        return true;
    case '^':
        *tile = (Tile){TILE_BELT, DIR_UP};
        return true;
    default:
        return false;
    }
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
