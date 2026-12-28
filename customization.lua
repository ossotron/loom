-- Loom rice: appearance settings for Loom.
-- Loaded by config.lua through the required include("customization.lua").
-- Colors, borders, titlebars, fonts, menus, animations and other appearance settings
-- are configured here; save this file in rice-snapshots.

cursortheme = "xcursor-plan9"
cursorsize = 24

-- Zoom ---------------------------------------------------------------------
ZOOMMIN = 0.25
ZOOMMAX = 1.00
animatezoom = true
zoomduration = 0.45
zoombezier = "0.22,1.0,0.36,1.0"
movecanvasmouse_multiplier_is_affected_by_zoom = true
ZOOM_IN_TOWARDS_CURSOR = true
ZOOM_OUT_TOWARDS_CURSOR = false

-- Animations ---------------------------------------------------------------
animateclose = true
closeduration = 0.5
closebezier = "0.22,1.0,0.36,1.0"
closescale = 0.6                   -- final scale of the closing window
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

dragsmooth = 0.06                  -- seconds: window drag smoothing (0 = off)
resizesmooth = 0.05                -- seconds: window resize smoothing (0 = off)
canvassmooth = 0.06                -- seconds: canvas drag smoothing (0 = off)
snaprelease = 50                   -- px: pointer movement required to release a snapped window

-- Window spawn region ------------------------------------------------------
SPAWNREGION_STYLE = 1              -- 0 = none, 1 = rectangle, 2 = outline
SPAWNREGION_COLOR = "#2a2a2a"
spawnregion_innerborderpx = 3
spawnregion_outerborderpx = 7
spawnregion_inner_border_color = "#364749ff"
spawnregion_outer_border_color = "#bcf5fcff"

-- Colors -------------------------------------------------------------------
rootcolor = "#151515"
fullscreen_bg = { 1.0, 1.0, 1.0, 1.0 }

-- Borders: outer -> middle -> inner -> titlebar/window ----------------------
innerborderpx = 2
focused_inner_border_color = "#2a2a2aff"
unfocused_inner_border_color = "#2a2a2aff"
urgent_inner_border_color = "#2a2a2a"

middleborderpx = 2                 -- 0 = off
focused_middle_border_color = "#d3d3d3"
unfocused_middle_border_color = "#151515"
urgent_middle_border_color = "#d3d3d3"

outerborderpx = 2
focused_outer_border_color = "#2a2a2a"
unfocused_outer_border_color = "#2a2a2a"
urgent_outer_border_color = "#2a2a2a"

-- Window titlebar ----------------------------------------------------------
titlebar_style = "full"           -- "full" = full-width bar, "tab" = compact left-aligned tab
titlebar_height = 20               -- 0 = no titlebars
titlebar_padding = 4
titlebar_font = "monospace:pixelsize=16:antialias=false"

focused_titlebar_color = "#d3d3d3"
unfocused_titlebar_color = "#2a2a2a"
urgent_titlebar_color = "#d3d3d3"

focused_titlebar_text_color = "#151515"
unfocused_titlebar_text_color = "#d3d3d3"
urgent_titlebar_text_color = "#151515"
