-- Loom rice switcher configuration.
-- Used by `loom-rice` (default TUI) or:
--   loom-rice list
--   loom-rice save "blue rice"
--   loom-rice apply "blue rice"
--
-- Each rice lists the files that belong to it.  Relative paths resolve next to
-- this file, `~/` expands to your home directory.
--
-- Snapshots are kept in ~/.local/share/loom/rices/.  Saving copies the current
-- contents of the listed files into the rice's snapshot; applying copies those
-- saved contents back over the current files and then runs the rice's commands.
-- Commands are the place for things that are not plain config files, such as
-- wallpaper setters or pywal.

rices = {
	["blue rice"] = {
		files = {
			"~/.config/loom/config.lua",
			-- "~/.config/gtk-3.0/settings.ini",
			-- "~/.config/gtk-4.0/gtk.css",
		},
		commands = {
			-- "swaybg -i ~/walls/blue.png",
			-- "pywal -i ~/walls/blue.png",
		},
	},

	-- ["warm rice"] = {
	-- 	files = {
	-- 		"~/.config/loom/config.lua",
	-- 		"~/.config/gtk-3.0/settings.ini",
	-- 	},
	-- 	commands = { "swaybg -i ~/walls/warm.png" },
	-- },
}
