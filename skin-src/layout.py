# Where everything sits on the corpse/KRAKEN panel.
#
# Measured, not chosen: Eric's plate (kraken_bg.png, 1280x628, the screen size) was searched
# for circles and each control's centre read off the ring painted where it goes. If the art
# moves, re-measure rather than nudging these by eye.
#
# Measured 2026-12-14.

W, H = 1280, 628

# The enclosure, for the off-the-plate check.
PLATE = (160, 36, 960, 556)

# ---- the knobs ---------------------------------------------------------------------------
# Two rows of three on each side. Centres from the small ring in the middle of each scale.
#
# Eric's knob sits inside the painted scale: its arc is 32 px from the centre, so the knob is
# 60 px across. The scale's ticks run to about +/-145 degrees, so the pointer sweeps 290.
KNOB = 60
KNOB_FRAMES = 101
KNOB_SWEEP = 290.0          # degrees, clockwise, centred on 12 o'clock
KNOB_REST = -154.0          # where the dot points in knob_src.png, clockwise from 12 o'clock
ROW1_Y, ROW2_Y = 172.5, 315.0
LEFT_X = (259.0, 370.0, 481.0)
RIGHT_X = (798.5, 909.5, 1019.5)

KNOBS = (
    ("Gain", LEFT_X[0], ROW1_Y), ("Corrosion", LEFT_X[1], ROW1_Y), ("Decay", LEFT_X[2], ROW1_Y),
    ("Low", LEFT_X[0], ROW2_Y), ("Mid", LEFT_X[1], ROW2_Y), ("High", LEFT_X[2], ROW2_Y),
    ("Depth", RIGHT_X[0], ROW1_Y), ("Tentacles", RIGHT_X[1], ROW1_Y), ("Volume", RIGHT_X[2], ROW1_Y),
    ("Resonance", RIGHT_X[0], ROW2_Y), ("Brine", RIGHT_X[1], ROW2_Y), ("Mix", RIGHT_X[2], ROW2_Y),
)

# ---- the toggles -------------------------------------------------------------------------
# Eric's two lever positions at their native 28 px, over the ring painted for each. Which way
# the lever points for value 0 follows the panel's labels: VOICING, CLIP and MODE have their
# 0 on the left; SUBMERGE is printed ON | OFF, so its 0 (OFF) is on the right.
TOGGLE = 28
TOGGLES = (
    ("Voicing", 313.5, 255.5, "toggle.png"),
    ("Clip", 424.5, 255.5, "toggle.png"),
    ("Submerge", 854.5, 254.5, "toggle_rev.png"),
    ("Mode", 965.5, 255.5, "toggle.png"),
)

# ---- the lamps ---------------------------------------------------------------------------
# Above each footswitch, lit from Eric's own mock-up of the panel: amber while the pedal is
# on, green while the kraken is awake.
LAMP = 48
LAMPS = (("Bypass", 372.5, 436.5, "amber.png"), ("Decay/Crush", 908.5, 435.5, "green.png"))

# ---- the meter ---------------------------------------------------------------------------
# The porthole's needle, driven by the plugin's Meter parameter (0..60, equal steps in
# voltage). Eric re-exported the plate with the painted needle taken out (kraken_2_bg.png,
# 2026-12-14; nothing else on it moved). The needle is drawn here as a plain tapered line in
# the painted needle's colour until he supplies his own, which would replace needle_strip().
#
# Measured from that plate: the pivot is the centre of the hub, (640, 344.5). The scale's
# arc runs from -46 degrees (the left end, -20) to +46 (the end of the red, +3), at 58 px
# from the pivot; the red - 0 VU - starts at +17. The needle starts just clear of the hub's
# dome (21 px out) so the hub stays in front of it, and reaches into the ticks (62 px).
METER_PIVOT = (640.0, 344.5)
METER_FRAMES = 61
METER_R0, METER_R1 = 21.0, 62.0
# (needle voltage as a fraction of +3 VU, angle in degrees clockwise from 12 o'clock). Equal
# voltage steps, as the plugin sends them; between these points the angle is interpolated.
#   0          the needle at rest against its peg, just left of the scale
#   0.1/1.4125 -20 VU, the left end of the scale
#   1/1.4125   0 VU, where the red begins
#   1          +3 VU, the end of the red
METER_CAL = ((0.0, -50.0), (0.1 / 1.4125, -46.0), (1.0 / 1.4125, 17.0), (1.0, 46.0))
METER_BOX = (586, 278, 108, 70)   # covers the needle at every angle
METER_COLOUR = (34, 46, 32)

# ---- the footswitches --------------------------------------------------------------------
STOMP = 65
STOMPS = (("Bypass", 372.5, 501.5), ("Decay/Crush", 907.5, 500.5))


def _box(cx, cy, size):
    return int(cx - size / 2.0), int(cy - size / 2.0), size, size


def components():
    """Every widget on the tab, as (kind, parameter, x, y, w, h)."""
    c = []
    for p, cx, cy in KNOBS:
        c.append(("knob", p) + _box(cx, cy, KNOB))
    for p, cx, cy, _img in TOGGLES:
        c.append(("key", p) + _box(cx, cy, TOGGLE))
    for p, cx, cy, _img in LAMPS:
        c.append(("lamp2", p) + _box(cx, cy, LAMP))
    for p, cx, cy in STOMPS:
        c.append(("stomp", p) + _box(cx, cy, STOMP))
    c.append(("meter", "Meter") + tuple(METER_BOX))
    return c


# The film strip each switch-like part uses, by parameter.
IMAGE = {p: img for p, _x, _y, img in TOGGLES}
LAMP_IMAGE = {p: img for p, _x, _y, img in LAMPS}


def _rect(cells, pad=10):
    xs = [x for x, _y, _s in cells] + [x + s for x, _y, s in cells]
    ys = [y for _x, y, _s in cells] + [y + s for _x, y, s in cells]
    x0, y0 = min(xs) - pad, min(ys) - pad
    return (x0, y0, max(xs) + pad - x0, max(ys) + pad - y0)


def _cells(names):
    out = []
    for p, cx, cy in KNOBS:
        if p in names:
            x, y, s, _ = _box(cx, cy, KNOB)
            out.append((x, y, s))
    for p, cx, cy, _img in TOGGLES:
        if p in names:
            x, y, s, _ = _box(cx, cy, TOGGLE)
            out.append((x, y, s))
    return out


# Sixteen Q-Links, four banks of four, one bank per row of the panel. Each row's switch goes
# with the knobs above or below it that it belongs to.
_BANKS = [
    ["Gain", "Corrosion", "Decay", "Voicing"],
    ["Low", "Mid", "High", "Clip"],
    ["Depth", "Tentacles", "Volume", "Submerge"],
    ["Resonance", "Brine", "Mix", "Mode"],
]
# The highlight rectangles enclose the three knobs of each row only: the switches sit between
# the rows and a rectangle reaching them would overlap its neighbour's.
TABS = [{
    "name": "KRAKN",
    "fn": 0,
    "banks": [(_rect(_cells(b[:3])), b) for b in _BANKS],
}]

FOCUSABLE = tuple([p for p, _x, _y in KNOBS] + [p for p, _x, _y, _i in TOGGLES] + [p for p, _x, _y in STOMPS])
