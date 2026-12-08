#include <gtk/gtk.h>
#include <math.h>

#include "grid.h"
#include "layout.h"
#include "parts.h"

#define GRID_COLS 20
#define GRID_ROWS 12
#define CELL_SIZE 40.0
/* How thick the grid lines are, in pixels. Each is centred on the first pixel
   of the cells after it, so the thickness is odd to cover whole pixels. */
#define GRID_LINE 3.0
/* How far a grid line reaches back from the pixel it is centred on. */
#define GRID_LINE_REACH ((GRID_LINE - 1) / 2)
#define NEW_BELT_DIRECTION DIR_RIGHT
/* The layout the grid starts with, relative to the working directory. */
#define START_LAYOUT "fixtures/line.txt"
/* What the two ends of a line are marked with on screen. */
#define SOURCE_NAME "FEED"
#define BIN_NAME "BIN"
/* How long a part stays on each cell, in milliseconds. Slow enough that the
   eye can follow it from one cell to the next. */
#define STEP_MILLISECONDS 500
/* How many steps apart parts leave a source: one part a second. */
#define STEPS_PER_FEED 2

typedef struct {
    Grid *grid;
    /* The parts travelling the line, with room for one on every cell. */
    Parts parts;
    Part part_room[GRID_COLS * GRID_ROWS];
    /* The timer that steps the parts along and feeds more in, and how many
       steps it is since any were fed in. */
    guint step_timer;
    int steps_since_feed;
    /* The drawing area that shows the grid. */
    GtkWidget *area;
    /* Where the pointer is in the drawing area, while it is over it. */
    bool pointer_inside;
    double pointer_x;
    double pointer_y;
    /* While the primary button is held: the point belts have been laid up to. */
    bool dragging;
    double drag_x;
    double drag_y;
    /* While the secondary button is held: whether the pointer has left the
       cell the button went down on, which makes it a drag, clearing belts,
       rather than a click, turning one. And the point the button went down
       at, until it is a drag, and from then the point belts have been cleared
       up to. */
    bool clearing;
    bool clearing_dragged;
    double clear_x;
    double clear_y;
    /* The banner across the bottom of the grid that says why a reload failed,
       and the label in it. Hidden while there is nothing to say. */
    GtkWidget *notice;
    GtkWidget *notice_label;
    /* The line above the grid that says how many parts the bins have taken. */
    GtkWidget *count_label;
} App;

/* The grid is one line larger than its cells so the lines around it fit. */
static double grid_pixel_width(const Grid *grid)
{
    return grid->cols * CELL_SIZE + GRID_LINE;
}

static double grid_pixel_height(const Grid *grid)
{
    return grid->rows * CELL_SIZE + GRID_LINE;
}

/* Top-left corner of the first cell. The grid is centred in the drawing area,
   and the lines around it reach a little outside its cells. */
static void grid_origin(GtkWidget *area, const Grid *grid, double *x, double *y)
{
    *x = floor((gtk_widget_get_allocated_width(area) - grid_pixel_width(grid)) / 2) + GRID_LINE_REACH;
    *y = floor((gtk_widget_get_allocated_height(area) - grid_pixel_height(grid)) / 2) + GRID_LINE_REACH;
}

/* Finds the grid cell under a point in the drawing area, if there is one. */
static bool cell_at(GtkWidget *area, const Grid *grid, double x, double y, int *col, int *row)
{
    double origin_x, origin_y;
    grid_origin(area, grid, &origin_x, &origin_y);
    *col = (int)floor((x - origin_x) / CELL_SIZE);
    *row = (int)floor((y - origin_y) / CELL_SIZE);
    return grid_contains(grid, *col, *row);
}

static bool hovered_cell(GtkWidget *area, const App *app, int *col, int *row)
{
    return app->pointer_inside && cell_at(area, app->grid, app->pointer_x, app->pointer_y, col, row);
}

/* Where a cell's visible area starts, clear of the grid line before it, and
   half the side of that area. */
#define CELL_INSET (GRID_LINE_REACH + 1)
#define CELL_HALF ((CELL_SIZE - GRID_LINE) / 2)
/* How wide the rail along each side of a belt is. */
#define RAIL 6.0
/* Half the side of the crate a part is drawn as, outline and all: it fills a
   belt from rail to rail. */
#define CRATE_HALF (CELL_HALF - RAIL)

/* Until the matching cairo_restore, what is drawn as for a belt running right,
   about the origin, comes out in the middle of the cell at (x, y), turned the
   way the direction points. */
static void save_and_turn(cairo_t *cr, double x, double y, Direction direction)
{
    cairo_save(cr);
    cairo_translate(cr, x + CELL_INSET + CELL_HALF, y + CELL_INSET + CELL_HALF);
    cairo_rotate(cr, direction * G_PI / 2);
}

static void draw_belt(cairo_t *cr, double x, double y, Direction direction)
{
    cairo_set_source_rgb(cr, 0.28, 0.31, 0.36);
    cairo_rectangle(cr, x, y, CELL_SIZE, CELL_SIZE);
    cairo_fill(cr);

    /* Rails along both sides. They are lighter than the belt and the floor:
       dark rails sink into the floor and leave the belt looking narrow. */
    save_and_turn(cr, x, y, direction);
    cairo_set_source_rgb(cr, 0.56, 0.61, 0.68);
    cairo_rectangle(cr, -CELL_HALF, -CELL_HALF, 2 * CELL_HALF, RAIL);
    cairo_rectangle(cr, -CELL_HALF, CELL_HALF - RAIL, 2 * CELL_HALF, RAIL);
    cairo_fill(cr);

    /* The arrow: a shaft, then a head. */
    cairo_set_source_rgb(cr, 0.88, 0.91, 0.95);
    cairo_rectangle(cr, -11.5, -3.5, 11.5, 7);
    cairo_move_to(cr, 0, -10);
    cairo_line_to(cr, 11, 0);
    cairo_line_to(cr, 0, 10);
    cairo_close_path(cr);

    /* A tick at the middle of the edge parts leave by, in from that edge to
       just short of where a crate reaches: it shows which way the belt runs
       while a crate hides the arrow. */
    cairo_rectangle(cr, CRATE_HALF + 1, -1.5, CELL_HALF - CRATE_HALF - 1, 3);
    cairo_fill(cr);
    cairo_restore(cr);
}

/* Selects the font for the names on sources and bins. Both get the one size,
   the largest at which the wider name fits in a cell with three pixels to spare
   at each end. */
static void select_name_font(cairo_t *cr)
{
    const double largest = 12;
    const double room = CELL_SIZE - GRID_LINE - 6;

    cairo_select_font_face(cr, "sans-serif", CAIRO_FONT_SLANT_NORMAL, CAIRO_FONT_WEIGHT_BOLD);
    cairo_set_font_size(cr, largest);

    cairo_text_extents_t source, bin;
    cairo_text_extents(cr, SOURCE_NAME, &source);
    cairo_text_extents(cr, BIN_NAME, &bin);
    double widest = fmax(source.width, bin.width);
    if (widest > room)
        cairo_set_font_size(cr, largest * room / widest);
}

/* A source or a bin: a tile in its own colour with its name across it. */
static void draw_named_tile(cairo_t *cr, double x, double y, const char *name, double red, double green, double blue)
{
    cairo_set_source_rgb(cr, red, green, blue);
    cairo_rectangle(cr, x, y, CELL_SIZE, CELL_SIZE);
    cairo_fill(cr);

    cairo_text_extents_t extents;
    select_name_font(cr);
    cairo_text_extents(cr, name, &extents);

    double centre = CELL_INSET + CELL_HALF;
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_move_to(cr, x + centre - extents.width / 2 - extents.x_bearing,
                  y + centre - extents.height / 2 - extents.y_bearing);
    cairo_show_text(cr, name);
}

static void draw_tile(cairo_t *cr, double x, double y, Tile tile)
{
    switch (tile.kind) {
    case TILE_EMPTY:
        break;
    case TILE_BELT:
        draw_belt(cr, x, y, tile.direction);
        break;
    case TILE_SOURCE:
        draw_named_tile(cr, x, y, SOURCE_NAME, 0.13, 0.42, 0.74);
        break;
    case TILE_BIN:
        draw_named_tile(cr, x, y, BIN_NAME, 0.76, 0.30, 0.20);
        break;
    }
}

static void draw_grid_lines(cairo_t *cr, const Grid *grid)
{
    cairo_set_source_rgb(cr, 0.22, 0.25, 0.29);
    cairo_set_line_width(cr, GRID_LINE);
    for (int col = 0; col <= grid->cols; col++) {
        cairo_move_to(cr, col * CELL_SIZE + 0.5, -GRID_LINE_REACH);
        cairo_line_to(cr, col * CELL_SIZE + 0.5, grid_pixel_height(grid) - GRID_LINE_REACH);
    }
    for (int row = 0; row <= grid->rows; row++) {
        cairo_move_to(cr, -GRID_LINE_REACH, row * CELL_SIZE + 0.5);
        cairo_line_to(cr, grid_pixel_width(grid) - GRID_LINE_REACH, row * CELL_SIZE + 0.5);
    }
    cairo_stroke(cr);
}

/* A part on a cell: a crate in the middle of it, in a colour nothing else on
   the grid has. Outline and all, it fills a belt from rail to rail and covers
   neither, hiding the belt's arrow while it is there. */
static void draw_part(cairo_t *cr, double x, double y)
{
    const double outline = 2;
    const double side = 2 * CRATE_HALF - outline;
    const double corner = 4;
    double left = x + CELL_INSET + CELL_HALF - side / 2;
    double top = y + CELL_INSET + CELL_HALF - side / 2;

    cairo_new_sub_path(cr);
    cairo_arc(cr, left + side - corner, top + corner, corner, -G_PI / 2, 0);
    cairo_arc(cr, left + side - corner, top + side - corner, corner, 0, G_PI / 2);
    cairo_arc(cr, left + corner, top + side - corner, corner, G_PI / 2, G_PI);
    cairo_arc(cr, left + corner, top + corner, corner, G_PI, 3 * G_PI / 2);
    cairo_close_path(cr);

    cairo_set_source_rgb(cr, 0.40, 0.84, 0.47);
    cairo_fill_preserve(cr);
    cairo_set_source_rgb(cr, 0.07, 0.27, 0.12);
    cairo_set_line_width(cr, outline);
    cairo_stroke(cr);
}

/* Sits on the grid lines around the cell, just outside it, so that it covers
   nothing in the cell. */
static void draw_hover_outline(cairo_t *cr, double x, double y)
{
    cairo_set_source_rgb(cr, 0.98, 0.75, 0.18);
    cairo_set_line_width(cr, 2);
    cairo_rectangle(cr, x + CELL_INSET - 1, y + CELL_INSET - 1, CELL_SIZE - GRID_LINE + 2, CELL_SIZE - GRID_LINE + 2);
    cairo_stroke(cr);
}

static gboolean on_draw(GtkWidget *area, cairo_t *cr, gpointer user_data)
{
    const App *app = user_data;
    const Grid *grid = app->grid;
    double origin_x, origin_y;
    grid_origin(area, grid, &origin_x, &origin_y);

    cairo_set_source_rgb(cr, 0.11, 0.13, 0.15);
    cairo_paint(cr);

    cairo_translate(cr, origin_x, origin_y);
    for (int row = 0; row < grid->rows; row++) {
        for (int col = 0; col < grid->cols; col++)
            draw_tile(cr, col * CELL_SIZE, row * CELL_SIZE, grid_get(grid, col, row));
    }
    draw_grid_lines(cr, grid);

    for (int i = 0; i < app->parts.count; i++) {
        Part part = app->parts.items[i];
        draw_part(cr, part.col * CELL_SIZE, part.row * CELL_SIZE);
    }

    int col, row;
    if (hovered_cell(area, app, &col, &row))
        draw_hover_outline(cr, col * CELL_SIZE, row * CELL_SIZE);

    return GDK_EVENT_STOP;
}

/* Lays belts on every empty cell between where the drag had reached and (x, y). The
   pointer can cross several cells between two events, so the whole stretch is
   filled rather than just the cell it is over now. */
static void lay_belts(GtkWidget *area, App *app, double x, double y)
{
    double origin_x, origin_y;
    grid_origin(area, app->grid, &origin_x, &origin_y);

    grid_fill_segment(app->grid,
                     (app->drag_x - origin_x) / CELL_SIZE, (app->drag_y - origin_y) / CELL_SIZE,
                     (x - origin_x) / CELL_SIZE, (y - origin_y) / CELL_SIZE,
                     (Tile){TILE_BELT, NEW_BELT_DIRECTION});
    app->drag_x = x;
    app->drag_y = y;
    gtk_widget_queue_draw(area);
}

/* Follows the pointer to (x, y) with the secondary button held. Nothing
   happens while it stays on the cell the button went down on. Once it is off
   that cell it is a drag for good, and every belt between where the drag had
   reached and (x, y) is cleared, the one it began on included. As when laying
   belts, the whole stretch is gone over, not just the cell the pointer is
   over now. */
static void clear_belts(GtkWidget *area, App *app, double x, double y)
{
    double origin_x, origin_y;
    grid_origin(area, app->grid, &origin_x, &origin_y);

    double from_x = (app->clear_x - origin_x) / CELL_SIZE, from_y = (app->clear_y - origin_y) / CELL_SIZE;
    double to_x = (x - origin_x) / CELL_SIZE, to_y = (y - origin_y) / CELL_SIZE;
    if (!app->clearing_dragged && floor(from_x) == floor(to_x) && floor(from_y) == floor(to_y))
        return;

    app->clearing_dragged = true;
    app->clear_x = x;
    app->clear_y = y;
    if (grid_clear_segment(app->grid, from_x, from_y, to_x, to_y)) {
        /* The parts on those belts are kept: each moves to the nearest belt
           still standing, and may move again as the drag clears that one. */
        parts_move_stranded(&app->parts, app->grid);
        gtk_widget_queue_draw(area);
    }
}

static gboolean on_button_press(GtkWidget *area, GdkEventButton *event, gpointer user_data)
{
    App *app = user_data;

    /* Double clicks also arrive as two ordinary presses, which is all we want. */
    if (event->type != GDK_BUTTON_PRESS)
        return GDK_EVENT_PROPAGATE;

    if (event->button == GDK_BUTTON_PRIMARY) {
        app->dragging = true;
        app->drag_x = event->x;
        app->drag_y = event->y;
        lay_belts(area, app, event->x, event->y);
        return GDK_EVENT_STOP;
    }

    if (event->button == GDK_BUTTON_SECONDARY) {
        /* What this does waits for the pointer to leave the cell or the
           button to come up, so that a drag turns no belt. */
        app->clearing = true;
        app->clearing_dragged = false;
        app->clear_x = event->x;
        app->clear_y = event->y;
        return GDK_EVENT_STOP;
    }

    return GDK_EVENT_PROPAGATE;
}

static gboolean on_button_release(GtkWidget *area, GdkEventButton *event, gpointer user_data)
{
    App *app = user_data;

    if (event->button == GDK_BUTTON_PRIMARY) {
        app->dragging = false;
        return GDK_EVENT_STOP;
    }

    if (event->button == GDK_BUTTON_SECONDARY) {
        if (app->clearing) {
            /* Up on the cell it went down on, having never left it, the
               button has clicked that cell, which turns a belt there. */
            int col, row;
            clear_belts(area, app, event->x, event->y);
            if (!app->clearing_dragged && cell_at(area, app->grid, event->x, event->y, &col, &row) &&
                grid_rotate_belt(app->grid, col, row))
                gtk_widget_queue_draw(area);
        }
        app->clearing = false;
        return GDK_EVENT_STOP;
    }

    return GDK_EVENT_PROPAGATE;
}

/* Records the pointer position, redrawing only when the hovered cell changes. */
static void set_pointer(GtkWidget *area, App *app, bool inside, double x, double y)
{
    int old_col, old_row, new_col, new_row;
    bool was_hovering = hovered_cell(area, app, &old_col, &old_row);

    app->pointer_inside = inside;
    app->pointer_x = x;
    app->pointer_y = y;

    bool is_hovering = hovered_cell(area, app, &new_col, &new_row);
    if (was_hovering != is_hovering || (is_hovering && (old_col != new_col || old_row != new_row)))
        gtk_widget_queue_draw(area);
}

/* Handles both the pointer moving over the area and the pointer entering it. */
static gboolean on_pointer_moved(GtkWidget *area, GdkEvent *event, gpointer user_data)
{
    App *app = user_data;
    double x, y;
    if (!gdk_event_get_coords(event, &x, &y))
        return GDK_EVENT_PROPAGATE;

    /* A release can go missing, for example if another window takes the
       pointer mid-drag, so trust the button state over our own flags. */
    GdkModifierType state = 0;
    if (!gdk_event_get_state(event, &state))
        state = 0;

    if (app->dragging) {
        if (state & GDK_BUTTON1_MASK)
            lay_belts(area, app, x, y);
        else
            app->dragging = false;
    }

    if (app->clearing) {
        if (state & GDK_BUTTON3_MASK)
            clear_belts(area, app, x, y);
        else
            app->clearing = false;
    }

    set_pointer(area, app, true, x, y);
    return GDK_EVENT_PROPAGATE;
}

static gboolean on_pointer_left(GtkWidget *area, GdkEventCrossing *event, gpointer user_data)
{
    set_pointer(area, user_data, false, 0, 0);
    return GDK_EVENT_PROPAGATE;
}

/* Puts the number of parts binned so far on the line above the grid. */
static void show_count(App *app)
{
    gchar *text = g_strdup_printf("Parts in " BIN_NAME ": %d", app->parts.binned);
    gtk_label_set_text(GTK_LABEL(app->count_label), text);
    g_free(text);
}

/* Runs once every step for as long as the window is up. */
static gboolean on_step(gpointer user_data)
{
    App *app = user_data;

    /* Parts with nowhere to go are stepped all the same, so that they go on
       as soon as the belts give them a way. */
    int binned = app->parts.binned;
    bool changed = parts_step(&app->parts, app->grid);
    if (app->parts.binned != binned)
        show_count(app);

    /* A feed that is due stays due while there is no route, so the first part
       sets off in the step after a route is laid. */
    app->steps_since_feed++;
    if (app->steps_since_feed >= STEPS_PER_FEED && parts_feed(&app->parts, app->grid)) {
        app->steps_since_feed = 0;
        changed = true;
    }

    if (changed)
        gtk_widget_queue_draw(app->area);
    return G_SOURCE_CONTINUE;
}

/* The step timer redraws the drawing area, so it must not outlive it. */
static void on_area_destroyed(App *app)
{
    g_source_remove(app->step_timer);
    app->step_timer = 0;
}

/* Returns a new grid holding the starting layout as its file has it now. If
   that can't be done, returns NULL and sets *problem to the reason, which the
   caller frees. */
static Grid *new_start_grid(gchar **problem)
{
    gchar *text = NULL;
    GError *read_error = NULL;
    if (!g_file_get_contents(START_LAYOUT, &text, NULL, &read_error)) {
        *problem = g_strdup(read_error->message);
        g_error_free(read_error);
        return NULL;
    }

    Grid *grid = grid_new(GRID_COLS, GRID_ROWS);
    char flaw[160];
    if (!grid) {
        *problem = g_strdup("there is not enough memory for the grid");
    } else if (!layout_place(grid, text, flaw, sizeof flaw)) {
        *problem = g_strdup_printf("in %s, %s", START_LAYOUT, flaw);
        grid_free(grid);
        grid = NULL;
    }
    g_free(text);
    return grid;
}

/* Goes back to the starting layout, with no parts on it. If it can't be
   loaded, whatever is on the grid stays and the notice says why, as does the
   terminal. The count of parts binned starts again from none either way. */
static void reload_start_layout(App *app)
{
    gchar *problem = NULL;
    Grid *start = new_start_grid(&problem);
    if (start) {
        parts_clear(&app->parts, app->grid);
        grid_free(app->grid);
        app->grid = start;
        gtk_widget_hide(app->notice);
    } else {
        gchar *message = g_strdup_printf("Could not reload: %s. The grid is unchanged.", problem);
        g_printerr("%s\n", message);
        gtk_label_set_text(GTK_LABEL(app->notice_label), message);
        gtk_widget_show(app->notice);
        g_free(message);
        g_free(problem);
    }

    app->parts.binned = 0;
    show_count(app);
}

/* The notice's only button is the one that closes it. */
static void on_notice_response(GtkInfoBar *notice, gint response, gpointer user_data)
{
    gtk_widget_hide(GTK_WIDGET(notice));
}

/* Lays the notice across the bottom of the grid, as tall as its text needs at
   that width. Left to place it, the overlay would make room for the text at
   its narrowest, and the spare room would keep the pointer from the cells
   under it. */
static gboolean on_place_notice(GtkOverlay *overlay, GtkWidget *notice, GdkRectangle *place, gpointer user_data)
{
    int minimum, natural;
    place->x = 0;
    place->width = gtk_widget_get_allocated_width(GTK_WIDGET(overlay));
    gtk_widget_get_preferred_height_for_width(notice, place->width, &minimum, &natural);
    place->height = natural;
    place->y = gtk_widget_get_allocated_height(GTK_WIDGET(overlay)) - natural;
    return TRUE;
}

static gboolean on_key_press(GtkWidget *window, GdkEventKey *event, gpointer user_data)
{
    App *app = user_data;

    switch (event->keyval) {
    case GDK_KEY_BackSpace:
        grid_clear_belts(app->grid);
        /* The parts go with the belts, even one on the source, where it
           would otherwise wait, covering the source's name, for a belt. The
           bins stay, and so does the count of what they have taken, which
           a part on a bin adds to. */
        parts_clear(&app->parts, app->grid);
        show_count(app);
        break;
    case GDK_KEY_r:
    case GDK_KEY_R:
        reload_start_layout(app);
        break;
    default:
        return GDK_EVENT_PROPAGATE;
    }

    gtk_widget_queue_draw(window);
    return GDK_EVENT_STOP;
}

static void on_activate(GtkApplication *gtk_app, gpointer user_data)
{
    App *app = user_data;
    const Grid *grid = app->grid;

    GtkWidget *window = gtk_application_window_new(gtk_app);
    gtk_window_set_title(GTK_WINDOW(window), "Factory Sandbox");
    g_signal_connect(window, "key-press-event", G_CALLBACK(on_key_press), app);

    GtkWidget *area = gtk_drawing_area_new();
    gtk_widget_set_size_request(area, (int)grid_pixel_width(grid), (int)grid_pixel_height(grid));
    gtk_widget_add_events(area, GDK_BUTTON_PRESS_MASK | GDK_BUTTON_RELEASE_MASK | GDK_POINTER_MOTION_MASK |
                                    GDK_ENTER_NOTIFY_MASK | GDK_LEAVE_NOTIFY_MASK);
    g_signal_connect(area, "draw", G_CALLBACK(on_draw), app);
    g_signal_connect(area, "button-press-event", G_CALLBACK(on_button_press), app);
    g_signal_connect(area, "button-release-event", G_CALLBACK(on_button_release), app);
    g_signal_connect(area, "motion-notify-event", G_CALLBACK(on_pointer_moved), app);
    g_signal_connect(area, "enter-notify-event", G_CALLBACK(on_pointer_moved), app);
    g_signal_connect(area, "leave-notify-event", G_CALLBACK(on_pointer_left), app);
    app->area = area;
    app->step_timer = g_timeout_add(STEP_MILLISECONDS, on_step, app);
    g_signal_connect_swapped(area, "destroy", G_CALLBACK(on_area_destroyed), app);

    /* The notice lies over the bottom of the grid rather than below it, so the
       window doesn't change size when the notice comes and goes. */
    app->notice_label = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(app->notice_label), TRUE);
    gtk_label_set_xalign(GTK_LABEL(app->notice_label), 0);
    gtk_widget_show(app->notice_label);

    app->notice = gtk_info_bar_new();
    gtk_info_bar_set_message_type(GTK_INFO_BAR(app->notice), GTK_MESSAGE_ERROR);
    gtk_info_bar_set_show_close_button(GTK_INFO_BAR(app->notice), TRUE);
    gtk_container_add(GTK_CONTAINER(gtk_info_bar_get_content_area(GTK_INFO_BAR(app->notice))), app->notice_label);
    g_signal_connect(app->notice, "response", G_CALLBACK(on_notice_response), NULL);
    gtk_widget_set_no_show_all(app->notice, TRUE);

    GtkWidget *overlay = gtk_overlay_new();
    gtk_container_add(GTK_CONTAINER(overlay), area);
    gtk_overlay_add_overlay(GTK_OVERLAY(overlay), app->notice);
    g_signal_connect(overlay, "get-child-position", G_CALLBACK(on_place_notice), NULL);

    /* The count has a line of its own above the grid, starting at the top left
       of the window, so that it covers no cell and no part or notice covers
       it. It is in the colours of the grid's surround, and larger and heavier
       than ordinary text so that it reads at a glance beside the grid. Many
       fonts have no face heavier than bold, for which weight 800 falls back
       to bold, so a half-pixel shadow in the text's colour thickens the
       strokes whatever the font. */
    app->count_label = gtk_label_new(NULL);
    gtk_widget_set_name(app->count_label, "count");
    gtk_label_set_xalign(GTK_LABEL(app->count_label), 0);
    show_count(app);

    GtkCssProvider *count_style = gtk_css_provider_new();
    gtk_css_provider_load_from_data(count_style,
                                    "#count { background-color: #1c2126; color: #e1e8f2;"
                                    " padding: 6px 10px; font-size: 120%; font-weight: 800;"
                                    " text-shadow: 0.5px 0 #e1e8f2; }",
                                    -1, NULL);
    gtk_style_context_add_provider(gtk_widget_get_style_context(app->count_label), GTK_STYLE_PROVIDER(count_style),
                                   GTK_STYLE_PROVIDER_PRIORITY_APPLICATION);
    g_object_unref(count_style);

    GtkWidget *rows = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_pack_start(GTK_BOX(rows), app->count_label, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rows), overlay, TRUE, TRUE, 0);

    gtk_container_add(GTK_CONTAINER(window), rows);
    gtk_widget_show_all(window);
}

int main(int argc, char **argv)
{
    gchar *problem = NULL;
    App app = {.grid = new_start_grid(&problem), .steps_since_feed = STEPS_PER_FEED};
    app.parts = (Parts){.items = app.part_room, .room = G_N_ELEMENTS(app.part_room)};
    if (!app.grid) {
        g_printerr("Could not load the starting layout: %s.\n", problem);
        g_printerr("It is read from %s in the directory the app is run in.\n", START_LAYOUT);
        g_free(problem);
        return 1;
    }

    GtkApplication *gtk_app = gtk_application_new("dev.factory.Sandbox", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(gtk_app, "activate", G_CALLBACK(on_activate), &app);
    int status = g_application_run(G_APPLICATION(gtk_app), argc, argv);

    g_object_unref(gtk_app);
    grid_free(app.grid);
    return status;
}
