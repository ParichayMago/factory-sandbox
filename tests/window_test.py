#!/usr/bin/env python3
"""Drives the real window on a private X display: hovers, clicks, drags and
right-clicks cells, then wipes the grid with Backspace, and checks the screen
shows the hover outline and belts, pointing the right way, exactly where
expected."""

import collections
import os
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
COLS, ROWS, CELL = 20, 15, 40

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

    def looks(self, cells):
        """How each cell looks, from one screenshot."""
        run("scrot", "-o", self.shot)
        pixbuf = GdkPixbuf.Pixbuf.new_from_file(self.shot)
        pixels, stride, channels = pixbuf.get_pixels(), pixbuf.get_rowstride(), pixbuf.get_n_channels()

        def colour(point):
            offset = point[1] * stride + point[0] * channels
            return tuple(pixels[offset:offset + 3])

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

    def leave_window(self):
        run("xdotool", "mousemove", str(self.outside[0]), str(self.outside[1]))

    def wait_for(self, cells, predicate, what):
        deadline = time.monotonic() + TIMEOUT
        while True:
            looks = self.looks(cells)
            if predicate(looks):
                return looks
            if time.monotonic() > deadline:
                sys.exit(f"FAIL: {what}; saw {looks}")
            time.sleep(0.1)

    def expect(self, expected, what):
        self.wait_for(list(expected), lambda looks: looks == expected, f"{what}; expected {expected}")


def main():
    if not os.path.exists(APP):
        sys.exit(f"{APP} is missing; run `make` first")

    app = subprocess.Popen([APP])
    try:
        with tempfile.TemporaryDirectory() as workdir:
            window = run("xdotool", "search", "--sync", "--onlyvisible", "--name", "^Factory Sandbox$").split()[0]
            screen = Screen(window, workdir)

            first, second, untouched = (3, 2), (17, 12), (4, 2)
            cells = [first, second, untouched]

            # The grid starts empty: every sampled cell shows the same background.
            screen.leave_window()
            empty = screen.wait_for(
                cells,
                lambda c: len(set(c.values())) == 1 and c[first] == Look(c[first].centre, c[first].centre, None)
                and c[first].centre != (0, 0, 0),
                "window never showed an empty grid",
            )[first].centre
            plain = Look(empty, empty, None)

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

            # Clicking a belt again leaves it in place.
            screen.click(*first)
            screen.expect(
                {first: hovered_belt, second: belt, untouched: plain},
                "clicking a belt again should leave it in place",
            )

            screen.leave_window()
            screen.expect(
                {first: belt, second: belt, untouched: plain},
                "the outline should go away when the pointer leaves, leaving both belts",
            )

            # Dragging lays a belt on every cell passed over, even though the
            # pointer jumps eight cells in one move, and carries on round a corner.
            screen.drag((5, 6), (12, 6), (12, 9))
            run_of_belts = [(col, 6) for col in range(5, 13)] + [(12, 7), (12, 8)]
            beside_the_run = [(4, 6), (13, 6), (8, 5), (8, 7), (11, 8), (13, 8), (12, 10)]
            screen.expect(
                {
                    **{cell: belt for cell in run_of_belts},
                    (12, 9): hovered_belt,
                    **{cell: plain for cell in beside_the_run},
                },
                "dragging should lay an unbroken run of belts and nothing beside it",
            )

            # Once the button is up, moving the pointer lays nothing more.
            screen.hover(8, 9)
            screen.expect(
                {(8, 9): Look(empty, outline, None), (10, 9): plain, (12, 9): belt},
                "moving after the button is released should not lay belts",
            )

            # Right-clicking a belt turns it a quarter turn clockwise each time,
            # coming back round after four, and turns no other belt.
            corner = (12, 6)
            for direction in ("down", "left", "up", "right", "down"):
                screen.right_click(*corner)
                screen.expect(
                    {corner: Look(arrow, outline, direction), (11, 6): belt, (12, 7): belt},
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
            screen.drag((10, 6), (13, 6))
            screen.wait_for(
                [corner, (11, 6), (13, 6)],
                lambda c: c[(13, 6)] == hovered_belt and c[(11, 6)] == belt
                and (c[corner].centre, c[corner].arrow) == (arrow, "down"),
                "clicking and dragging over a turned belt should not change its direction",
            )

            # Backspace wipes every belt laid so far, wherever it is.
            every_belt = [first, second, (12, 7), (12, 8), (12, 9)] + [(col, 6) for col in range(5, 13)]
            screen.press_key("BackSpace")
            screen.expect(
                {**{cell: plain for cell in every_belt}, (13, 6): Look(empty, outline, None)},
                "Backspace should wipe every belt",
            )

            # The wiped grid takes new belts, which point right again even where
            # a turned belt used to be.
            screen.click(*corner)
            screen.expect(
                {corner: hovered_belt, (11, 6): plain, (13, 6): plain, (12, 7): plain},
                "clicking after a wipe should place a fresh belt",
            )

            if app.poll() is not None:
                sys.exit(f"FAIL: app exited with status {app.returncode}")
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
