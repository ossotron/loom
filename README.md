# Loom

A lightweight Wayland compositor with a zoomable, free-form canvas, written in C and configured in Lua. Built on wlroots, Loom is a continuation of Eve that focuses on a flexible desktop and highly customizable window decorations.

## Features

- Pan and zoom an open canvas instead of being confined to a fixed desktop layout.
- Move, resize, snap and focus windows with the mouse or keyboard; organize windows with tags.
- Three-finger touchpad swipes for panning and pinch gestures for zooming.
- Configurable zoom, panning and window-close animations, drag smoothing and inertia.
- Three independent window borders, configurable fonts and colors, full-width or compact tab titlebars.
- Searchable right-click menu with custom commands, nested menus and a generated XDG application list.
- Lua configuration with live reloading, includes and an integrated `rice-snapshots` utility for saving and restoring desktop configurations.
- XWayland support and optional tiling at build time.

Loom is currently in active development.

## Building

You need a C compiler, `make`, `pkg-config`, and development packages providing:

- `wlroots-0.20` (the 0.20 series)
- `wayland-server`, `wayland-protocols`, `wayland-scanner`
- `xkbcommon`, `libinput`, `fcft`, `pixman-1`, `lua` (5.3 or newer)
- `xcb`, `xcb-icccm` and XWayland for X11 application support

Package names vary by distribution. XWayland and tiling can be disabled or adjusted in `config.mk` and `modules.mk` respectively.

```sh
git clone https://github.com/ossotron/loom.git
cd loom
make
sudo make install
```

This installs `loom`, `rice-snapshots` and a Wayland session entry. To set up the example configuration without replacing existing personal files:

```sh
config_dir="${XDG_CONFIG_HOME:-$HOME/.config}/loom"
mkdir -p "$config_dir"
for file in config.lua customization.lua menu.lua rice-snapshots.lua; do
    [ -e "$config_dir/$file" ] || cp "$file" "$config_dir/$file"
done
```

Adjust monitor, keyboard and application settings in the copied files before starting. The example menu uses `foot` as its terminal. Install the applications you want to launch, or change the menu commands. `wpctl` and `brightnessctl` are optional for the example media-key bindings.

Select **Loom** from your display manager's Wayland sessions, or run `loom` from a TTY. Make sure your system has a working Wayland session/seat setup.

## Configuration

| File | Purpose |
| --- | --- |
| `config.lua` | Input, monitor rules, keybindings and autostart |
| `customization.lua` | Colors, borders, titlebars, zoom and animations |
| `menu.lua` | Application menu, layout and commands |
| `rice-snapshots.lua` | Saved desktop configurations and associated files |

Configuration reloads when watched files are saved, with `Super+Shift+R`, or on `SIGHUP`. For example, choose a compact titlebar with:

```lua
titlebar_style = "tab"  -- "full" for a full-width titlebar
titlebar_height = 22    -- 0 to hide titlebars
```

### Default controls

| Input | Action |
| --- | --- |
| Right-click empty canvas / Super+R | Open application menu |
| Left-drag empty canvas | Pan canvas |
| Scroll | Zoom canvas (use Super+scroll over a window) |
| Super+left/right drag on window | Move/resize window |
| Super+Z | Zoom overview |
| Super+Home | Return to canvas home |
| Super+1–9 | Select tag |
| Super+Shift+R | Reload configuration |
| Super+Shift+E | Exit Loom |

All bindings can be customized in Lua.

## Rice snapshots

Run `rice-snapshots` for its interactive TUI, or use the CLI:

```sh
rice-snapshots list
rice-snapshots save "blue rice"
rice-snapshots apply "blue rice"
```

Define each rice's files and optional commands in `rice-snapshots.lua`. Applying a saved rice restores its configured files, so save any changes you want to keep first. Snapshots are stored locally under the XDG data directory.

## License and credits

Loom is based on Eve by wh1tepearl and umix11. Eve builds on code from dwl, dwm, sway and tinywl. Thanks to the original authors and contributors.

Distributed under GPL-3.0-or-later. See [LICENSE](LICENSE) and the accompanying upstream license files for the original copyright notices and license terms.
