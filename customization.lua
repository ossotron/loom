-- Loom rice: оформление и внешний вид loom.
-- Загружается из config.lua через обязательный include("customization.lua").
-- Цвета, рамки, заголовки, шрифты, меню, анимации и прочий внешний вид
-- меняются здесь; для rice-snapshots сохраняйте именно этот файл.

cursortheme = "xcursor-plan9"
cursorsize = 24

-- зум ----------------------------------------------------------------------
ZOOMMIN = 0.25
ZOOMMAX = 1.00
animatezoom = true
zoomduration = 0.45
zoombezier = "0.22,1.0,0.36,1.0"
movecanvasmouse_multiplier_is_affected_by_zoom = true
ZOOM_IN_TOWARDS_CURSOR = true
ZOOM_OUT_TOWARDS_CURSOR = false

-- анимации -----------------------------------------------------------------
animateclose = true
closeduration = 0.5
closebezier = "0.22,1.0,0.36,1.0"
closescale = 0.6                   -- конечный размер закрывающегося окна
closefade = 1

animatepan = true
panduration = 1
panbezier = "0.22,1.0,0.36,1.0"

inertia = true
inertiacanvas = true
inertiafriction = 5
inertialaunch = 250
inertiastop = 25
inertiamaxspeed = 100000

dragsmooth = 0.06                  -- сек: отставание окна при перетаскивании (0 = выкл)
resizesmooth = 0.05                -- сек: отставание при изменении размера (0 = выкл)
canvassmooth = 0.06                -- сек: отставание канваса при перетаскивании (0 = выкл)
snaprelease = 50                   -- px: на сколько отвести мышь, чтобы окно отлипло

-- область появления окна ---------------------------------------------------
SPAWNREGION_STYLE = 1              -- 0 = нет, 1 = прямоугольник, 2 = контур
SPAWNREGION_COLOR = "#2a2a2a"
spawnregion_innerborderpx = 3
spawnregion_outerborderpx = 7
spawnregion_inner_border_color = "#364749ff"
spawnregion_outer_border_color = "#bcf5fcff"

-- цвета --------------------------------------------------------------------
rootcolor = "#151515"
fullscreen_bg = { 1.0, 1.0, 1.0, 1.0 }

-- рамки: внешняя -> средняя -> внутренняя -> заголовок/окно -----------------
innerborderpx = 2
focused_inner_border_color = "#2a2a2aff"
unfocused_inner_border_color = "#2a2a2aff"
urgent_inner_border_color = "#2a2a2a"

middleborderpx = 2                 -- 0 = выкл
focused_middle_border_color = "#d3d3d3"
unfocused_middle_border_color = "#151515"
urgent_middle_border_color = "#d3d3d3"

outerborderpx = 2
focused_outer_border_color = "#2a2a2a"
unfocused_outer_border_color = "#2a2a2a"
urgent_outer_border_color = "#2a2a2a"

-- заголовок окна -----------------------------------------------------------
titlebar_height = 20               -- 0 = без заголовков
titlebar_padding = 4
titlebar_font = "monospace:pixelsize=16:antialias=false"

focused_titlebar_color = "#d3d3d3"
unfocused_titlebar_color = "#2a2a2a"
urgent_titlebar_color = "#d3d3d3"

focused_titlebar_text_color = "#151515"
unfocused_titlebar_text_color = "#d3d3d3"
urgent_titlebar_text_color = "#151515"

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
