# Factory automation sandbox

The app starts on the tiny ASCII layout in fixtures/line.txt: a conveyor route from a source to a bin.

The Linux desktop environment has GTK 3, Cairo and SDL2 development files. Xvfb and xdotool are installed for headless interaction tests.

## Build and run

The app is C with GTK 3 and Cairo.

```
make run    # build and open the window
make test   # grid, layout and part unit tests, then a test that drives the real window with mouse and keyboard under Xvfb
```

The window opens on a 20 x 12 grid with the route from fixtures/line.txt in the middle of it, and above the grid, at the top left of the window, a line that counts the parts BIN has taken. The blue tile marked FEED is the source, the end that feeds items in, the red tile marked BIN is the end that takes them, and the belts between them point from the one to the other. The app reads the file from the directory it is run in, as `make run` does from here; if the file is missing or malformed it says why and exits.

In the file, the picture is the lines before the first blank line: `S` is the source, `B` the bin, `>` `v` `<` `^` belts carrying items that way, and `.` an empty cell. Every row must be the same width, and the picture can be anything up to the size of the grid. Lines after the blank line are notes.

The cell under the cursor is outlined; left-click to place a belt there, or hold the button and drag to lay a run of them. Every belt has a direction, shown by its arrow. New belts point right; right-click a belt to turn it a quarter turn clockwise. Backspace wipes every belt off the grid, including the route's. The source and the bin stay where they are: belts can't be laid over them and they don't turn. R goes back to the starting layout: it reads fixtures/line.txt again, as the file is at that moment, and replaces everything on the grid with it. If the file can't be used, the grid stays as it is and a notice across the bottom of the grid gives the reason, which is also printed in the terminal. The notice lies over the bottom row of the grid until its close button is clicked or a reload works.

FEED sends parts along the route by itself. Whenever the belts lead from the source all the way to the bin, a part, drawn as a green crate, appears on FEED once a second. Each part steps along the belts one cell at a time, half a second a cell, until it reaches BIN, which takes it. So a route carries several parts at once, two cells apart: three or four on the starting route. The source hands each part to a belt beside it that leads to the bin, the first it finds looking right, down, left, then up. Each belt carries its part onto the cell the belt points at, if that is another belt or the bin, but never onto a belt pointing straight back at it, nor onto a cell that already has a part.

BIN takes every part that reaches it: the part shows on BIN for one step, and at the next it is gone. The line above the grid counts them; it has its own strip of the window, so it covers no cell. It starts at `Parts in BIN: 0` and goes up by one as each part goes. Only parts that BIN takes are counted. Backspace takes the parts on the belts away uncounted and keeps the count, since the bin stays; a part that is on BIN at that moment has reached it, and is counted as it goes. R starts the count again from 0, and does so even when the file can't be used and the grid stays as it is. If the layout has several bins, the one count is of the parts all of them have taken.

Without a route from FEED to BIN, no parts set off: not with the belts wiped, nor with belts that stop short of the bin or go round in a circle. A route laid by hand gets its first part at the next step after its last belt is in place. If the route is broken while parts are on it, FEED waits: it feeds no more in and holds on to a part it has just put out, so nothing sets off towards the gap. The parts already on the belts go as far as the belts take them and queue there, one to a cell, and they all go on together once the route reaches BIN again. Backspace takes the parts away along with the belts, and R clears them with everything else. If the layout has several sources, every one that has a route feeds parts in.
