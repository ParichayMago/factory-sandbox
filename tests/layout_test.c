#include <assert.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "grid.h"
#include "layout.h"

static char symbol_for(Tile tile)
{
    switch (tile.kind) {
    case TILE_EMPTY:
        return '.';
    case TILE_SOURCE:
        return 'S';
    case TILE_BIN:
        return 'B';
    case TILE_BELT:
        return ">v<^"[tile.direction];
    }
    return '?';
}

/* Checks the whole grid against a picture: one string per row, in the symbols
   layouts are written in. */
static void assert_grid(const Grid *grid, const char *const *picture)
{
    for (int row = 0; row < grid->rows; row++) {
        assert((int)strlen(picture[row]) == grid->cols);
        for (int col = 0; col < grid->cols; col++) {
            char actual = symbol_for(grid_get(grid, col, row));
            if (actual != picture[row][col]) {
                fprintf(stderr, "cell (%d, %d) is '%c' but should be '%c'\n", col, row, actual, picture[row][col]);
                assert(0);
            }
        }
    }
}

/* Places a layout on a fresh 7 x 5 grid and checks the result. */
static void check_placed(const char *text, const char *const *picture)
{
    char error[160];
    Grid *grid = grid_new(7, 5);
    if (!layout_place(grid, text, error, sizeof error)) {
        fprintf(stderr, "layout was refused: %s\n", error);
        assert(0);
    }
    assert_grid(grid, picture);
    grid_free(grid);
}

/* Checks a layout is refused for the given reason and leaves a grid that
   already holds a belt exactly as it was. */
static void check_refused(const char *text, const char *reason)
{
    char error[160] = "";
    Grid *grid = grid_new(7, 5);
    assert(grid_set(grid, 3, 2, (Tile){TILE_BELT, DIR_UP}));

    assert(!layout_place(grid, text, error, sizeof error));
    if (strcmp(error, reason) != 0) {
        fprintf(stderr, "refused with \"%s\" rather than \"%s\"\n", error, reason);
        assert(0);
    }
    assert_grid(grid, (const char *[]){
        ".......",
        ".......",
        "...^...",
        ".......",
        ".......",
    });
    grid_free(grid);
}

static void test_route_lands_in_the_middle_with_its_ends_and_directions(void)
{
    check_placed("S>>v.\n"
                 "...v.\n"
                 "...>B\n",
                 (const char *[]){
                     ".......",
                     ".S>>v..",
                     "....v..",
                     "....>B.",
                     ".......",
                 });
}

static void test_every_symbol_is_understood(void)
{
    check_placed("S>v<^B.\n", (const char *[]){
        ".......",
        ".......",
        "S>v<^B.",
        ".......",
        ".......",
    });
}

static void test_odd_space_is_left_right_and_below(void)
{
    check_placed("S>\n"
                 "^B\n",
                 (const char *[]){
                     ".......",
                     "..S>...",
                     "..^B...",
                     ".......",
                     ".......",
                 });
}

static void test_layout_can_fill_the_grid(void)
{
    const char *rows[] = {
        "S>>>>>v",
        "v<<<<<<",
        ">>>>>>v",
        "v<<<<<<",
        ">>>>>>B",
    };
    check_placed("S>>>>>v\nv<<<<<<\n>>>>>>v\nv<<<<<<\n>>>>>>B\n", rows);
}

static void test_notes_after_a_blank_line_are_ignored(void)
{
    const char *rows[] = {
        ".......",
        ".......",
        "..S>B..",
        ".......",
        ".......",
    };
    check_placed("S>B\n\nS = source, B = bin, arrows = conveyors, . = empty\n", rows);
    check_placed("S>B\n \t\n???\n", rows);
}

static void test_line_endings_and_trailing_spaces_do_not_matter(void)
{
    const char *rows[] = {
        ".......",
        "..S>v..",
        "....B..",
        ".......",
        ".......",
    };
    check_placed("S>v\n..B", rows);
    check_placed("S>v\r\n..B\r\n\r\nnotes\r\n", rows);
    check_placed("S>v  \n..B\t\n", rows);
}

static void test_only_the_covered_cells_change(void)
{
    char error[160];
    Grid *grid = grid_new(7, 5);
    assert(grid_set(grid, 0, 0, (Tile){TILE_BELT, DIR_LEFT}));
    assert(grid_set(grid, 3, 2, (Tile){TILE_BELT, DIR_UP}));
    assert(grid_set(grid, 5, 2, (Tile){TILE_BELT, DIR_UP}));

    assert(layout_place(grid, "S.B\n", error, sizeof error));

    assert_grid(grid, (const char *[]){
        "<......",
        ".......",
        "..S.B^.",
        ".......",
        ".......",
    });
    grid_free(grid);
}

static void test_malformed_layouts_are_refused(void)
{
    check_refused("", "there is no layout before the first blank line");
    check_refused("\nS>B\n", "there is no layout before the first blank line");
    check_refused("S>>\n.vB.\n", "row 2 is 4 cells wide, but the rows above it are 3");
    check_refused("S>>\n.B\n", "row 2 is 2 cells wide, but the rows above it are 3");
    check_refused("S>>\n.xB\n", "row 2, column 2: 'x' is not a tile");
    check_refused("S> B\n", "row 1, column 3: ' ' is not a tile");
    check_refused("S>\x01" "B\n", "row 1, column 3: byte 0x01 is not a tile");
}

static void test_layouts_larger_than_the_grid_are_refused(void)
{
    check_refused("S>>>>>>B\n", "the layout is 8 x 1, but the grid is only 7 x 5");
    check_refused("S\nv\nv\nv\nv\nB\n", "the layout is 1 x 6, but the grid is only 7 x 5");
}

/* Checks the picture of a grid loads back, on an empty grid of the same size,
   as the very same grid. */
static void check_picture_loads_back(const Grid *grid)
{
    char error[160];
    char *picture = layout_picture(grid);
    assert(picture);

    Grid *loaded = grid_new(grid->cols, grid->rows);
    if (!layout_place(loaded, picture, error, sizeof error)) {
        fprintf(stderr, "the picture was refused: %s\n%s", error, picture);
        assert(0);
    }
    for (int row = 0; row < grid->rows; row++) {
        for (int col = 0; col < grid->cols; col++) {
            char saved = symbol_for(grid_get(grid, col, row));
            char actual = symbol_for(grid_get(loaded, col, row));
            if (actual != saved) {
                fprintf(stderr, "cell (%d, %d) was '%c' but loads back as '%c' from\n%s", col, row, saved, actual,
                        picture);
                assert(0);
            }
        }
    }
    grid_free(loaded);
    free(picture);
}

/* Checks what a 7 x 5 grid, given one string per row, is written as, and that
   the picture loads back as that grid. */
static void check_picture(const char *const *rows, const char *expected)
{
    char error[160];
    char whole[7 * 5 + 5 + 1] = "";
    for (int row = 0; row < 5; row++) {
        strcat(whole, rows[row]);
        strcat(whole, "\n");
    }
    Grid *grid = grid_new(7, 5);
    assert(layout_place(grid, whole, error, sizeof error));

    char *picture = layout_picture(grid);
    assert(picture);
    if (strcmp(picture, expected) != 0) {
        fprintf(stderr, "the picture is\n%sbut should be\n%s", picture, expected);
        assert(0);
    }
    free(picture);

    check_picture_loads_back(grid);
    grid_free(grid);
}

static void test_picture_of_a_loaded_layout_is_the_layout(void)
{
    /* The picture in fixtures/line.txt, on a grid the size of the app's. */
    const char *route = "S>>v.\n"
                        "...v.\n"
                        "...>B\n";
    char error[160];
    Grid *grid = grid_new(20, 12);
    assert(layout_place(grid, route, error, sizeof error));

    char *picture = layout_picture(grid);
    assert(picture && strcmp(picture, route) == 0);
    free(picture);
    grid_free(grid);
}

static void test_picture_has_every_kind_of_tile(void)
{
    check_picture((const char *[]){
        ".......",
        ".......",
        "S>v<^B.",
        ".......",
        ".......",
    }, "S>v<^B\n");
}

static void test_picture_leaves_out_the_empty_cells_around_the_middle(void)
{
    check_picture((const char *[]){
        ".......",
        "..S>v..",
        "....B..",
        ".......",
        ".......",
    }, "S>v\n"
       "..B\n");
    check_picture((const char *[]){
        ".......",
        ".......",
        "...S...",
        ".......",
        ".......",
    }, "S\n");
}

static void test_picture_keeps_tiles_where_they_are_off_centre(void)
{
    /* Tiles nearer one side take empty columns on the other with them, so
       that the picture still lands on them. */
    check_picture((const char *[]){
        ".......",
        ".......",
        ".S>B...",
        ".......",
        ".......",
    }, "S>B.\n");
    check_picture((const char *[]){
        ".......",
        ".......",
        "....S>B",
        ".......",
        ".......",
    }, "....S>B\n");
    check_picture((const char *[]){
        "S......",
        "v......",
        "v......",
        "v......",
        ">>>>>>B",
    }, "S......\n"
       "v......\n"
       "v......\n"
       "v......\n"
       ">>>>>>B\n");
}

static void test_picture_of_an_empty_grid_is_one_empty_cell(void)
{
    check_picture((const char *[]){
        ".......",
        ".......",
        ".......",
        ".......",
        ".......",
    }, ".\n");

    Grid *grid = grid_new(20, 12);
    char *picture = layout_picture(grid);
    assert(picture && strcmp(picture, ".\n") == 0);
    free(picture);
    check_picture_loads_back(grid);
    grid_free(grid);
}

/* On grids with odd and even sides, the least there can be, and the app's
   size: two tiles on every pair of cells, the second replacing the first where
   the cells are the same. */
static void test_picture_loads_back_wherever_the_tiles_are(void)
{
    const int sizes[][2] = {{1, 1}, {2, 1}, {1, 2}, {2, 2}, {7, 5}, {6, 4}, {6, 5}, {20, 12}};
    for (size_t i = 0; i < sizeof sizes / sizeof sizes[0]; i++) {
        Grid *grid = grid_new(sizes[i][0], sizes[i][1]);
        int cells = grid->cols * grid->rows;
        for (int one = 0; one < cells; one++) {
            for (int other = 0; other < cells; other++) {
                assert(grid_set(grid, one % grid->cols, one / grid->cols, (Tile){.kind = TILE_SOURCE}));
                assert(grid_set(grid, other % grid->cols, other / grid->cols, (Tile){TILE_BELT, DIR_UP}));
                check_picture_loads_back(grid);
                assert(grid_set(grid, one % grid->cols, one / grid->cols, (Tile){.kind = TILE_EMPTY}));
                assert(grid_set(grid, other % grid->cols, other / grid->cols, (Tile){.kind = TILE_EMPTY}));
            }
        }
        grid_free(grid);
    }
}

int main(void)
{
    test_route_lands_in_the_middle_with_its_ends_and_directions();
    test_every_symbol_is_understood();
    test_odd_space_is_left_right_and_below();
    test_layout_can_fill_the_grid();
    test_notes_after_a_blank_line_are_ignored();
    test_line_endings_and_trailing_spaces_do_not_matter();
    test_only_the_covered_cells_change();
    test_malformed_layouts_are_refused();
    test_layouts_larger_than_the_grid_are_refused();
    test_picture_of_a_loaded_layout_is_the_layout();
    test_picture_has_every_kind_of_tile();
    test_picture_leaves_out_the_empty_cells_around_the_middle();
    test_picture_keeps_tiles_where_they_are_off_centre();
    test_picture_of_an_empty_grid_is_one_empty_cell();
    test_picture_loads_back_wherever_the_tiles_are();
    puts("layout_test: ok");
    return 0;
}
