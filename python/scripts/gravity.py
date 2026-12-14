"""Real-time Gravity Mod for DiRT 3 (replaces gravity_mod.dll).

Controls:
  F6               - Cycle presets (Earth 1.0G -> Moon 0.2G -> Mars 0.5G -> Zero-G -> Heavy 2.0G -> Inverted -1.0G)
  PageUp / PageDown - Fine adjust (+/- 0.1G)
  Home             - Reset to Earth normal (1.0G)
"""

from d3ml import Cars, Color, Game, Key, Overlay

PRESETS = [
    ("Earth 1.0G", 1.0),
    ("Moon 0.2G", 0.2),
    ("Mars 0.5G", 0.5),
    ("Zero-G", 0.0),
    ("Heavy 2.0G", 2.0),
    ("Inverted -1.0G", -1.0),
]
STEP_SIZE = 0.1

preset_idx = 0
scale = 1.0
label = PRESETS[0][0]
toast_timer = 0.0


def set_gravity(new_scale: float, new_label: str) -> None:
    global scale, label, toast_timer
    scale = max(-5.0, min(10.0, new_scale))
    label = new_label
    Cars.gravity = None if abs(scale - 1.0) < 0.001 else scale
    toast_timer = 2.0
    Game.log(f"Gravity -> {scale:.2f}G ({scale * 9.81:.2f} m/s^2) [{label}]")


Game.wait_until_running()
Game.log("Gravity script ready! [F6] Presets | [PgUp/PgDn] +/-0.1G | [Home] Reset 1.0G")

while Game.is_running():
    dt = Game.tick()

    if Key.pressed(Key.F6):
        preset_idx = (preset_idx + 1) % len(PRESETS)
        name, val = PRESETS[preset_idx]
        set_gravity(val, name)
    if Key.pressed(Key.PAGE_UP):
        set_gravity(round((scale + STEP_SIZE) * 10.0) / 10.0, "Custom")
    if Key.pressed(Key.PAGE_DOWN):
        set_gravity(round((scale - STEP_SIZE) * 10.0) / 10.0, "Custom")
    if Key.pressed(Key.HOME):
        preset_idx = 0
        set_gravity(1.0, PRESETS[0][0])

    if toast_timer > 0.0:
        toast_timer = max(0.0, toast_timer - dt)
        sw, _ = Game.screen_size
        msg = f"GRAVITY: {scale:.1f}G ({label.upper()})"
        w = max(220.0, len(msg) * 12.0 + 24.0)
        Overlay.rect(sw * 0.5 - w * 0.5, 84, w, 26, Color.DARK_BG)
        Overlay.frame(sw * 0.5 - w * 0.5, 84, w, 26, Color.GREEN, 1.0)
        Overlay.text(sw * 0.5 - w * 0.5 + 12.0, 90, msg, Color.GREEN, scale=2.0)
