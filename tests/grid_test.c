#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "grid.h"

static const Tile BELT_RIGHT = {TILE_BELT, DIR_RIGHT};
static const Tile BELT_UP = {TILE_BELT, DIR_UP};
static const Tile SOURCE = {.kind = TILE_SOURCE};
static const Tile BIN = {.kind = TILE_BIN};

/* Checks which cells hold belts against a picture: one string per row, with
   'B' for a belt and '.' for an empty cell. */
static void assert_belts(const Grid *grid, const char *const *picture)
{
    for (int row = 0; row < grid->rows; row++) {
        assert((int)strlen(picture[row]) == grid->cols);
        for (int col = 0; col < grid->cols; col++) {
            TileKind expected = picture[row][col] == 'B' ? TILE_BELT : TILE_EMPTY;
            if (grid_get(grid, col, row).kind != expected) {
                fprintf(stderr, "cell (%d, %d) should be '%c'\n", col, row, picture[row][col]);
                assert(0);
            }
        }
    }
}

/* Lays a segment of belts on a fresh 5 x 4 grid and checks the result. */
static void check_segment(double x0, double y0, double x1, double y1, const char *const *picture)
{
    Grid *grid = grid_new(5, 4);
    grid_fill_segment(grid, x0, y0, x1, y1, BELT_RIGHT);
    assert_belts(grid, picture);
    grid_free(grid);
}

static void test_new_grid_is_empty(void)
{
    Grid *grid = grid_new(4, 3);
    assert(grid);
    assert(grid->cols == 4 && grid->rows == 3);
    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 4; col++)
            assert(grid_get(grid, col, row).kind == TILE_EMPTY);
    grid_free(grid);
}

static void test_rejects_non_positive_size(void)
{
    assert(grid_new(0, 3) == NULL);
    assert(grid_new(4, -1) == NULL);
}

static void test_copy_holds_the_same_tiles_and_is_a_grid_of_its_own(void)
{
    Grid *grid = grid_new(4, 3);
    assert(grid_set(grid, 0, 0, SOURCE));
    assert(grid_set(grid, 2, 1, BELT_UP));
    assert(grid_set(grid, 3, 2, BIN));

    Grid *copy = grid_copy(grid);
    assert(copy && copy != grid && copy->tiles != grid->tiles);
    assert(copy->cols == 4 && copy->rows == 3);
    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 4; col++) {
            assert(grid_get(copy, col, row).kind == grid_get(grid, col, row).kind);
            assert(grid_get(copy, col, row).direction == grid_get(grid, col, row).direction);
        }
    }

    /* Neither changes with the other. */
    assert(grid_set(grid, 2, 1, BELT_RIGHT));
    assert(grid_set(copy, 1, 1, BELT_RIGHT));
    assert(grid_get(copy, 2, 1).direction == DIR_UP);
    assert(grid_get(grid, 1, 1).kind == TILE_EMPTY);
    grid_free(copy);
    grid_free(grid);
}

static void test_placed_belt_stays_and_touches_no_other_cell(void)
{
    Grid *grid = grid_new(4, 3);
    assert(grid_set(grid, 3, 1, BELT_RIGHT));
    assert(grid_set(grid, 3, 1, BELT_RIGHT));

    for (int row = 0; row < 3; row++) {
        for (int col = 0; col < 4; col++) {
            TileKind expected = (col == 3 && row == 1) ? TILE_BELT : TILE_EMPTY;
            assert(grid_get(grid, col, row).kind == expected);
        }
    }
    grid_free(grid);
}

static void test_belt_keeps_its_direction(void)
{
    Grid *grid = grid_new(4, 3);
    assert(grid_set(grid, 0, 0, BELT_RIGHT));
    assert(grid_set(grid, 1, 2, BELT_UP));

    assert(grid_get(grid, 0, 0).kind == TILE_BELT);
    assert(grid_get(grid, 0, 0).direction == DIR_RIGHT);
    assert(grid_get(grid, 1, 2).kind == TILE_BELT);
    assert(grid_get(grid, 1, 2).direction == DIR_UP);
    grid_free(grid);
}

static void test_out_of_bounds_is_ignored(void)
{
    Grid *grid = grid_new(4, 3);
    assert(!grid_set(grid, -1, 0, BELT_RIGHT));
    assert(!grid_set(grid, 4, 0, BELT_RIGHT));
    assert(!grid_set(grid, 0, -1, BELT_RIGHT));
    assert(!grid_set(grid, 0, 3, BELT_RIGHT));
    assert(grid_get(grid, 4, 0).kind == TILE_EMPTY);

    for (int row = 0; row < 3; row++)
        for (int col = 0; col < 4; col++)
            assert(grid_get(grid, col, row).kind == TILE_EMPTY);
    grid_free(grid);
}

static void test_segment_within_one_cell_sets_that_cell(void)
{
    check_segment(2.2, 1.3, 2.9, 1.8, (const char *[]){
        ".....",
        "..B..",
        ".....",
        ".....",
    });
}

static void test_segment_fills_every_cell_between_its_ends(void)
{
    const char *row[] = {
        ".....",
        ".....",
        "BBBB.",
        ".....",
    };
    check_segment(0.5, 2.5, 3.5, 2.5, row);
    check_segment(3.5, 2.5, 0.5, 2.5, row);

    const char *column[] = {
        "...B.",
        "...B.",
        "...B.",
        "...B.",
    };
    check_segment(3.1, 0.9, 3.1, 3.2, column);
    check_segment(3.1, 3.2, 3.1, 0.9, column);
}

static void test_diagonal_segment_has_no_diagonal_gaps(void)
{
    const char *falling[] = {
        "BB...",
        ".BB..",
        "..BB.",
        ".....",
    };
    check_segment(0.5, 0.5, 3.5, 2.5, falling);
    check_segment(3.5, 2.5, 0.5, 0.5, falling);

    const char *rising[] = {
        "....B",
        "...BB",
        "..BB.",
        "..B..",
    };
    check_segment(2.5, 3.75, 4.5, 0.25, rising);
    check_segment(4.5, 0.25, 2.5, 3.75, rising);
}

static void test_segment_ignores_its_parts_outside_the_grid(void)
{
    check_segment(-3.5, 1.5, 1.5, 1.5, (const char *[]){
        ".....",
        "BB...",
        ".....",
        ".....",
    });
    check_segment(3.5, 2.5, 3.5, 40.5, (const char *[]){
        ".....",
        ".....",
        "...B.",
        "...B.",
    });
    check_segment(-2.5, -1.5, 7.5, -1.5, (const char *[]){
        ".....",
        ".....",
        ".....",
        ".....",
    });
}

static void test_segment_leaves_existing_belts_as_they_are(void)
{
    Grid *grid = grid_new(5, 4);
    assert(grid_set(grid, 2, 1, BELT_UP));

    grid_fill_segment(grid, 0.5, 1.5, 4.5, 1.5, BELT_RIGHT);

    assert_belts(grid, (const char *[]){
        ".....",
        "BBBBB",
        ".....",
        ".....",
    });
    for (int col = 0; col < 5; col++)
        assert(grid_get(grid, col, 1).direction == (col == 2 ? DIR_UP : DIR_RIGHT));
    grid_free(grid);
}

static void test_rotating_a_belt_turns_it_clockwise_and_comes_back_round(void)
{
    Grid *grid = grid_new(5, 4);
    assert(grid_set(grid, 1, 2, BELT_RIGHT));
    assert(grid_set(grid, 3, 2, BELT_RIGHT));

    const Direction turns[] = {DIR_DOWN, DIR_LEFT, DIR_UP, DIR_RIGHT, DIR_DOWN};
    for (size_t i = 0; i < sizeof turns / sizeof turns[0]; i++) {
        assert(grid_rotate_belt(grid, 1, 2));
        assert(grid_get(grid, 1, 2).kind == TILE_BELT);
        assert(grid_get(grid, 1, 2).direction == turns[i]);
    }
    assert(grid_get(grid, 3, 2).direction == DIR_RIGHT);
    grid_free(grid);
}

static void test_rotating_where_there_is_no_belt_does_nothing(void)
{
    Grid *grid = grid_new(5, 4);
    assert(!grid_rotate_belt(grid, 1, 2));
    assert(!grid_rotate_belt(grid, -1, 2));
    assert(!grid_rotate_belt(grid, 1, 4));
    assert_belts(grid, (const char *[]){
        ".....",
        ".....",
        ".....",
        ".....",
    });
    grid_free(grid);
}

static void test_sources_and_bins_are_not_laid_over_or_turned(void)
{
    Grid *grid = grid_new(5, 4);
    assert(grid_set(grid, 1, 1, SOURCE));
    assert(grid_set(grid, 3, 1, BIN));

    grid_fill_segment(grid, 0.5, 1.5, 4.5, 1.5, BELT_RIGHT);
    assert(!grid_rotate_belt(grid, 1, 1));
    assert(!grid_rotate_belt(grid, 3, 1));

    const TileKind row[] = {TILE_BELT, TILE_SOURCE, TILE_BELT, TILE_BIN, TILE_BELT};
    for (int col = 0; col < 5; col++)
        assert(grid_get(grid, col, 1).kind == row[col]);
    grid_free(grid);
}

static void test_clearing_a_segment_empties_the_belts_it_passes_through(void)
{
    Grid *grid = grid_new(5, 4);
    for (int row = 0; row < 4; row++)
        grid_fill_segment(grid, 0.5, row + 0.5, 4.5, row + 0.5, row == 1 ? BELT_UP : BELT_RIGHT);

    /* Along a row and round a corner, as a drag goes: only the cells passed
       through, with no diagonal gaps, and the belts left keep their direction. */
    assert(grid_clear_segment(grid, 1.5, 1.5, 3.5, 1.5));
    assert(grid_clear_segment(grid, 3.5, 1.5, 4.2, 3.9));
    assert_belts(grid, (const char *[]){
        "BBBBB",
        "B...B",
        "BBB.B",
        "BBB..",
    });
    for (int row = 0; row < 4; row++)
        for (int col = 0; col < 5; col++)
            if (grid_get(grid, col, row).kind == TILE_BELT)
                assert(grid_get(grid, col, row).direction == (row == 1 ? DIR_UP : DIR_RIGHT));

    /* Nothing of a cleared belt lingers: the cell takes a new belt as given. */
    grid_fill_segment(grid, 2.5, 1.5, 2.5, 1.5, BELT_RIGHT);
    assert(grid_get(grid, 2, 1).kind == TILE_BELT);
    assert(grid_get(grid, 2, 1).direction == DIR_RIGHT);
    grid_free(grid);
}

static void test_clearing_a_segment_within_one_cell_empties_that_cell(void)
{
    Grid *grid = grid_new(5, 4);
    grid_fill_segment(grid, 0.5, 2.5, 4.5, 2.5, BELT_RIGHT);

    assert(grid_clear_segment(grid, 2.2, 2.3, 2.8, 2.7));
    assert_belts(grid, (const char *[]){
        ".....",
        ".....",
        "BB.BB",
        ".....",
    });
    grid_free(grid);
}

static void test_clearing_a_segment_that_passes_no_belt_does_nothing(void)
{
    Grid *grid = grid_new(5, 4);
    grid_fill_segment(grid, 0.5, 2.5, 4.5, 2.5, BELT_RIGHT);

    assert(!grid_clear_segment(grid, 0.5, 1.5, 4.5, 1.5));
    /* Outside the grid, where there is nothing to clear. */
    assert(!grid_clear_segment(grid, -3.5, 4.5, 8.5, 4.5));
    assert(!grid_clear_segment(grid, 5.5, -2.5, 5.5, 6.5));
    assert_belts(grid, (const char *[]){
        ".....",
        ".....",
        "BBBBB",
        ".....",
    });

    /* A segment that starts and ends outside clears what it crosses inside. */
    assert(grid_clear_segment(grid, 1.5, -1.5, 1.5, 5.5));
    assert_belts(grid, (const char *[]){
        ".....",
        ".....",
        "B.BBB",
        ".....",
    });
    grid_free(grid);
}

static void test_clearing_a_segment_keeps_sources_and_bins(void)
{
    Grid *grid = grid_new(5, 4);
    assert(grid_set(grid, 0, 2, SOURCE));
    assert(grid_set(grid, 4, 2, BIN));
    grid_fill_segment(grid, 1.5, 2.5, 3.5, 2.5, BELT_RIGHT);

    assert(grid_clear_segment(grid, 0.5, 2.5, 4.5, 2.5));
    assert(!grid_clear_segment(grid, 0.5, 2.5, 4.5, 2.5));

    const TileKind row[] = {TILE_SOURCE, TILE_EMPTY, TILE_EMPTY, TILE_EMPTY, TILE_BIN};
    for (int col = 0; col < 5; col++)
        assert(grid_get(grid, col, 2).kind == row[col]);
    grid_free(grid);
}

static void test_clearing_belts_empties_their_cells(void)
{
    Grid *grid = grid_new(5, 4);
    grid_fill_segment(grid, 0.5, 0.5, 4.5, 3.5, BELT_RIGHT);
    assert(grid_set(grid, 4, 0, BELT_UP));
    assert(grid_rotate_belt(grid, 0, 0));

    grid_clear_belts(grid);

    assert_belts(grid, (const char *[]){
        ".....",
        ".....",
        ".....",
        ".....",
    });

    /* Nothing of a wiped belt lingers: the cell takes a new belt as given. */
    grid_fill_segment(grid, 0.5, 0.5, 0.5, 0.5, BELT_RIGHT);
    assert(grid_get(grid, 0, 0).kind == TILE_BELT);
    assert(grid_get(grid, 0, 0).direction == DIR_RIGHT);
    grid_free(grid);
}

static void test_clearing_belts_keeps_sources_and_bins(void)
{
    Grid *grid = grid_new(5, 4);
    assert(grid_set(grid, 0, 2, SOURCE));
    assert(grid_set(grid, 4, 2, BIN));
    grid_fill_segment(grid, 0.5, 2.5, 4.5, 2.5, BELT_RIGHT);

    grid_clear_belts(grid);

    for (int row = 0; row < 4; row++) {
        for (int col = 0; col < 5; col++) {
            TileKind expected = row != 2 ? TILE_EMPTY : col == 0 ? TILE_SOURCE : col == 4 ? TILE_BIN : TILE_EMPTY;
            assert(grid_get(grid, col, row).kind == expected);
        }
    }
    grid_free(grid);
}

int main(void)
{
    test_new_grid_is_empty();
    test_rejects_non_positive_size();
    test_copy_holds_the_same_tiles_and_is_a_grid_of_its_own();
    test_placed_belt_stays_and_touches_no_other_cell();
    test_belt_keeps_its_direction();
    test_out_of_bounds_is_ignored();
    test_segment_within_one_cell_sets_that_cell();
    test_segment_fills_every_cell_between_its_ends();
    test_diagonal_segment_has_no_diagonal_gaps();
    test_segment_ignores_its_parts_outside_the_grid();
    test_segment_leaves_existing_belts_as_they_are();
    test_rotating_a_belt_turns_it_clockwise_and_comes_back_round();
    test_rotating_where_there_is_no_belt_does_nothing();
    test_sources_and_bins_are_not_laid_over_or_turned();
    test_clearing_a_segment_empties_the_belts_it_passes_through();
    test_clearing_a_segment_within_one_cell_empties_that_cell();
    test_clearing_a_segment_that_passes_no_belt_does_nothing();
    test_clearing_a_segment_keeps_sources_and_bins();
    test_clearing_belts_empties_their_cells();
    test_clearing_belts_keeps_sources_and_bins();
    puts("grid_test: ok");
    return 0;
}
