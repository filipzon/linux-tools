Small programmable tray utility for Linux. It creates no main window, shows an
icon in the system tray, optionally runs a command after the tray icon is clicked,
then exits.

## Build

```sh
cmake -S . -B build
cmake --build build
```

## Usage

Options:

- `--icon <path>`: optional icon file. If omitted or the file cannot be read or loaded, a built-in question-mark icon is used.
- `--action <command>`: optional command executed through `/bin/sh -c` after any tray icon activation. When omitted, the app only exits after the icon is clicked.
