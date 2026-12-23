-- Loom menu: внешний вид и содержимое меню (Win+R / правая кнопка по фону).
-- Загружается из config.lua через обязательный include("menu.lua").

-- меню ---------------------------------------------------------------------
-- Единственный способ запускать программы и закрывать окна.
-- Открывается по Win+R или правой кнопкой по пустому месту.
--   программа:   { name = "...", cmd = "..." }
--   в терминале: { name = "...", cmd = "...", terminal = true }
--   подменю:     { name = "...", items = { ... } }
--   разделитель: { separator = true }
--   закрыть окно: { name = "...", kill = true } -- клик по окну закрывает его
--   все приложения: { name = "...", apps = true } -- XDG .desktop, прокрутка колесом
menu = {
	font        = "monospace:pixelsize=16:antialias=false",
	terminal    = "foot",
	title       = "menu",
	width       = 220,
	row_height  = 30,
	hover_delay = 200,             -- мс до открытия подменю; 0 = сразу
	apps_max    = 6,               -- видимых строк в подменю "все приложения"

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
