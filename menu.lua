-- Loom menu: the central application launcher and window-action menu.
-- Loaded by config.lua through the required include("menu.lua").
-- Hold RMB on empty canvas, move to an entry, then release to activate it.
-- Super+R opens the menu for left-click selection or keyboard navigation.
-- Type to filter entries (including the generated All apps submenu).
--
-- Edit menu.items below to customize the entries; their order is the display order.
-- Supported item types, with examples (uncomment or copy into menu.items):
--   { name = "Browser", cmd = "firefox" },             -- launch a shell command
--   { name = "Monitor", cmd = "htop", terminal = true }, -- run in menu.terminal
--   { name = "Tools", items = {                        -- nested submenu
--       { name = "Editor", cmd = "micro", terminal = true },
--   } },
--   { separator = true },                             -- visual separator
--   { name = "All apps", apps = true },                -- generated XDG app list
--   { name = "Kill window", kill = true },             -- select a window to close
--
-- Set menu.terminal to your preferred terminal emulator (supports -e).
-- To change the Terminal launcher, also change its cmd value below.
-- Colors, font, sizing, hover delay and app-list height are configurable here.

menu = {
	font        = "monospace:pixelsize=16:antialias=false",
	terminal    = "foot",
	title       = "menu",
	width       = 220,
	row_height  = 30,
	hover_delay = 200,             -- ms before a submenu opens; 0 = immediately
	apps_max    = 6,               -- visible rows in the all-applications submenu

	colors = {
		background          = "#151515",
		text                = "#d3d3d3",
		selected_background = "#d3d3d3",
		selected_text       = "#151515",
		separator           = "#45475a",
	},

	items = {
		{ name = "Terminal", cmd = "foot" },
		{ name = "All apps", apps = true },
		{ name = "Kill window", kill = true },
	},
}
