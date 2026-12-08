#include <gtk/gtk.h>
#include <math.h>

#include "grid.h"

#define GRID_COLS 20
#define GRID_ROWS 15
#define CELL_SIZE 40.0
#define NEW_BELT_DIRECTION DIR_RIGHT

typedef struct {
    Grid *grid;
    /* Where the pointer is in the drawing area, while it is over it. */
    bool pointer_inside;
    double pointer_x;
    double pointer_y;
    /* While the primary button is held: the point belts have been laid up to. */
    bool dragging;
    double drag_x;
    double drag_y;
} App;

/* The grid is one pixel larger than its cells so the closing lines fit. */
static double grid_pixel_width(const Grid *grid)
{
    return grid->cols * CELL_SIZE + 1;
}

static double grid_pixel_height(const Grid *grid)
{
    return grid->rows * CELL_SIZE + 1;
}

/* Top-left corner of the grid, which is centred in the drawing area. */
static void grid_origin(GtkWidget *area, const Grid *grid, double *x, double *y)
{
    *x = floor((gtk_widget_get_allocated_width(area) - grid_pixel_width(grid)) / 2);
    *y = floor((gtk_widget_get_allocated_height(area) - grid_pixel_height(grid)) / 2);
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

static void draw_belt(cairo_t *cr, double x, double y, Direction direction)
{
    cairo_set_source_rgb(cr, 0.36, 0.40, 0.46);
    cairo_rectangle(cr, x, y, CELL_SIZE, CELL_SIZE);
    cairo_fill(cr);

    /* The rest is drawn as a belt running right, then turned about the centre
       of the cell's visible area, which starts one pixel in from the grid lines. */
    double half = (CELL_SIZE - 1) / 2;
    cairo_save(cr);
    cairo_translate(cr, x + 1 + half, y + 1 + half);
    cairo_rotate(cr, direction * G_PI / 2);

    /* Rails along both sides. */
    cairo_set_source_rgb(cr, 0.25, 0.28, 0.33);
    cairo_rectangle(cr, -half, -half, 2 * half, 4);
    cairo_rectangle(cr, -half, half - 4, 2 * half, 4);
    cairo_fill(cr);

    /* Arrow: a shaft, then a head. */
    cairo_set_source_rgb(cr, 0.88, 0.91, 0.95);
    cairo_rectangle(cr, -10.5, -2.5, 13.5, 5);
    cairo_move_to(cr, 2, -9);
    cairo_line_to(cr, 12, 0);
    cairo_line_to(cr, 2, 9);
    cairo_close_path(cr);
    cairo_fill(cr);

    cairo_restore(cr);
}

static void draw_grid_lines(cairo_t *cr, const Grid *grid)
{
    cairo_set_source_rgb(cr, 0.22, 0.25, 0.29);
    cairo_set_line_width(cr, 1);
    for (int col = 0; col <= grid->cols; col++) {
        cairo_move_to(cr, col * CELL_SIZE + 0.5, 0);
        cairo_line_to(cr, col * CELL_SIZE + 0.5, grid_pixel_height(grid));
    }
    for (int row = 0; row <= grid->rows; row++) {
        cairo_move_to(cr, 0, row * CELL_SIZE + 0.5);
        cairo_line_to(cr, grid_pixel_width(grid), row * CELL_SIZE + 0.5);
    }
    cairo_stroke(cr);
}

/* Sits just inside the cell's grid lines. */
static void draw_hover_outline(cairo_t *cr, double x, double y)
{
    cairo_set_source_rgb(cr, 0.98, 0.75, 0.18);
    cairo_set_line_width(cr, 2);
    cairo_rectangle(cr, x + 2, y + 2, CELL_SIZE - 3, CELL_SIZE - 3);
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
        for (int col = 0; col < grid->cols; col++) {
            Tile tile = grid_get(grid, col, row);
            if (tile.kind == TILE_BELT)
                draw_belt(cr, col * CELL_SIZE, row * CELL_SIZE, tile.direction);
        }
    }
    draw_grid_lines(cr, grid);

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
        int col, row;
        if (cell_at(area, app->grid, event->x, event->y, &col, &row) && grid_rotate_belt(app->grid, col, row))
            gtk_widget_queue_draw(area);
        return GDK_EVENT_STOP;
    }

    return GDK_EVENT_PROPAGATE;
}

static gboolean on_button_release(GtkWidget *area, GdkEventButton *event, gpointer user_data)
{
    App *app = user_data;

    if (event->button != GDK_BUTTON_PRIMARY)
        return GDK_EVENT_PROPAGATE;

    app->dragging = false;
    return GDK_EVENT_STOP;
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

    if (app->dragging) {
        /* The release can go missing, for example if another window takes the
           pointer mid-drag, so trust the button state over our own flag. */
        GdkModifierType state = 0;
        if (gdk_event_get_state(event, &state) && (state & GDK_BUTTON1_MASK))
            lay_belts(area, app, x, y);
        else
            app->dragging = false;
    }

    set_pointer(area, app, true, x, y);
    return GDK_EVENT_PROPAGATE;
}

static gboolean on_pointer_left(GtkWidget *area, GdkEventCrossing *event, gpointer user_data)
{
    set_pointer(area, user_data, false, 0, 0);
    return GDK_EVENT_PROPAGATE;
}

static gboolean on_key_press(GtkWidget *window, GdkEventKey *event, gpointer user_data)
{
    App *app = user_data;

    if (event->keyval != GDK_KEY_BackSpace)
        return GDK_EVENT_PROPAGATE;

    grid_clear(app->grid);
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

    gtk_container_add(GTK_CONTAINER(window), area);
    gtk_widget_show_all(window);
}

int main(int argc, char **argv)
{
    App app = {.grid = grid_new(GRID_COLS, GRID_ROWS)};
    if (!app.grid) {
        g_printerr("Could not allocate the grid.\n");
        return 1;
    }

    GtkApplication *gtk_app = gtk_application_new("dev.factory.Sandbox", G_APPLICATION_NON_UNIQUE);
    g_signal_connect(gtk_app, "activate", G_CALLBACK(on_activate), &app);
    int status = g_application_run(G_APPLICATION(gtk_app), argc, argv);

    g_object_unref(gtk_app);
    grid_free(app.grid);
    return status;
}
