-- Loom rice switcher configuration.
-- Used by `loom-rice` (default TUI) or:
--   loom-rice list
--   loom-rice save "blue rice"
--   loom-rice apply "blue rice"
--
-- `files` and `commands` at the top level are shared by every rice; a rice
-- can add its own entries.  Relative file paths resolve next to this file,
-- `~/` expands to your home directory.
--
-- Snapshots are kept in ~/.local/share/loom/rices/.  Applying a rice restores
-- its saved files and then runs its commands.  Commands are the place for
-- things that are not plain config files, such as wallpaper setters or pywal.

files = {
	"~/.config/loom/config.lua",
	-- "~/.config/kitty/kitty.conf",
	-- "~/.config/foot/foot.ini",
}

commands = {
	-- run after every rice is applied, e.g. to reload apps:
	-- "pkill -USR1 kitty",
}

rices = {
	["blue rice"] = {
		files = {
			-- extra files for this rice only:
			-- "~/.config/gtk-3.0/settings.ini",
			-- "~/.config/gtk-4.0/gtk.css",
		},
		commands = {
			-- "swaybg -i ~/walls/blue.png",
			-- "pywal -i ~/walls/blue.png",
		},
	},

	-- ["warm rice"] = {
	-- 	files = { "~/.config/gtk-3.0/settings.ini" },
	-- 	commands = { "swaybg -i ~/walls/warm.png" },
	-- },
}
