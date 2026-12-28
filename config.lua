-- eve: configuration. Reloaded when the file is saved, on SIGHUP
-- or with MODKEY+Shift+r. Settings not listed here use their defaults.
-- Colors: "#RRGGBB", "#RRGGBBAA", a {r, g, b, a} table (0..1), or 0xRRGGBBAA.
-- The config can be split into files (paths are relative to the current file):
--   include("config.d/keys.lua") -- one file
--   include_dir("config.d")      -- all *.lua files in the directory in alphabetical order

-- Appearance (colors, borders, fonts, menu, animations) lives in customization.lua.
-- These includes are required: both customization.lua and menu.lua must exist.
include("customization.lua")
include("menu.lua")

-- General ------------------------------------------------------------------
sloppyfocus = true                 -- focus follows the mouse
tabletmaptosurface = true
bypass_surface_visibility = false
tablet_area = { 0.4, 0.4, 0.4, 0.4 }
TAGCOUNT = 9
CENTER_NEW_WINDOWS = false
SNAP_GAP = 2                       -- gap between snapped windows
log_level = "error"

-- Autostart: each command runs once when entering the session,
-- after the Wayland socket is ready. Commands run through /bin/sh -c.
-- autostart = {
--     "foot",
--     "min",
-- }
autostart = {}

-- Monitor ------------------------------------------------------------------
monrules = {
	{
		name = "eDP-1",
		scale = 1,
		transform = "normal",
		x = -1, y = -1,            -- -1 = automatic
		resx = 1920, resy = 1080,
		rate = 144.0,
		mode = -1,
		adaptive = 0,
	},
}

-- Keyboard -----------------------------------------------------------------
xkb_rules = {
	layout = "us, ru, ua",
	options = "grp:alt_shift_toggle",
}
repeat_rate = 40
repeat_delay = 250

-- Touchpad -----------------------------------------------------------------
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

-- Key bindings -------------------------------------------------------------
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

	-- Canvas and zoom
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

	-- Tags
	{ mod = MODKEY, key = "grave", action = "view", arg = { ui = 0 } },
	{ mod = MODKEY, key = "0", action = "view", arg = { ui = ~0 } },
	{ mod = MODKEY .. "+shift", key = "parenright", action = "tag", arg = { ui = ~0 } },

	-- Session
	{ mod = MODKEY .. "+shift", key = "r", action = "reloadconfig" },
	{ mod = MODKEY .. "+shift", key = "e", action = "quit" },
	{ mod = "ctrl+alt", key = "Terminate_Server", action = "quit" },
}

-- MOD+N switches to a tag; MOD+Ctrl+N toggles its visibility,
-- MOD+Shift+N moves the window; MOD+Ctrl+Shift+N toggles that tag on the window.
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

-- Ctrl-Alt-F1..F12 switch virtual terminals.
for n = 1, 12 do
	keys[#keys + 1] = { mod = "ctrl+alt", key = "XF86Switch_VT_" .. n, action = "chvt", arg = { ui = n } }
end

-- Mouse --------------------------------------------------------------------
buttons = {
	-- Menu: right-click an empty area.
	{ click = "root", mod = 0, button = "BTN_RIGHT", action = "menu" },

	-- Window: move or resize from any edge or corner.
	{ click = "client", mod = MODKEY, button = "BTN_LEFT", action = "moveresize", arg = { ui = "CurMove" } },
	{ click = "client", mod = MODKEY, button = "BTN_RIGHT", action = "moveresize", arg = { ui = "CurResize" } },

	-- Canvas: drag to pan.
	{ click = "root", mod = 0, button = "BTN_LEFT", action = "movecanvasmouse", arg = { f = 2 } },
	{ click = "root", mod = MODKEY .. "+shift", button = "BTN_LEFT", action = "movecanvasmouse", arg = { f = 2 } },
	{ click = "client", mod = MODKEY .. "+shift", button = "BTN_LEFT", action = "movecanvasmouse", arg = { f = 2 } },

	-- Scroll-wheel zoom.
	{ click = "client", mod = MODKEY, button = "SCROLL_UP", action = "zoom", arg = { f = 0.25 } },
	{ click = "client", mod = MODKEY, button = "SCROLL_DOWN", action = "zoom", arg = { f = -0.25 } },
	{ click = "root", mod = MODKEY, button = "SCROLL_UP", action = "zoom", arg = { f = 0.25 } },
	{ click = "root", mod = MODKEY, button = "SCROLL_DOWN", action = "zoom", arg = { f = -0.25 } },
	{ click = "root", mod = 0, button = "SCROLL_UP", action = "zoom", arg = { f = 0.25 } },
	{ click = "root", mod = 0, button = "SCROLL_DOWN", action = "zoom", arg = { f = -0.25 } },
}
