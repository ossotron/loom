-- Loom rice snapshots configuration.
-- Used by `rice-snapshots` (default TUI) or:
--   rice-snapshots list
--   rice-snapshots save "blue rice"
--   rice-snapshots apply "blue rice"
--
-- All look-and-feel settings of loom itself live in ~/.config/loom/customization.lua
-- (colors, borders, titlebar, fonts, menu, animations).  Save that single file
-- in a rice to switch loom's appearance without touching config.lua.
--
-- Each rice lists the files that belong to it.  Relative paths resolve next to
-- this file, `~/` expands to your home directory.
--
-- Snapshots are kept in ~/.local/share/loom/rice-snapshots/.  Saving copies the current
-- contents of the listed files into the rice's snapshot; applying copies those
-- saved contents back over the current files and then runs the rice's commands.
-- Commands are the place for things that are not plain config files, such as
-- wallpaper setters or pywal.

rices = {
	["blue rice"] = {
		files = {
			"~/.config/loom/customization.lua",
			"~/.config/loom/menu.lua",
			-- "~/.config/gtk-3.0/settings.ini",
			-- "~/.config/gtk-4.0/gtk.css",
		},
		commands = {
			-- "swaybg -i ~/walls/blue.png",
			-- "pywal -i ~/walls/blue.png",
		},
	},
}
