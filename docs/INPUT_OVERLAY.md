# Customizable Input Overlay (Keyboard / Mouse / Gamepad)

The `input_overlay` scene displays live keystrokes, mouse buttons, mouse movement radar, analog sticks, triggers, D-pad, press counters, KPS (keys-per-second), and recent input history.

![Input Overlay](../screenshots/12_input_overlay.png)

## Quick Launch
```bash
# Windowed transparent overlay
voams --transparent --single input_overlay

# Headless OBS Browser Source (zero window on your desktop!)
voams --headless --obs-port 8080 --transparent --single input_overlay
```

## Global Input Capture on Linux Wayland (`evdev`)
For security, Wayland prevents unfocused windows from receiving keyboard events via SDL. To track your keypresses & gamepad while playing a game in another window (or while running `--headless`), `input_overlay` reads Linux `/dev/input/event*` devices directly.

Grant read permission once by adding your user to the `input` group:
```bash
sudo usermod -aG input $USER
```
Then **log out and log back in**. You'll see `evdev: N devices` in the bottom-right status strip, and hot-plugged gamepads are auto-detected every ~2.5 seconds.

## Customizing Your Layout (`configs/input_overlay.conf`)
Edit `configs/input_overlay.conf` (in `voams-engine/`, or `~/.config/voams/input_overlay.conf`) and save — the overlay **hot-reloads live**!

> **Interactive Drag Tip:** Click and drag any key, stick, trigger, or D-pad directly inside the `voams` window to visually arrange it and read its exact `x` and `y` coordinates from the yellow preview badge at the bottom!

### Widget Syntax
```text
label   <text>           <x> <y> <scale> [RRGGBB]
key     <CODE>   <label> <x> <y> <w> <h> [RRGGBB]
stick   <LEFT|RIGHT> <label> <cx> <cy> <radius> [RRGGBB]
trigger <L2|R2>  <label> <x> <y> <w> <h> [RRGGBB]
dpad                     <cx> <cy> <size> [RRGGBB]
```

### Supported Codes
- **Keyboard:** `A`–`Z`, `0`–`9`, `F1`–`F4`, `ESC`, `TAB`, `SPACE`, `ENTER`, `BACKSPACE`, `CAPSLOCK`, `LSHIFT`, `RSHIFT`, `LCTRL`, `RCTRL`, `LALT`, `RALT`, `UP`, `DOWN`, `LEFT`, `RIGHT`
- **Mouse:** `LMB`, `RMB`, `MMB`, `MB4`, `MB5`
- **Gamepad:** `GP_A` (`SOUTH`), `GP_B` (`EAST`), `GP_X` (`WEST`), `GP_Y` (`NORTH`), `LB` (`L1`), `RB` (`R1`), `BACK` (`SELECT`), `START`, `L3`, `R3`, `DPAD_UP`, `DPAD_DOWN`, `DPAD_LEFT`, `DPAD_RIGHT`

### Minimal WASD-Only Example
Want just WASD + Shift + Space + Mouse for an FPS stream? Replace `configs/input_overlay.conf` with:
```text
key W W      122 100 60 60 4c8bf5
key A A       56 166 60 60 4c8bf5
key S S      122 166 60 60 4c8bf5
key D D      188 166 60 60 4c8bf5
key LSHIFT S  56 232 90 50 3fc785
key SPACE SP 152 232 96 50 3fc785
key LMB LMB  270 100 64 90 3fc785
key RMB RMB  340 100 64 90 3fc785
```
