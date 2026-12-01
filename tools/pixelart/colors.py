"""Named colors shared by the sprites.

Any color is allowed, but reusing these keeps sprites drawn in different
sessions looking like one set. The UI's own colors (src/ui/ui_theme.h) are
first; the rest were picked to sit well on its dark plates.
"""

# From the UI theme.
OUTLINE = (11, 12, 14)          # kBevelDark: outlines everywhere
BACKDROP = (18, 20, 23)         # kBackdrop: behind the grid
PANEL = (31, 35, 40)            # kPanel
AMBER = (242, 163, 43)          # kAccent: hazard, moving parts
AMBER_DARK = (201, 133, 22)     # kAccentActive
STEEL_BLUE = (91, 120, 150)     # kSteel
TEAL = (72, 168, 178)           # kTeal: shields, energy
RED = (224, 69, 44)             # kBad: weapons, heat
GREEN = (95, 174, 110)          # kGood: chemistry
PLUM = (160, 108, 150)          # kPlum: iridium
WARN = (242, 193, 46)           # kWarn

# Metals and plating.
DECK = (66, 72, 82)             # the hull's deck plating
GUNMETAL = (58, 63, 72)         # machine housings
STEEL = (120, 130, 142)         # bare steel
STEEL_LIGHT = (176, 186, 196)
IRON = (104, 110, 122)
COPPER = (196, 112, 60)
BRASS = (196, 160, 82)
RUST = (150, 82, 48)
RUBBER = (34, 36, 40)           # belt surface
GLOW = (255, 214, 120)          # lit windows, hot metal
HOT = (255, 120, 40)            # furnace glow
CHEM = (120, 220, 150)          # refinery chemicals
CYAN = (110, 210, 230)
PCB = (46, 120, 78)             # circuit boards
GOLD = (232, 190, 88)
