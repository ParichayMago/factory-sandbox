#!/usr/bin/env python3
"""Drives the real window on a private X display: checks it opens on the route
in fixtures/line.txt, then hovers, clicks, drags and right-clicks cells, wipes
the belts with Backspace and reloads the layout with R, and checks the screen
shows the hover outline, the belts, pointing the right way, and the source and
bin exactly where expected, and a notice when a reload fails."""

import collections
import os
import shutil
import subprocess
import sys
import tempfile
import time

import gi

gi.require_version("GdkPixbuf", "2.0")
from gi.repository import GdkPixbuf  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
APP = os.path.join(ROOT, "build", "factory-sandbox")

# Must match src/main.c.
COLS, ROWS, CELL = 20, 12, 40

# Where fixtures/line.txt lands: its 5 x 3 picture sits in the middle of the
# grid, with the odd row left below it.
SOURCE, BIN = (7, 4), (11, 6)
ROUTE = {(8, 4): "right", (9, 4): "right", (10, 4): "down", (10, 5): "down", (10, 6): "right"}
BESIDE_THE_ROUTE = [(6, 4), (7, 3), (7, 5), (9, 3), (9, 5), (11, 4), (11, 5), (9, 6), (10, 7), (11, 7), (12, 6)]

# How much of the grid's bottom the notice is sure to cover, in pixels.
NOTICE_STRIP = 30

TIMEOUT = 10.0

# What one cell shows: the colour at its centre, the colour where the hover
# outline is drawn, and which way its arrow points (None when it has no arrow).
Look = collections.namedtuple("Look", "centre edge arrow")

# A belt's arrow passes through the cell centre, and its head is wider than its
# shaft. So of four points diagonally off the centre, only the two on the head's
# side share the centre's colour. Offsets are (x, y) with y pointing down.
WING = 4
ARROWS = {
    frozenset({(WING, -WING), (WING, WING)}): "right",
    frozenset({(WING, WING), (-WING, WING)}): "down",
    frozenset({(-WING, WING), (-WING, -WING)}): "left",
    frozenset({(-WING, -WING), (WING, -WING)}): "up",
}
WING_OFFSETS = sorted(set().union(*ARROWS))


def run(*args):
    return subprocess.run(args, check=True, capture_output=True, text=True, timeout=TIMEOUT).stdout


def window_geometry(window):
    fields = dict(line.split("=", 1) for line in run("xdotool", "getwindowgeometry", "--shell", window).split())
    return int(fields["X"]), int(fields["Y"]), int(fields["WIDTH"]), int(fields["HEIGHT"])


class Screen:
    def __init__(self, window, workdir):
        x, y, width, height = window_geometry(window)
        self.grid_x = x + (width - (COLS * CELL + 1)) // 2
        self.grid_y = y + (height - (ROWS * CELL + 1)) // 2
        self.outside = (x + width + 50, y + height + 50)
        self.shot = os.path.join(workdir, "screen.png")

    def cell_centre(self, col, row):
        return self.grid_x + col * CELL + CELL // 2, self.grid_y + row * CELL + CELL // 2

    def cell_edge(self, col, row):
        """A point on the left side of the cell's hover outline."""
        return self.grid_x + col * CELL + 2, self.grid_y + row * CELL + CELL // 2

    def colours(self):
        """Takes a screenshot and returns a function giving the colour at a point."""
        run("scrot", "-o", self.shot)
        pixbuf = GdkPixbuf.Pixbuf.new_from_file(self.shot)
        pixels, stride, channels = pixbuf.get_pixels(), pixbuf.get_rowstride(), pixbuf.get_n_channels()

        def colour(point):
            offset = point[1] * stride + point[0] * channels
            return tuple(pixels[offset:offset + 3])

        return colour

    def looks(self, cells):
        """How each cell looks, from one screenshot."""
        colour = self.colours()

        def look(cell):
            x, y = self.cell_centre(*cell)
            centre = colour((x, y))
            matching = frozenset(o for o in WING_OFFSETS if colour((x + o[0], y + o[1])) == centre)
            arrow = None if len(matching) == len(WING_OFFSETS) else ARROWS.get(matching, "unclear")
            return Look(centre, colour(self.cell_edge(*cell)), arrow)

        return {cell: look(cell) for cell in cells}

    def hover(self, col, row):
        x, y = self.cell_centre(col, row)
        run("xdotool", "mousemove", str(x), str(y))

    def click(self, col, row):
        x, y = self.cell_centre(col, row)
        run("xdotool", "mousemove", str(x), str(y), "click", "1")

    def right_click(self, col, row):
        x, y = self.cell_centre(col, row)
        run("xdotool", "mousemove", str(x), str(y), "click", "3")

    def press_key(self, key):
        run("xdotool", "key", key)

    def drag(self, *cells):
        """Holds the button from the first cell through each later one, jumping
        straight from cell centre to cell centre with a single move each."""
        args = []
        for index, cell in enumerate(cells):
            x, y = self.cell_centre(*cell)
            args += ["mousemove", str(x), str(y)]
            if index == 0:
                args += ["mousedown", "1"]
            args += ["sleep", "0.2"]
        run("xdotool", *args, "mouseup", "1")

    def foot(self):
        """A fingerprint of the strip along the bottom of the grid, where the
        notice lies while it is up. The strip stays within the last row."""
        colour = self.colours()
        bottom = self.grid_y + ROWS * CELL
        return hash(tuple(
            colour((self.grid_x + x, bottom - y)) for y in range(NOTICE_STRIP) for x in range(COLS * CELL + 1)
        ))

    def close_notice(self):
        """Clicks the button at the right-hand end of the notice, found as the
        first thing in from that end that isn't the notice's background."""
        colour = self.colours()
        left, right = self.grid_x + 3, self.grid_x + COLS * CELL
        top = bottom = self.grid_y + ROWS * CELL - NOTICE_STRIP // 2
        background = colour((left, top))
        while top > self.grid_y and colour((left, top - 1)) == background:
            top -= 1
        while bottom < self.grid_y + ROWS * CELL and colour((left, bottom + 1)) == background:
            bottom += 1
        y = (top + bottom) // 2
        x = right
        while x > left and colour((x, y)) == background:
            x -= 1
        run("xdotool", "mousemove", str(x - 8), str(y), "click", "1")

    def leave_window(self):
        run("xdotool", "mousemove", str(self.outside[0]), str(self.outside[1]))

    def wait_until(self, read, predicate, what):
        deadline = time.monotonic() + TIMEOUT
        while True:
            seen = read()
            if predicate(seen):
                return seen
            if time.monotonic() > deadline:
                sys.exit(f"FAIL: {what}; saw {seen}")
            time.sleep(0.1)

    def wait_for(self, cells, predicate, what):
        return self.wait_until(lambda: self.looks(cells), predicate, what)

    def wait_for_foot(self, predicate, what):
        return self.wait_until(self.foot, predicate, what)

    def expect(self, expected, what):
        self.wait_for(list(expected), lambda looks: looks == expected, f"{what}; expected {expected}")


def check_unusable_layouts_are_reported(workdir):
    """Without a usable starting layout the app says what is wrong and exits,
    rather than opening on some other grid."""

    def refusal():
        result = subprocess.run([APP], cwd=workdir, capture_output=True, text=True, timeout=TIMEOUT)
        if result.returncode == 0:
            sys.exit("FAIL: the app ran without a usable starting layout")
        return result.stderr

    message = refusal()
    if "fixtures/line.txt" not in message:
        sys.exit(f"FAIL: a missing layout was reported as {message!r}")

    os.mkdir(os.path.join(workdir, "fixtures"))
    with open(os.path.join(workdir, "fixtures", "line.txt"), "w") as layout:
        layout.write("S>>\n.?B\n")
    message = refusal()
    if "fixtures/line.txt" not in message or "row 2, column 2: '?' is not a tile" not in message:
        sys.exit(f"FAIL: a malformed layout was reported as {message!r}")


def main():
    if not os.path.exists(APP):
        sys.exit(f"{APP} is missing; run `make` first")

    with tempfile.TemporaryDirectory() as workdir:
        check_unusable_layouts_are_reported(workdir)

    with tempfile.TemporaryDirectory() as workdir:
        # The app looks for its starting layout from the working directory, so
        # it runs beside a copy of the real one that the test is free to edit.
        layout_path = os.path.join(workdir, "fixtures", "line.txt")
        os.mkdir(os.path.dirname(layout_path))
        shutil.copy(os.path.join(ROOT, "fixtures", "line.txt"), layout_path)

        def write_layout(text):
            with open(layout_path, "w") as layout_file:
                layout_file.write(text)

        complaints_path = os.path.join(workdir, "complaints.txt")
        with open(complaints_path, "w") as complaints:
            app = subprocess.Popen([APP], cwd=workdir, stderr=complaints)
        try:
            window = run("xdotool", "search", "--sync", "--onlyvisible", "--name", "^Factory Sandbox$").split()[0]
            screen = Screen(window, workdir)

            first, second, untouched = (3, 2), (17, 10), (4, 2)
            cells = [first, second, untouched]

            # Away from the starting layout the grid is empty: every sampled
            # cell shows the same background.
            screen.leave_window()
            empty = screen.wait_for(
                cells,
                lambda c: len(set(c.values())) == 1 and c[first] == Look(c[first].centre, c[first].centre, None)
                and c[first].centre != (0, 0, 0),
                "window never showed an empty grid around the starting layout",
            )[first].centre
            plain = Look(empty, empty, None)

            # The grid starts with the route: a source, belts whose arrows lead
            # from it to the bin, and nothing beside them. The source and the
            # bin each have a colour of their own.
            start = screen.wait_for(
                [SOURCE, BIN, *ROUTE, *BESIDE_THE_ROUTE],
                lambda c: {cell: c[cell].arrow for cell in ROUTE} == ROUTE
                and len({empty, c[SOURCE].edge, c[BIN].edge, *(c[cell].centre for cell in ROUTE)}) == 4
                and all(c[cell] == plain for cell in BESIDE_THE_ROUTE),
                "the window did not open on the route in fixtures/line.txt",
            )
            layout = {cell: start[cell] for cell in (SOURCE, BIN, *ROUTE)}

            screen.hover(*first)
            outline = screen.wait_for(
                cells,
                lambda c: c[first].edge != empty,
                "hovering a cell did not outline it",
            )[first].edge
            screen.expect(
                {first: Look(empty, outline, None), second: plain, untouched: plain},
                "hovering should outline only the hovered cell and place nothing",
            )

            screen.hover(*untouched)
            screen.expect(
                {first: plain, second: plain, untouched: Look(empty, outline, None)},
                "the outline should follow the pointer to the next cell",
            )

            screen.click(*first)
            arrow = screen.wait_for(
                cells,
                lambda c: c[first].arrow == "right",
                "clicking a cell did not place a belt with an arrow pointing right",
            )[first].centre
            hovered_belt = Look(arrow, outline, "right")
            screen.expect(
                {first: hovered_belt, second: plain, untouched: plain},
                "a clicked cell should show a belt and keep its outline",
            )

            # A later click repaints the whole grid; the first belt must survive it.
            screen.click(*second)
            belt = screen.wait_for(
                cells,
                lambda c: c[first].edge != outline and c[first].arrow == "right",
                "the first belt did not stay after the pointer moved on",
            )[first]
            screen.expect(
                {first: belt, second: hovered_belt, untouched: plain},
                "clicking a second cell should add a second belt like the first",
            )

            # The route's belts are ordinary belts, and its ends look like neither
            # a belt nor each other.
            if not all(layout[cell] == belt for cell, direction in ROUTE.items() if direction == "right"):
                sys.exit(f"FAIL: the route's belts should look like hand-laid ones; saw {layout}")
            if not all(layout[cell].centre == arrow for cell in ROUTE):
                sys.exit(f"FAIL: the route's turned belts should have arrows like hand-laid ones; saw {layout}")
            if len({belt.edge, layout[SOURCE].edge, layout[BIN].edge}) != 3:
                sys.exit(f"FAIL: the source and bin should not be belt-coloured; saw {layout}")

            # Clicking a belt again leaves it in place.
            screen.click(*first)
            screen.expect(
                {first: hovered_belt, second: belt, untouched: plain},
                "clicking a belt again should leave it in place",
            )

            # The source and the bin are fixed: clicking lays no belt over them
            # and right-clicking does not turn them.
            for end in (SOURCE, BIN):
                screen.click(*end)
                screen.right_click(*end)
                screen.expect(
                    {end: layout[end]._replace(edge=outline)},
                    "clicking and right-clicking the source or the bin should only outline it",
                )

            screen.leave_window()
            screen.expect(
                {first: belt, second: belt, untouched: plain, **layout},
                "the outline should go away when the pointer leaves, leaving both belts and the route",
            )

            # Dragging lays a belt on every cell passed over, even though the
            # pointer jumps eight cells in one move, and carries on round a corner.
            screen.drag((5, 1), (12, 1), (12, 3))
            run_of_belts = [(col, 1) for col in range(5, 13)] + [(12, 2)]
            beside_the_run = [(4, 1), (13, 1), (8, 0), (8, 2), (11, 2), (13, 2), (12, 4)]
            screen.expect(
                {
                    **{cell: belt for cell in run_of_belts},
                    (12, 3): hovered_belt,
                    **{cell: plain for cell in beside_the_run},
                },
                "dragging should lay an unbroken run of belts and nothing beside it",
            )

            # Once the button is up, moving the pointer lays nothing more.
            screen.hover(8, 3)
            screen.expect(
                {(8, 3): Look(empty, outline, None), (10, 3): plain, (12, 3): belt},
                "moving after the button is released should not lay belts",
            )

            # Right-clicking a belt turns it a quarter turn clockwise each time,
            # coming back round after four, and turns no other belt.
            corner = (12, 1)
            for direction in ("down", "left", "up", "right", "down"):
                screen.right_click(*corner)
                screen.expect(
                    {corner: Look(arrow, outline, direction), (11, 1): belt, (12, 2): belt},
                    f"right-clicking should turn the belt to point {direction}",
                )

            # Right-clicking an empty cell does nothing.
            screen.right_click(15, 3)
            screen.hover(16, 3)
            screen.expect(
                {(15, 3): plain, (16, 3): Look(empty, outline, None)},
                "right-clicking an empty cell should leave it empty",
            )

            # Laying belts over a turned belt keeps its direction: click it, then
            # drag across it onto an empty cell.
            screen.click(*corner)
            screen.drag((10, 1), (13, 1))
            screen.wait_for(
                [corner, (11, 1), (13, 1)],
                lambda c: c[(13, 1)] == hovered_belt and c[(11, 1)] == belt
                and (c[corner].centre, c[corner].arrow) == (arrow, "down"),
                "clicking and dragging over a turned belt should not change its direction",
            )

            # Backspace wipes every belt, the route's as well as those laid by
            # hand, and leaves the source and the bin where they are.
            every_belt = [first, second, (12, 2), (12, 3), *ROUTE] + [(col, 1) for col in range(5, 13)]
            screen.press_key("BackSpace")
            screen.expect(
                {
                    **{cell: plain for cell in every_belt},
                    (13, 1): Look(empty, outline, None),
                    SOURCE: layout[SOURCE],
                    BIN: layout[BIN],
                },
                "Backspace should wipe every belt and keep the source and the bin",
            )

            # The wiped grid takes new belts, which point right again even where
            # a turned belt used to be.
            screen.click(*corner)
            screen.expect(
                {corner: hovered_belt, (11, 1): plain, (13, 1): plain, (12, 2): plain},
                "clicking after a wipe should place a fresh belt",
            )

            # R goes back to the starting layout: the route returns and the
            # belt laid since the wipe goes.
            screen.press_key("r")
            screen.expect(
                {**layout, corner: Look(empty, outline, None), **{cell: plain for cell in BESIDE_THE_ROUTE}},
                "R should put the starting route back and clear everything else",
            )

            # R reads the file as it is now, so an edited layout shows up, in
            # the middle of the grid like the first. A capital R does the same.
            write_layout("B<S\n")
            edited = {(8, 5): layout[BIN], (9, 5): belt._replace(arrow="left"), (10, 5): layout[SOURCE]}
            screen.press_key("R")
            screen.expect(
                {**{cell: plain for cell in (SOURCE, BIN, *ROUTE)}, **edited},
                "R should replace the grid with the layout now in the file",
            )

            # A layout that can't be used changes nothing, and a notice across
            # the bottom of the grid says why. The terminal gets the reason too.
            clear_foot = screen.foot()
            screen.click(*first)
            write_layout("S>?\n")
            screen.press_key("r")
            screen.hover(*untouched)
            malformed = screen.wait_for_foot(
                lambda foot: foot != clear_foot,
                "R should put up a notice when the layout can't be used",
            )
            unchanged = {first: belt, untouched: Look(empty, outline, None), SOURCE: plain, **edited}
            screen.expect(unchanged, "R should leave the grid alone when the layout can't be used")
            with open(complaints_path) as complaints:
                said = complaints.read()
            if "row 1, column 3: '?' is not a tile" not in said:
                sys.exit(f"FAIL: R should say why a layout can't be used; the app said {said!r}")

            # The notice gives the reason, so another fault reads differently.
            os.remove(layout_path)
            screen.press_key("r")
            missing = screen.wait_for_foot(
                lambda foot: foot not in (clear_foot, malformed),
                "the notice should change when a reload fails for another reason",
            )
            screen.expect(unchanged, "R should leave the grid alone when the layout is missing")

            # The notice's button closes it, and the next failure brings it back.
            screen.close_notice()
            screen.hover(*untouched)
            screen.wait_for_foot(lambda foot: foot == clear_foot, "the notice's button should close it")
            screen.press_key("r")
            screen.wait_for_foot(lambda foot: foot == missing, "the notice should come back when a reload fails again")

            # A reload that works takes the notice down.
            shutil.copy(os.path.join(ROOT, "fixtures", "line.txt"), layout_path)
            screen.press_key("r")
            screen.wait_for_foot(lambda foot: foot == clear_foot, "a reload that works should take the notice down")
            screen.expect(
                {**layout, first: plain, untouched: Look(empty, outline, None)},
                "R should load the layout once the file is usable again",
            )

            if app.poll() is not None:
                sys.exit(f"FAIL: app exited with status {app.returncode}")
        except BaseException:
            with open(complaints_path) as complaints:
                sys.stderr.write(complaints.read())
            raise
        finally:
            app.terminate()
            app.wait(timeout=TIMEOUT)

    print("window_test: ok")


if __name__ == "__main__":
    # Never click on the user's real desktop: always re-run under a private Xvfb.
    if os.environ.get("FACTORY_SANDBOX_XVFB") != "1":
        env = dict(os.environ, FACTORY_SANDBOX_XVFB="1", GDK_BACKEND="x11")
        env.pop("WAYLAND_DISPLAY", None)
        os.execvpe(
            "xvfb-run",
            ["xvfb-run", "-a", "-s", "-screen 0 1024x768x24", sys.executable, os.path.abspath(__file__)],
            env,
        )
    main()
