-- eve: конфигурация. Перечитывается при сохранении файла, по SIGHUP
-- или по MODKEY+Shift+r. Не указанные здесь значения берутся по умолчанию.
-- Цвета: "#RRGGBB", "#RRGGBBAA", таблица {r, g, b, a} (0..1) или 0xRRGGBBAA.
-- Конфиг можно разбить на файлы (пути относительно текущего файла):
--   include("config.d/keys.lua") -- один файл
--   include_dir("config.d")      -- все *.lua из каталога по алфавиту

-- общее --------------------------------------------------------------------
sloppyfocus = true                 -- фокус следует за мышью
tabletmaptosurface = true
bypass_surface_visibility = false
tablet_area = { 0.4, 0.4, 0.4, 0.4 }
TAGCOUNT = 9
CENTER_NEW_WINDOWS = false
SNAP_GAP = 2                       -- зазор между окнами, прилипшими друг к другу
log_level = "error"

-- автозапуск: каждая команда выполняется один раз при входе в сессию,
-- после того как сокет Wayland готов. Команды идут через /bin/sh -c.
-- autostart = {
--     "foot",
--     "min",
-- }
autostart = {}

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

-- монитор ------------------------------------------------------------------
monrules = {
	{
		name = "eDP-1",
		scale = 1,
		transform = "normal",
		x = -1, y = -1,            -- -1 = автоматически
		resx = 1920, resy = 1080,
		rate = 144.0,
		mode = -1,
		adaptive = 0,
	},
}

-- клавиатура ---------------------------------------------------------------
xkb_rules = {
	layout = "us, ru, ua",
	options = "grp:alt_shift_toggle",
}
repeat_rate = 40
repeat_delay = 250

-- тачпад -------------------------------------------------------------------
tap_to_click = true
tap_and_drag = true
drag_lock = true
natural_scrolling = false
disable_while_typing = true
left_handed = false
middle_button_emulation = false
scroll_method = "2fg"
click_method = "button_areas"
send_events_mode = "enabled"
accel_profile = "adaptive"
accel_speed = 0.0
button_map = "lrm"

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

-- клавиши ------------------------------------------------------------------
MODKEY = "logo"

keys = {
	{ mod = MODKEY, key = "Tab", action = "focusstack", arg = { i = 1 } },
	{ mod = MODKEY, key = "k", action = "focusstack", arg = { i = -1 } },
	{ mod = MODKEY, key = "a", action = "focusdir", arg = { i = 0 } },
	{ mod = MODKEY, key = "d", action = "focusdir", arg = { i = 1 } },
	{ mod = MODKEY, key = "w", action = "focusdir", arg = { i = 2 } },
	{ mod = MODKEY, key = "s", action = "focusdir", arg = { i = 3 } },
	{ mod = MODKEY .. "+shift", key = "o", action = "togglefullscreen" },

	{ mod = MODKEY, key = "comma", action = "focusmon", arg = { i = "WLR_DIRECTION_LEFT" } },
	{ mod = MODKEY, key = "period", action = "focusmon", arg = { i = "WLR_DIRECTION_RIGHT" } },
	{ mod = MODKEY .. "+shift", key = "less", action = "tagmon", arg = { i = "WLR_DIRECTION_LEFT" } },
	{ mod = MODKEY .. "+shift", key = "greater", action = "tagmon", arg = { i = "WLR_DIRECTION_RIGHT" } },

	{ mod = MODKEY, key = "r", action = "menu" },

	-- Fn / media keys (sound + backlight)
	{ mod = "", key = "XF86AudioRaiseVolume", action = "run", arg = { sh = "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%+" } },
	{ mod = "", key = "XF86AudioLowerVolume", action = "run", arg = { sh = "wpctl set-volume @DEFAULT_AUDIO_SINK@ 5%-" } },
	{ mod = "", key = "XF86AudioMute",        action = "run", arg = { sh = "wpctl set-mute @DEFAULT_AUDIO_SINK@ toggle" } },
	{ mod = "", key = "XF86MonBrightnessUp",   action = "run", arg = { sh = "brightnessctl set 5%+" } },
	{ mod = "", key = "XF86MonBrightnessDown", action = "run", arg = { sh = "brightnessctl set 5%-" } },

	-- канвас и зум
	{ mod = MODKEY, key = "Home", action = "homecanvas" },
	{ mod = MODKEY, key = "z", action = "zoomoverview" },
	{ mod = MODKEY .. "+shift", key = "z", action = "teleportcanvas" },
	{ mod = MODKEY .. "+shift", key = "d", action = "centerwindow" },
	{ mod = MODKEY .. "+shift", key = "Left", action = "movecanvas", arg = { i = 0 } },
	{ mod = MODKEY .. "+shift", key = "Right", action = "movecanvas", arg = { i = 1 } },
	{ mod = MODKEY .. "+shift", key = "Up", action = "movecanvas", arg = { i = 2 } },
	{ mod = MODKEY .. "+shift", key = "Down", action = "movecanvas", arg = { i = 3 } },
	{ mod = MODKEY, key = "equal", action = "zoom", arg = { f = 0.1 } },
	{ mod = MODKEY, key = "minus", action = "zoom", arg = { f = -0.1 } },
	{ mod = "alt", key = "R", action = "zoomreset" },

	-- теги
	{ mod = MODKEY, key = "grave", action = "view", arg = { ui = 0 } },
	{ mod = MODKEY, key = "0", action = "view", arg = { ui = ~0 } },
	{ mod = MODKEY .. "+shift", key = "parenright", action = "tag", arg = { ui = ~0 } },

	-- сессия
	{ mod = MODKEY .. "+shift", key = "r", action = "reloadconfig" },
	{ mod = MODKEY .. "+shift", key = "e", action = "quit" },
	{ mod = "ctrl+alt", key = "Terminate_Server", action = "quit" },
}

-- MOD+N показывает тег, MOD+Ctrl+N переключает его показ,
-- MOD+Shift+N переносит окно, MOD+Ctrl+Shift+N добавляет/снимает тег у окна.
local function tagkeys(key, skey, tag)
	local bit = 1 << tag
	keys[#keys + 1] = { mod = MODKEY, key = key, action = "view", arg = { ui = bit } }
	keys[#keys + 1] = { mod = MODKEY .. "+ctrl", key = key, action = "toggleview", arg = { ui = bit } }
	keys[#keys + 1] = { mod = MODKEY .. "+shift", key = skey, action = "tag", arg = { ui = bit } }
	keys[#keys + 1] = { mod = MODKEY .. "+ctrl+shift", key = skey, action = "toggletag", arg = { ui = bit } }
end

tagkeys("1", "exclam", 0)
tagkeys("2", "at", 1)
tagkeys("3", "numbersign", 2)
tagkeys("4", "dollar", 3)
tagkeys("5", "percent", 4)
tagkeys("6", "asciicircum", 5)
tagkeys("7", "ampersand", 6)
tagkeys("8", "asterisk", 7)
tagkeys("9", "parenleft", 8)

-- Ctrl-Alt-F1..F12 переключают VT
for n = 1, 12 do
	keys[#keys + 1] = { mod = "ctrl+alt", key = "XF86Switch_VT_" .. n, action = "chvt", arg = { ui = n } }
end

-- мышь ---------------------------------------------------------------------
buttons = {
	-- меню: правая кнопка по пустому месту
	{ click = "root", mod = 0, button = "BTN_RIGHT", action = "menu" },

	-- окно: перенос и изменение размера (с любой стороны/угла)
	{ click = "client", mod = MODKEY, button = "BTN_LEFT", action = "moveresize", arg = { ui = "CurMove" } },
	{ click = "client", mod = MODKEY, button = "BTN_RIGHT", action = "moveresize", arg = { ui = "CurResize" } },

	-- канвас: тянуть
	{ click = "root", mod = 0, button = "BTN_LEFT", action = "movecanvasmouse", arg = { f = 2 } },
	{ click = "root", mod = MODKEY .. "+shift", button = "BTN_LEFT", action = "movecanvasmouse", arg = { f = 2 } },
	{ click = "client", mod = MODKEY .. "+shift", button = "BTN_LEFT", action = "movecanvasmouse", arg = { f = 2 } },

	-- зум колесом
	{ click = "client", mod = MODKEY, button = "SCROLL_UP", action = "zoom", arg = { f = 0.25 } },
	{ click = "client", mod = MODKEY, button = "SCROLL_DOWN", action = "zoom", arg = { f = -0.25 } },
	{ click = "root", mod = MODKEY, button = "SCROLL_UP", action = "zoom", arg = { f = 0.25 } },
	{ click = "root", mod = MODKEY, button = "SCROLL_DOWN", action = "zoom", arg = { f = -0.25 } },
	{ click = "root", mod = 0, button = "SCROLL_UP", action = "zoom", arg = { f = 0.25 } },
	{ click = "root", mod = 0, button = "SCROLL_DOWN", action = "zoom", arg = { f = -0.25 } },
}
