# Factory automation sandbox

A blank grid is enough to get started. A tiny ASCII layout in fixtures/line.txt gives a conveyor route from a source to a bin.

The Linux desktop environment has GTK 3, Cairo and SDL2 development files. Xvfb and xdotool are installed for headless interaction tests.

## Build and run

The app is C with GTK 3 and Cairo.

```
make run    # build and open the window
make test   # grid unit tests, then a test that drives the real window with mouse and keyboard under Xvfb
```

The window opens on an empty 20 x 15 grid. The cell under the cursor is outlined; left-click to place a belt there, or hold the button and drag to lay a run of them. Every belt has a direction, shown by its arrow. New belts point right; right-click a belt to turn it a quarter turn clockwise. Backspace wipes every belt off the grid.
