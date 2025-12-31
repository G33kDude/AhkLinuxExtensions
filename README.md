# AhkLinuxExtensions

The [original AutoHotkeyX](
https://appdb.winehq.org/objectManager.php?sClass=version&iId=17738) was a fork
of AutoHotkey published in 2009 by user tinku99. This revival project takes a
different angle on the idea, implementing the integration as a hybrid Windows
DLL / Linux SO instead of as an entire fork. This allows the library to be used
with new versions of AHK as they come out, instead of requiring ongoing fork
maintenance.


## Installation

1. Install Wine
   1. The specific version of wine doesn't matter much. For "any version", just
      grab whatever is in your latest package repo.
   2. For the latest Wine, or for doing development on this project, install
      the organization's repos as instructed on [their website](
      https://www.winehq.org).
2. Run `winecfg` to initialize your Wine environment
3. Install `libxdo3` and `libffi8`
4. Start your script `wine64 AutoHotkey64.exe test.ahk`
   1. Using the plain `wine` wrapper to automatically select
      bitness can interfere with printing to stdout.
   2. Wine will print debug information to stderr by default. This can be
      suppressed by providing the environment variable `WINEDEBUG=-all`.
5. Configure an alias for ease of use. This may need to be adjusted if you use
   a shell other than bash.
   ```bash
   echo 'alias ahk="WINEDEBUG=-all wine64 ~/path/to/AutoHotkey64.exe"' >> ~/.bashrc
   source ~/.bashrc
   ```

## Development

Option 1: Docker

1. Install Docker: https://docs.docker.com/engine/install/
2. Run `docker compose run --rm make` to generate the `.dll.so` file.
3. When needed, run `docker compose run --rm make clean` to delete any build
   artifacts and ensure no caching has occurred.

Option 2: Lots of stuff

## Contribution Primer

### X11 Threading

Although it is possible to invoke `X11` library functions from AutoHotkey
directly through the `SoCall` interface, this severely limits what we can do
with AHK. The `X11` library requires you to make all calls to a display
connection from a single thread, or else you will face obscure bugs and
intermittent crashes. For a script that does not listen for X events (e.g. a
script with not hotkeys) this could be alright, but for a script that must
listen for events this means that AHK must always run a blocking event loop.

To avoid that, we avoid using SoCall for `X11` functions and instead spawn a
dedicated `X11` event thread that listens to a work queue and returns events and
results asynchronously by Windows Message.

### Keycode

A hardware-oriented number (8-255) representing the physical key on the
keyboard. It's like "row 2, column 4" on the key matrix. Keycodes don’t change
when you change your keyboard layout.

Example: On a US layout, the keycode for the key just left of "S" might always
be 38, regardless of whether your layout says that's "A", "Ä", or something
else.

### Keysym

A symbolic value representing the meaning of a key given the current layout and
modifiers. Defined in `<X11/keysymdef.h>` (e.g. `XK_A`, `XK_a`, `XK_Shift_L`,
`XK_Control_R`). Keysyms map to characters or special functions ("a", "F1",
"Left Arrow", "Shift"). The mapping from keycode to keysym depends on your
keyboard layout and active modifiers.

### How they relate

X11 translates that keycode into one or more keysyms, based on your keyboard
layout, modifiers (Shift, AltGr, etc.), and the current "group" (e.g. Latin
letters vs Cyrillic letters).
