#include <assert.h>
#include <stddef.h>
#include <stdio.h>
#include <string.h>

#include "grid.h"
#include "layout.h"
#include "parts.h"

#define COUNT(array) (sizeof(array) / sizeof *(array))

/* Parts with room for more than any grid here has cells. */
typedef struct {
    Parts parts;
    Part room[64];
} Line;

static void line_init(Line *line)
{
    line->parts = (Parts){.items = line->room, .room = (int)COUNT(line->room)};
}

/* Returns a grid exactly the size of a picture written as layouts are, every
   row ending in a newline. */
static Grid *grid_of(const char *picture)
{
    char error[160];
    int cols = (int)strcspn(picture, "\n");
    int rows = (int)strlen(picture) / (cols + 1);
    Grid *grid = grid_new(cols, rows);
    assert(grid);
    assert(cols * rows <= (int)COUNT(((Line *)0)->room));
    if (!layout_place(grid, picture, error, sizeof error)) {
        fprintf(stderr, "picture was refused: %s\n", error);
        assert(0);
    }
    return grid;
}

/* Puts a part straight onto a cell, as the youngest. */
static void put_part(Parts *parts, int col, int row)
{
    assert(parts->count < parts->room);
    parts->items[parts->count++] = (Part){col, row};
}

/* Checks where the parts are against a picture of the grid: a digit on every
   cell that has a part, 0 for the oldest and counting up, and '.' elsewhere. */
static void assert_parts(const Parts *parts, const Grid *grid, const char *picture)
{
    assert((int)strlen(picture) == (grid->cols + 1) * grid->rows);

    char actual[256];
    assert(strlen(picture) < sizeof actual);
    for (int row = 0; row < grid->rows; row++) {
        memset(actual + row * (grid->cols + 1), '.', (size_t)grid->cols);
        actual[row * (grid->cols + 1) + grid->cols] = '\n';
    }
    actual[strlen(picture)] = '\0';
    for (int i = 0; i < parts->count; i++) {
        Part part = parts->items[i];
        assert(grid_contains(grid, part.col, part.row));
        char *cell = &actual[part.row * (grid->cols + 1) + part.col];
        assert(*cell == '.'); /* no two parts on one cell */
        *cell = (char)('0' + i);
    }

    if (strcmp(actual, picture) != 0) {
        fprintf(stderr, "the parts are at\n%sbut should be at\n%s", actual, picture);
        assert(0);
    }
}

/* Checks no part moves however often they are stepped. */
static void assert_stuck(Parts *parts, const Grid *grid, const char *picture)
{
    for (int i = 0; i < 3; i++) {
        assert(!parts_step(parts, grid));
        assert_parts(parts, grid, picture);
    }
}

/* Checks a part put on a cell of a grid takes each of its next steps to the
   next of these pictures. */
static void check_steps_from(const char *grid_picture, int col, int row, const char *const *pictures, size_t count)
{
    Grid *grid = grid_of(grid_picture);
    Line line;
    line_init(&line);
    put_part(&line.parts, col, row);
    for (size_t i = 0; i < count; i++) {
        assert(parts_step(&line.parts, grid));
        assert_parts(&line.parts, grid, pictures[i]);
    }
    grid_free(grid);
}

/* Checks a part put on a cell of a grid, where the picture has it, never
   moves from there. */
static void check_stuck_on(const char *grid_picture, int col, int row, const char *picture)
{
    Grid *grid = grid_of(grid_picture);
    Line line;
    line_init(&line);
    put_part(&line.parts, col, row);
    assert_stuck(&line.parts, grid, picture);
    grid_free(grid);
}

static void test_no_parts_means_nothing_to_step(void)
{
    Grid *grid = grid_of("S>B\n");
    Line line;
    line_init(&line);
    assert(!parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "...\n");
    grid_free(grid);
}

static void test_feeding_puts_a_part_on_the_source(void)
{
    Grid *grid = grid_of("....\n"
                         "B<S.\n");
    Line line;
    line_init(&line);
    assert(parts_feed(&line.parts, grid));
    assert_parts(&line.parts, grid, "....\n"
                                    "..0.\n");
    grid_free(grid);
}

static void test_feeding_needs_belts_that_lead_from_a_source_to_a_bin(void)
{
    const char *const routes[] = {
        "S>B\n",
        "B<S\n",
        "S>v\n.B<\n",
        /* A belt that leads nowhere beside one that leads to the bin. */
        "S>.\nv..\nB..\n",
        /* As long as a route can be: through every cell of the grid. */
        "S>>>v\nv<<<<\n>>>>B\n",
    };
    for (size_t i = 0; i < COUNT(routes); i++) {
        Grid *grid = grid_of(routes[i]);
        Line line;
        line_init(&line);
        assert(parts_feed(&line.parts, grid));
        assert(line.parts.count == 1);
        grid_free(grid);
    }

    const char *const not_routes[] = {
        /* No source. */
        ">>B\n",
        /* No belt to take the part, though the bin may be right there. */
        "S..B\n",
        "SB\n",
        /* Belts that stop short of the bin, or miss it. */
        "S>.B\n",
        "S>>.\n...B\n",
        "S>>>\n",
        /* Belts that lead back into a source, or into each other. */
        "S>S\n",
        "S><B\n",
        /* Belts that go round in circles, bin or no bin. */
        "S>v\n.^<\n",
        "S>vB\n.^<.\n",
    };
    for (size_t i = 0; i < COUNT(not_routes); i++) {
        Grid *grid = grid_of(not_routes[i]);
        Line line;
        line_init(&line);
        assert(!parts_feed(&line.parts, grid));
        assert(line.parts.count == 0);
        grid_free(grid);
    }
}

static void test_feeding_starts_once_a_route_is_completed(void)
{
    Grid *grid = grid_of("S>.B\n");
    Line line;
    line_init(&line);
    assert(!parts_feed(&line.parts, grid));

    assert(grid_set(grid, 2, 0, (Tile){TILE_BELT, DIR_RIGHT}));
    assert(parts_feed(&line.parts, grid));
    assert_parts(&line.parts, grid, "0...\n");
    grid_free(grid);
}

static void test_every_source_with_a_route_is_fed(void)
{
    Grid *grid = grid_of("B<S\n"
                         "S>B\n"
                         "S>.\n");
    Line line;
    line_init(&line);
    assert(parts_feed(&line.parts, grid));
    assert_parts(&line.parts, grid, "..0\n"
                                    "1..\n"
                                    "...\n");
    grid_free(grid);
}

static void test_source_is_not_fed_while_a_part_is_still_on_it(void)
{
    Grid *grid = grid_of("S>>B\n");
    Line line;
    line_init(&line);
    assert(parts_feed(&line.parts, grid));
    assert(!parts_feed(&line.parts, grid));
    assert_parts(&line.parts, grid, "0...\n");

    /* Once the part has stepped off, the next can follow it. */
    assert(parts_step(&line.parts, grid));
    assert(parts_feed(&line.parts, grid));
    assert_parts(&line.parts, grid, "10..\n");
    grid_free(grid);
}

static void test_part_follows_the_route_a_cell_at_a_time_into_the_bin(void)
{
    const char *route = "S>>v.\n"
                        "...v.\n"
                        "...>B\n";
    check_steps_from(route, 0, 0, (const char *[]){
        ".0...\n.....\n.....\n",
        "..0..\n.....\n.....\n",
        "...0.\n.....\n.....\n",
        ".....\n...0.\n.....\n",
        ".....\n.....\n...0.\n",
        ".....\n.....\n....0\n",
        /* The bin holds it for one step, then it is gone. */
        ".....\n.....\n.....\n",
    }, 7);
}

static void test_belts_carry_a_part_every_way(void)
{
    const char *route = "v<<S\n"
                        "v.B.\n"
                        ">>^.\n";
    check_steps_from(route, 3, 0, (const char *[]){
        "..0.\n....\n....\n",
        ".0..\n....\n....\n",
        "0...\n....\n....\n",
        "....\n0...\n....\n",
        "....\n....\n0...\n",
        "....\n....\n.0..\n",
        "....\n....\n..0.\n",
        "....\n..0.\n....\n",
    }, 8);
}

static void test_source_hands_a_part_to_a_belt_on_any_side(void)
{
    check_steps_from("S>B\n", 0, 0, (const char *[]){".0.\n"}, 1);
    check_steps_from("S\nv\nB\n", 0, 0, (const char *[]){".\n0\n.\n"}, 1);
    check_steps_from("B<S\n", 2, 0, (const char *[]){".0.\n"}, 1);
    check_steps_from("B\n^\nS\n", 0, 2, (const char *[]){".\n0\n.\n"}, 1);
    /* A belt beside the source need not point away from it. */
    check_steps_from("Sv\n.B\n", 0, 0, (const char *[]){".0\n..\n"}, 1);
    check_steps_from(".S\nB<\n", 1, 0, (const char *[]){"..\n.0\n"}, 1);
}

static void test_source_tries_right_then_down_then_left_then_up(void)
{
    check_steps_from("..B..\n..^..\nB<S>B\n..v..\n..B..\n", 2, 2,
                     (const char *[]){".....\n.....\n...0.\n.....\n.....\n"}, 1);
    check_steps_from("..B..\n..^..\nB<S..\n..v..\n..B..\n", 2, 2,
                     (const char *[]){".....\n.....\n.....\n..0..\n.....\n"}, 1);
    check_steps_from("..B..\n..^..\nB<S..\n.....\n.....\n", 2, 2,
                     (const char *[]){".....\n.....\n.0...\n.....\n.....\n"}, 1);
    check_steps_from("..B..\n..^..\n..S..\n.....\n.....\n", 2, 2,
                     (const char *[]){".....\n..0..\n.....\n.....\n.....\n"}, 1);
    /* A belt pointing back at the source is passed over for the next. */
    check_steps_from("..B..\n..^..\nB<S<.\n..^..\n.....\n", 2, 2,
                     (const char *[]){".....\n.....\n.0...\n.....\n.....\n"}, 1);
}

static void test_source_holds_a_part_while_it_has_no_route(void)
{
    /* No belt to take the part, though the bin may be right there. */
    check_stuck_on("...\n.S.\n...\n", 1, 1, "...\n.0.\n...\n");
    check_stuck_on("S\n", 0, 0, "0\n");
    check_stuck_on("SB\n", 0, 0, "0.\n");
    /* Belts that point back at the source, or only touch its corners. */
    check_stuck_on(".v.\n>S<\n.^.\n", 1, 1, "...\n.0.\n...\n");
    check_stuck_on(">.v\n.S.\n^.<\n", 1, 1, "...\n.0.\n...\n");
    /* Belts that would take the part, but not to a bin. */
    check_stuck_on("S>.B\n", 0, 0, "0...\n");
    check_stuck_on("S>>>\n", 0, 0, "0...\n");
    check_stuck_on("S>v\n.^<\n", 0, 0, "0..\n...\n");
}

static void test_source_passes_over_a_belt_that_does_not_lead_to_a_bin(void)
{
    check_steps_from("S>.\nv..\nB..\n", 0, 0, (const char *[]){"...\n0..\n...\n"}, 1);
    check_steps_from("S>v\nv^<\nB..\n", 0, 0, (const char *[]){"...\n0..\n...\n"}, 1);
}

static void test_source_lets_its_part_go_once_the_route_is_mended(void)
{
    Grid *grid = grid_of("S>>>B\n");
    Line line;
    line_init(&line);
    assert(parts_feed(&line.parts, grid));
    assert(parts_step(&line.parts, grid));
    assert(parts_step(&line.parts, grid));
    assert(parts_feed(&line.parts, grid));
    assert_parts(&line.parts, grid, "1.0..\n");

    /* The route is broken ahead of both. The part on the belts goes as far
       as it can; the part on the source stays there. */
    assert(grid_set(grid, 3, 0, (Tile){.kind = TILE_EMPTY}));
    assert_stuck(&line.parts, grid, "1.0..\n");
    assert(!parts_feed(&line.parts, grid));

    /* Mended, both go on. */
    assert(grid_set(grid, 3, 0, (Tile){TILE_BELT, DIR_RIGHT}));
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, ".1.0.\n");
    grid_free(grid);
}

static void test_part_stops_where_the_belts_run_out(void)
{
    check_stuck_on("S>.B\n", 1, 0, ".0..\n");
    /* At the edge of the grid. */
    check_stuck_on(">\n", 0, 0, "0\n");
    check_stuck_on("v\n", 0, 0, "0\n");
    check_stuck_on("<\n", 0, 0, "0\n");
    check_stuck_on("^\n", 0, 0, "0\n");
    /* Against a source: parts only ever come out of one. */
    check_stuck_on(">S\n", 0, 0, "0.\n");
}

static void test_part_does_not_move_onto_a_belt_pointing_back_at_it(void)
{
    check_stuck_on("><B\n", 0, 0, "0..\n");
    check_stuck_on("v\n^\n", 0, 0, "0\n.\n");
}

static void test_part_goes_round_a_loop_for_as_long_as_it_is_stepped(void)
{
    const char *loop = ">v\n"
                       "^<\n";
    check_steps_from(loop, 0, 0, (const char *[]){
        ".0\n..\n",
        "..\n.0\n",
        "..\n0.\n",
        "0.\n..\n",
        ".0\n..\n",
        "..\n.0\n",
        "..\n0.\n",
        "0.\n..\n",
        ".0\n..\n",
    }, 9);
}

static void test_stopped_part_goes_on_once_there_is_a_way(void)
{
    Grid *grid = grid_of("S>.B\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 1, 0);
    assert_stuck(&line.parts, grid, ".0..\n");

    /* A belt laid in the gap carries it on. */
    assert(grid_set(grid, 2, 0, (Tile){TILE_BELT, DIR_RIGHT}));
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "..0.\n");
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "...0\n");
    grid_free(grid);
}

static void test_part_goes_the_way_its_belt_points_when_it_steps(void)
{
    Grid *grid = grid_of("S>>B\n"
                         ".>>.\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 1, 0);

    /* Turning the belt under the part sends it another way. */
    assert(grid_rotate_belt(grid, 1, 0));
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "....\n.0..\n");
    assert(parts_step(&line.parts, grid));
    assert_stuck(&line.parts, grid, "....\n..0.\n");
    grid_free(grid);
}

static void test_parts_whose_belts_are_wiped_leave_the_grid(void)
{
    Grid *grid = grid_of("S>>B\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 3, 0);
    put_part(&line.parts, 2, 0);
    put_part(&line.parts, 1, 0);
    put_part(&line.parts, 0, 0);

    /* The part on the source is left, with no belt to take it. */
    grid_clear_belts(grid);
    assert(parts_step(&line.parts, grid));
    assert_stuck(&line.parts, grid, "0...\n");
    grid_free(grid);
}

static void test_clearing_takes_every_part_off(void)
{
    Grid *grid = grid_of("S>>B\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 2, 0);
    put_part(&line.parts, 0, 0);

    parts_clear(&line.parts, grid);
    assert_parts(&line.parts, grid, "....\n");
    assert(!parts_step(&line.parts, grid));
    grid_free(grid);
}

static void test_a_part_is_binned_when_the_bin_takes_it(void)
{
    Grid *grid = grid_of("S>B\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 1, 0);

    /* Not on its way to the bin, nor while the bin holds it. */
    assert(line.parts.binned == 0);
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "..0\n");
    assert(line.parts.binned == 0);

    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "...\n");
    assert(line.parts.binned == 1);

    /* Once, however often the empty line is stepped. */
    assert(!parts_step(&line.parts, grid));
    assert(line.parts.binned == 1);
    grid_free(grid);
}

static void test_parts_taken_by_any_bin_add_to_the_one_count(void)
{
    Grid *grid = grid_of("B<.>B\n");
    Line line;
    line_init(&line);
    line.parts.binned = 5;
    put_part(&line.parts, 1, 0);
    put_part(&line.parts, 3, 0);

    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "0...1\n");
    assert(line.parts.binned == 5);
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, ".....\n");
    assert(line.parts.binned == 7);
    grid_free(grid);
}

static void test_parts_that_leave_the_grid_any_other_way_are_not_binned(void)
{
    Grid *grid = grid_of("S>>B\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 2, 0);
    put_part(&line.parts, 1, 0);

    /* Dropped where their belts were wiped. */
    grid_clear_belts(grid);
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "....\n");
    assert(line.parts.binned == 0);

    grid_free(grid);

    /* Cleared off a source or a belt, which leaves the count as it was. */
    grid = grid_of("S>>B\n");
    line.parts.binned = 3;
    put_part(&line.parts, 1, 0);
    put_part(&line.parts, 0, 0);
    parts_clear(&line.parts, grid);
    assert(!parts_step(&line.parts, grid));
    assert(line.parts.binned == 3);
    grid_free(grid);
}

static void test_a_part_cleared_off_a_bin_is_binned(void)
{
    Grid *grid = grid_of("S>>B\n");
    Line line;
    line_init(&line);
    line.parts.binned = 3;
    put_part(&line.parts, 3, 0);
    put_part(&line.parts, 2, 0);

    /* The bin has the one on it already, though not yet the one behind. */
    parts_clear(&line.parts, grid);
    assert_parts(&line.parts, grid, "....\n");
    assert(line.parts.binned == 4);
    assert(!parts_step(&line.parts, grid));
    assert(line.parts.binned == 4);
    grid_free(grid);
}

static void test_parts_fed_every_other_step_travel_two_cells_apart(void)
{
    Grid *grid = grid_of("S>>v.\n"
                         "...v.\n"
                         "...>B\n");
    Line line;
    line_init(&line);

    /* How the line looks after each step, a part being fed in on the first
       step and every second one after it. The oldest part is always 0, so
       the numbers shift down when the bin has taken one. */
    const char *const steps[] = {
        "0....\n.....\n.....\n",
        ".0...\n.....\n.....\n",
        "1.0..\n.....\n.....\n",
        ".1.0.\n.....\n.....\n",
        "2.1..\n...0.\n.....\n",
        ".2.1.\n.....\n...0.\n",
        "3.2..\n...1.\n....0\n",
        ".2.1.\n.....\n...0.\n",
        "3.2..\n...1.\n....0\n",
        ".2.1.\n.....\n...0.\n",
    };
    /* How many parts have been binned after each step: one more each time
       a part that was on the bin is gone. */
    const int binned[] = {0, 0, 0, 0, 0, 0, 0, 1, 1, 2};
    assert(COUNT(binned) == COUNT(steps));
    for (size_t i = 0; i < COUNT(steps); i++) {
        parts_step(&line.parts, grid);
        if (i % 2 == 0)
            assert(parts_feed(&line.parts, grid));
        assert_parts(&line.parts, grid, steps[i]);
        assert(line.parts.binned == binned[i]);
    }
    grid_free(grid);
}

static void test_parts_queue_one_to_a_cell_behind_a_stopped_part(void)
{
    Grid *grid = grid_of(">>>>.B\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 2, 0);
    put_part(&line.parts, 0, 0);

    /* The first stops at the gap and the second closes up behind it. */
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, ".1.0..\n");
    assert(parts_step(&line.parts, grid));
    assert_stuck(&line.parts, grid, "..10..\n");

    /* With the gap filled they set off together, and reach the bin a step
       apart. */
    assert(grid_set(grid, 4, 0, (Tile){TILE_BELT, DIR_RIGHT}));
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "...10.\n");
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "....10\n");
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, ".....0\n");
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "......\n");
    grid_free(grid);
}

static void test_part_on_a_source_waits_for_its_belt_to_clear(void)
{
    /* The source's belt is the one to its right. With a younger part still
       on it, the part on the source waits rather than take the belt below,
       though that leads to a bin too. */
    Grid *grid = grid_of("S>B\n"
                         "v..\n"
                         "B..\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 0, 0);
    put_part(&line.parts, 1, 0);

    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "0.1\n...\n...\n");
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, ".0.\n...\n...\n");
    grid_free(grid);
}

static void test_parts_where_two_lines_meet_take_turns(void)
{
    Grid *grid = grid_of(">v<\n"
                         ".B.\n");
    Line line;
    line_init(&line);
    put_part(&line.parts, 0, 0);
    put_part(&line.parts, 2, 0);

    /* The older part goes first and the younger waits for the cell. */
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, ".01\n...\n");
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, ".1.\n.0.\n");
    assert(parts_step(&line.parts, grid));
    assert_parts(&line.parts, grid, "...\n.0.\n");
    grid_free(grid);
}

int main(void)
{
    test_no_parts_means_nothing_to_step();
    test_feeding_puts_a_part_on_the_source();
    test_feeding_needs_belts_that_lead_from_a_source_to_a_bin();
    test_feeding_starts_once_a_route_is_completed();
    test_every_source_with_a_route_is_fed();
    test_source_is_not_fed_while_a_part_is_still_on_it();
    test_part_follows_the_route_a_cell_at_a_time_into_the_bin();
    test_belts_carry_a_part_every_way();
    test_source_hands_a_part_to_a_belt_on_any_side();
    test_source_tries_right_then_down_then_left_then_up();
    test_source_holds_a_part_while_it_has_no_route();
    test_source_passes_over_a_belt_that_does_not_lead_to_a_bin();
    test_source_lets_its_part_go_once_the_route_is_mended();
    test_part_stops_where_the_belts_run_out();
    test_part_does_not_move_onto_a_belt_pointing_back_at_it();
    test_part_goes_round_a_loop_for_as_long_as_it_is_stepped();
    test_stopped_part_goes_on_once_there_is_a_way();
    test_part_goes_the_way_its_belt_points_when_it_steps();
    test_parts_whose_belts_are_wiped_leave_the_grid();
    test_clearing_takes_every_part_off();
    test_a_part_is_binned_when_the_bin_takes_it();
    test_parts_taken_by_any_bin_add_to_the_one_count();
    test_parts_that_leave_the_grid_any_other_way_are_not_binned();
    test_a_part_cleared_off_a_bin_is_binned();
    test_parts_fed_every_other_step_travel_two_cells_apart();
    test_parts_queue_one_to_a_cell_behind_a_stopped_part();
    test_part_on_a_source_waits_for_its_belt_to_clear();
    test_parts_where_two_lines_meet_take_turns();
    puts("parts_test: ok");
    return 0;
}
