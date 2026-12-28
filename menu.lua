-- Loom menu: appearance and entries (Win+R / right-click the background).
-- Loaded by config.lua through the required include("menu.lua").

-- Menu ---------------------------------------------------------------------
-- The menu is the only way to launch programs and close windows.
-- Open with Win+R or by right-clicking an empty area.
--   application:  { name = "...", cmd = "..." }
--   in terminal:  { name = "...", cmd = "...", terminal = true }
--   submenu:      { name = "...", items = { ... } }
--   separator:    { separator = true }
--   close window: { name = "...", kill = true } -- click a window to close it
--   all applications: { name = "...", apps = true } -- XDG .desktop, scroll with the mouse wheel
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
		{ name = "All apps", apps = true },
		{ separator = true },
		{ name = "Firefox",  cmd = "firefox" },
		{ name = "Терминал", cmd = "foot" },
		{ name = "Файлы",    cmd = "thunar" },
		{ separator = true },
		{ name = "Закрыть окно", kill = true },
		{ name = "Интернет", items = {
			{ name = "Chromium", cmd = "chromium" },
			{ name = "Telegram", cmd = "telegram-desktop" },
		}},
		{ name = "Мультимедиа", items = {
			{ name = "mpv",  cmd = "mpv --player-operation-mode=pseudo-gui" },
			{ name = "GIMP", cmd = "gimp" },
			{ name = "OBS",  cmd = "obs" },
		}},
		{ name = "Система", items = {
			{ name = "htop", cmd = "htop", terminal = true },
			{ name = "Питание", items = {
				{ name = "Перезагрузить", cmd = "sudo shutdown -r", terminal = true },
				{ name = "Выключить",     cmd = "sudo shutdown -p", terminal = true },
			}},
		}},
	},
}
