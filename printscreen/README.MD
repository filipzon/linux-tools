# Screen capture

Quick and lightweight wayland only screen capturing framework with automatic object detection.
So far Labwc tested only.

`print_screen.sh` captures the displays, lets you select a region, and copies it
to the Wayland clipboard as a PNG. Click to select the auto detected rectangle, drag
to select a custom region, or press Escape to cancel. `print_screen_delayed.sh`
does the same after a three-second delay.

![Screen capture selection demonstration](animation.gif)

When using the selector's `--script SCRIPT` option, the selected crop remains
visible in a one-pixel red-and-blue frame while the script runs, and other monitor overlays
close. Clicks outside the frame pass through to the desktop; a new left click
inside the frame cancels the script.

## Requirements

Install the runtime and build dependencies, including `wf-recorder` for recording:

```sh
sudo apt install grim wlr-randr wl-clipboard imagemagick build-essential pkg-config libsdl2-dev libsdl2-image-dev libwayland-dev wf-recorder
```

Build the selection tool:

```sh
make -C detection
```

## Labwc configuration

Add these entries inside the existing `<keyboard>` element in
`~/.config/labwc/rc.xml`, replacing the paths with the absolute paths to your
scripts. Add `<default />` inside `<keyboard>` if you also want labwc's default
keybindings.

```xml
<keybind key="Print">
  <action name="Execute" command="/home/USER/path/to/print_screen/print_screen.sh" />
</keybind>
<keybind key="S-Print">
  <action name="Execute" command="/home/USER/path/to/print_screen/print_screen_delayed.sh" />
</keybind>
```

`Print` captures immediately; `Shift+Print` waits three seconds. Reload the
configuration with `labwc --reconfigure`. See the [labwc configuration guide](https://labwc.github.io/getting-started.html)
for a complete `rc.xml` example.

If the selection windows appear as taskbar buttons, add this rule inside the
existing `<windowRules>` element in `~/.config/labwc/rc.xml` (or create the
element inside `<labwc_config>`):

```xml
<windowRule title="Wybor obszaru" skipTaskbar="yes" />
```

Run `labwc --reconfigure` to apply it. This hides the windows from taskbars
that use the foreign-toplevel protocol; see the [labwc window rule documentation](https://labwc.github.io/labwc-config.5.html).

# Recording

`record_screen.sh` additionally requires `wf-recorder` and `scriptable_tray`.
Its audio source, output directory and tray executable use machine-specific
paths and must be adjusted before use.
