### PREREQUISITES

sudo apt install libsdl2-dev libsdl2-image-dev 

The displayer creates one fullscreen window per monitor. Put
one PPM image per monitor in `/tmp/captures/`, named after the Wayland
connector, for example `/tmp/captures/HDMI-A-2.ppm`.

By default detection shows its result immediately. Run `./displayer --debug`
to animate the detector's work while the pointer moves: yellow marks
the initial same-colour runs, red/cyan the left/right probes, orange/green the
top/bottom probes, and white the pointer origin and final match.

Each completed detection replaces the previous region. Press and release the
left mouse button to return the last detected rectangle, or drag to select a
custom rectangle. Escape exits without a rectangle.
Run `./displayer --transparent` to see the desktop behind the selection and
probe lines. The captured images are still used for rectangle detection.
`--transparent` and `--debug` can be combined.
Run `./displayer --help` (or `--halp`) to list flags. Unknown arguments also
print this help and exit with an error.
The default `--format magick` output is `<monitor> <width>x<height>+<x>+<y>`,
with coordinates relative to that monitor's capture (for example,
`HDMI-A-1 640x480+100+50`). `--format wf-recorder` outputs absolute desktop
geometry as `<x>,<y> <width>x<height>` (for example, `1700,50 640x480`).
