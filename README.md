# Loom

## HEAVILY W.I.P.

Loom is still under heavy development. Expect unfinished features, bugs and breaking configuration changes.

A lightweight Wayland compositor with a zoomable, free-form canvas, written in C and configured in Lua. Built on wlroots, Loom is a continuation of Eve that focuses on a flexible desktop and highly customizable window decorations.

## Features

- **The menu is the central idea of Loom.** A mouse-first desktop built around one configurable, searchable root menu: launch applications, run commands, navigate submenus and close windows without relying on a conventional panel or separate app launcher. Hold the right mouse button on empty canvas, move to an entry, and release to activate it, or open with `Super+R` and select with a left click. Type to filter, including the generated XDG application list. Your menu, your workflow.
- Pan and zoom an open canvas instead of being confined to a fixed desktop layout.
- Move, resize, snap and focus windows with the mouse or keyboard; organize windows with tags.
- Three-finger touchpad swipes for panning and pinch gestures for zooming.
- Configurable zoom, panning and window-close animations, drag smoothing and inertia.
- Three independent window borders, configurable fonts and colors, full-width or compact tab titlebars.
- Lua configuration with live reloading, includes and an integrated `rice-snapshots` utility for saving and restoring desktop configurations.
- XWayland support and optional tiling at build time.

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

Configuration reloads when watched files are saved, with `Super+Shift+R`, or on `SIGHUP`. The example `menu.lua` includes commented instructions for adding commands, submenus and terminal applications.

### Default controls

| Input | Action |
| --- | --- |
| Hold right mouse button on empty canvas | Open the menu; release on an item to activate it |
| Super+R, then left-click an item | Open and use the menu without holding a mouse button |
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

**One compositor, your entire collection of desktop setups.** A rice is a coordinated desktop appearance and workflow: colors, fonts, window borders, terminal theme, GTK settings, status bar and anything else you customize. Loom ships with `rice-snapshots`, a standalone tool that saves and switches your complete setups, not just Loom's colors.

Each named rice defines the actual configuration files it owns. Saving copies their current contents into a separate snapshot. Applying restores those exact files and runs any optional commands you list (for instance, reloading a terminal or a bar). You can keep different styles ready to switch between without maintaining separate home directories or manually copying dotfiles. Loom's live configuration reload updates its appearance when its files change; other applications may need their own reload command.

### Set up two rices

Edit `${XDG_CONFIG_HOME:-$HOME/.config}/loom/rice-snapshots.lua`. Define a separate `files` and `commands` table for each named rice, just like in the default configuration:

```lua
rices = {
    ["midnight"] = {
        files = {
            "~/.config/loom/customization.lua",
            "~/.config/loom/menu.lua",
            -- "~/.config/foot/foot.ini",
            -- "~/.config/gtk-3.0/settings.ini",
            -- "~/.config/gtk-4.0/gtk.css",
        },
        commands = {
            -- "swaybg -i ~/walls/midnight.png",
        },
    },
    ["paper"] = {
        files = {
            "~/.config/loom/customization.lua",
            "~/.config/loom/menu.lua",
            -- "~/.config/foot/foot.ini",
            -- "~/.config/gtk-3.0/settings.ini",
            -- "~/.config/gtk-4.0/gtk.css",
        },
        commands = {
            -- "swaybg -i ~/walls/paper.png",
        },
    },
}
```

Only include files that exist on your machine and that you want each rice to control. Add configuration files for any other applications as needed. The names are yours to choose; each rice has its own saved contents, even if the file lists are identical.

1. Customize your desktop for the first rice, then run `rice-snapshots save midnight`.
2. Change the colors, terminal configuration and other selected files to create the second rice. Run `rice-snapshots save paper`.
3. Run `rice-snapshots apply midnight` or `rice-snapshots apply paper` to switch back and forth. Save again whenever you want to update a named snapshot.

### Interactive rice manager

```sh
rice-snapshots
```

Navigate with the arrow keys, press `Enter` to apply the selected rice, `s` to save the current configuration to that slot, `d` to delete a saved snapshot, `r` to reload the configuration, and `q` to quit. No need to remember CLI arguments.

### CLI

```sh
rice-snapshots list            # show configured rices and whether they are saved
rice-snapshots save midnight   # capture the current files
rice-snapshots apply midnight  # restore the saved files and run configured commands
rice-snapshots delete midnight # delete that saved snapshot, not the live files
```

Snapshots are stored in `${XDG_DATA_HOME:-$HOME/.local/share}/loom/rice-snapshots/`. Applying a rice overwrites its listed live configuration files, so save changes you want to keep before switching. The `commands` list can run local shell commands after restore; it is optional.

## License and credits

Loom is based on Eve by [@ohto121](https://github.com/ohto121). Thanks for creating Eve.

Distributed under GPL-3.0-or-later. See [LICENSE](LICENSE) and the accompanying upstream license files for the original copyright notices and license terms.
