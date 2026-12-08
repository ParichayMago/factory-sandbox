#!/usr/bin/env python3
"""Drives the real window on a private X display: checks it opens on the route
in fixtures/line.txt, then hovers, clicks, drags and right-clicks cells, wipes
the belts with Backspace and reloads the layout with R, and checks the screen
shows the hover outline, the belts, pointing the right way, and the source and
bin exactly where expected, and a notice when a reload fails. Then watches the
parts the source feeds in step along the belts, one setting off every second."""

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
# The cells a part goes through on its way from the source to the bin, in order.
PATH = [SOURCE, *ROUTE, BIN]

# How long a part stays on each cell, in seconds, how many steps apart parts
# leave the source, and the colour of the crate a part is drawn as. Must match
# src/main.c.
STEP = 0.5
STEPS_PER_FEED = 2
PART = (102, 215, 120)


def convoy(path, step):
    """The cells with a part on them this many steps after the first part was
    fed onto an empty route: every part a step further on each step, and a new
    one on the source every STEPS_PER_FEED steps."""
    return sorted(path[at] for at in range(step % STEPS_PER_FEED, min(step, len(path) - 1) + 1, STEPS_PER_FEED))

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

    def looks_now(self, cells):
        """How each cell looks, from one screenshot."""
        colour = self.colours()

        def look(cell):
            x, y = self.cell_centre(*cell)
            centre = colour((x, y))
            matching = frozenset(o for o in WING_OFFSETS if colour((x + o[0], y + o[1])) == centre)
            arrow = None if len(matching) == len(WING_OFFSETS) else ARROWS.get(matching, "unclear")
            return Look(centre, colour(self.cell_edge(*cell)), arrow)

        return {cell: look(cell) for cell in cells}

    def looks(self, cells):
        """How each cell looks with no part on it. A part hides the middle of
        the cell it is on, and while there is a route there are always parts
        on it, so a cell seen under a part is looked at again once the part
        has stepped off. A part that stays put is left in the look."""
        looks = self.looks_now(cells)
        deadline = time.monotonic() + 2 * STEP
        while time.monotonic() < deadline:
            covered = [cell for cell in cells if looks[cell].centre == PART]
            if not covered:
                break
            time.sleep(0.1)
            looks.update((cell, look) for cell, look in self.looks_now(covered).items() if look.centre != PART)
        return looks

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

    def wait_until(self, read, predicate, what, timeout=TIMEOUT):
        deadline = time.monotonic() + timeout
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

    def part_cells(self):
        """Which cells on and beside the route show a part, from one
        screenshot."""
        looks = self.looks_now([*PATH, *BESIDE_THE_ROUTE])
        return sorted(cell for cell, look in looks.items() if look.centre == PART)

    def wait_for_parts(self, cells, what, timeout=TIMEOUT):
        """Waits until there are parts on exactly these cells."""
        self.wait_until(self.part_cells, lambda seen: seen == sorted(cells), f"{what}; expected {cells}", timeout)

    def follow_parts(self, frames, what):
        """Watches the parts, last seen on the cells in the first of these
        frames, go through the rest. Every frame must be seen in turn with
        nothing else in between, and each must last about a step."""
        frames = [sorted(frame) for frame in frames]
        at, arrivals = 0, []
        deadline = time.monotonic() + TIMEOUT
        while at < len(frames) - 1:
            seen = self.part_cells()
            if seen == frames[at + 1]:
                at += 1
                arrivals.append(time.monotonic())
            elif seen != frames[at] or time.monotonic() > deadline:
                sys.exit(f"FAIL: {what}: after parts on {frames[at]} there should be parts on {frames[at + 1]}; "
                         f"saw them on {seen}")
            time.sleep(0.05)

        # The first arrival opens the first full step that was watched.
        steps = len(arrivals) - 1
        took = arrivals[-1] - arrivals[0]
        if steps > 0 and not 0.8 * STEP * steps < took < 1.5 * STEP * steps:
            sys.exit(f"FAIL: {what}: the parts took {took:.2f} s over {steps} steps; each should take {STEP} s")

    def parts_stay(self, cells, steps, what):
        """Checks there are parts on exactly these cells now, and for this
        many steps' time from now."""
        until = time.monotonic() + steps * STEP
        while time.monotonic() < until:
            seen = self.part_cells()
            if seen != sorted(cells):
                sys.exit(f"FAIL: {what}; expected parts to stay on {cells} but saw them on {seen}")
            time.sleep(0.1)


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

            # The source feeds parts in without being asked, one a second,
            # and each goes a cell at a time along the belts to the bin, which
            # takes it. So the starting route, running since R put it back,
            # carries a few parts at once, two cells apart.
            if PART in (empty, outline, arrow, belt.edge, layout[SOURCE].edge, layout[BIN].edge):
                sys.exit(f"FAIL: a part should not be the colour of anything else on the grid; it is {PART}")
            full = len(PATH) - 1
            screen.wait_for_parts(convoy(PATH, full), "the starting route should fill with parts from the source")
            screen.follow_parts(
                [convoy(PATH, full + step) for step in range(7)],
                "parts should step along the route two cells apart, one leaving the source every second",
            )

            # Parts follow the belts as they are when they reach them. Turn one
            # belt to point off the route, and the source holds on to the part
            # it has just fed in and feeds no more, so that nothing sets off
            # towards the gap. The parts already on the belts short of the gap
            # close up behind it, one to a cell, while those past it finish.
            # The belt is turned as a part appears on the source; should the
            # click land a step late, there is no part on the source to hold.
            turned = PATH[4]
            queues = [sorted([SOURCE, *PATH[3:5]]), sorted(PATH[3:5])]
            screen.right_click(*turned)
            queue = screen.wait_until(
                screen.part_cells,
                lambda seen: seen in queues,
                f"with a belt turned off the route, the source should hold its part and the parts on the belts "
                f"queue behind the gap; expected one of {queues}",
            )
            screen.parts_stay(queue, 4, "parts held up by a gap in the route should wait where they are")

            # A part on a belt hides its arrow and nothing else.
            if screen.looks_now([PATH[3]])[PATH[3]] != Look(PART, layout[PATH[3]].edge, None):
                sys.exit("FAIL: a part should sit in the middle of the belt it is on")

            # Turn the belt back and they all set off together, the source
            # feeds again, and the route settles back to parts two cells apart.
            for _ in range(3):
                screen.right_click(*turned)
            moved_up = [PATH[PATH.index(cell) + 1] for cell in queue]
            screen.follow_parts(
                [queue, [*moved_up, SOURCE]],
                "every part held up should set off together once the route is whole, and the source feed again",
            )
            screen.wait_for_parts(convoy(PATH, full), "the route should fill with evenly spaced parts again")
            screen.follow_parts(
                [convoy(PATH, full + step) for step in range(3)],
                "parts should step along the mended route two cells apart",
            )

            # Backspace wipes the parts along with the belts, and with no route
            # the source feeds nothing in.
            wiped = {SOURCE: layout[SOURCE], BIN: layout[BIN], **{cell: plain for cell in ROUTE}}
            screen.press_key("BackSpace")
            screen.wait_for_parts([], "Backspace should take the parts away with the belts at once", timeout=STEP)
            screen.expect(
                {**wiped, turned: Look(empty, outline, None)},
                "Backspace should leave the source and the bin with nothing between them",
            )
            screen.parts_stay([], 3, "the source should feed nothing in while there are no belts")

            # Belts that don't reach the bin are not a route: these run from
            # the source to the cell above the bin, but the last points past it.
            above_bin = (BIN[0], BIN[1] - 1)
            by_hand = [SOURCE, PATH[1], (9, 4), (10, 4), (11, 4), above_bin, BIN]
            screen.drag(by_hand[1], (11, 4))
            screen.right_click(11, 4)
            screen.click(*above_bin)
            screen.expect(
                {
                    **{cell: belt for cell in by_hand[1:4]},
                    (11, 4): layout[turned],
                    above_bin: Look(arrow, outline, "right"),
                    SOURCE: layout[SOURCE],
                    BIN: layout[BIN],
                },
                "belts laid by hand should run from the source to the cell above the bin",
            )
            screen.parts_stay([], 3, "the source should feed nothing in while the belts don't reach the bin")

            # Once the last belt points into the bin there is a route, and
            # parts set off along it by themselves: the first at the next
            # step, then one a second behind it until the route is full.
            screen.right_click(*above_bin)
            screen.wait_for_parts([SOURCE], "the source should feed a part in once a route is laid", timeout=2 * STEP)
            screen.follow_parts(
                [convoy(by_hand, step) for step in range(len(by_hand) + 3)],
                "parts should set off one a second along the route laid by hand",
            )

            # R clears the parts along with everything else, and the route it
            # brings back fills up from the source again.
            screen.press_key("r")
            screen.wait_until(
                screen.part_cells,
                lambda seen: seen in ([], [SOURCE]),
                "R should clear the parts off the belts at once",
                timeout=STEP,
            )
            screen.wait_for_parts([SOURCE], "the source should feed a part into the route R brought back")
            screen.follow_parts(
                [convoy(PATH, step) for step in range(5)],
                "parts should set off one a second along the route R brought back",
            )
            screen.expect(
                {**layout, above_bin: Look(empty, outline, None), (11, 4): plain},
                "R should put the starting route back in place of the belts laid by hand",
            )

            # A layout with no source gets no parts.
            write_layout(">B\n")
            screen.press_key("r")
            screen.expect(
                {(9, 5): belt, (10, 5): layout[BIN], SOURCE: plain, PATH[1]: plain},
                "R should load a layout with no source",
            )
            screen.parts_stay([], 3, "there should be no parts on a layout with no source")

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
