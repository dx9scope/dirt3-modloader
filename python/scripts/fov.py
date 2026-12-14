"""Smooth Chase-Camera FOV Changer for DiRT 3 (replaces fov_mod.dll).

Controls:
  ]          - Increase FOV (zoom out)
  [          - Decrease FOV (zoom in)
  Backspace  - Reset FOV to default (65 deg)
"""

import math

from d3ml import Color, Game, Key, Overlay

MIN_FOV = 35.0
MAX_FOV = 135.0
DEFAULT_FOV = 65.0
ADJUST_SPEED = 35.0
SMOOTH_SPEED = 10.0

target_fov = DEFAULT_FOV
current_fov = DEFAULT_FOV
toast_timer = 0.0

Game.wait_until_running()
Game.log(f"Smooth FOV script ready! Keys: '[' / ']', Reset: Backspace ({MIN_FOV:.0f}-{MAX_FOV:.0f} deg)")

while Game.is_running():
    dt = Game.tick()

    inc = Key.held(Key.RBRACKET)
    dec = Key.held(Key.LBRACKET)
    rst = Key.pressed(Key.BACKSPACE)

    if inc:
        target_fov += ADJUST_SPEED * dt
        toast_timer = 1.5
    if dec:
        target_fov -= ADJUST_SPEED * dt
        toast_timer = 1.5
    if rst:
        target_fov = DEFAULT_FOV
        toast_timer = 1.5

    target_fov = max(MIN_FOV, min(MAX_FOV, target_fov))
    blend = 1.0 - math.exp(-SMOOTH_SPEED * dt)
    current_fov += (target_fov - current_fov) * blend
    Game.fov = current_fov

    if toast_timer > 0.0:
        toast_timer = max(0.0, toast_timer - dt)
        sw, _ = Game.screen_size
        Overlay.rect(sw * 0.5 - 85, 50, 170, 26, Color.DARK_BG)
        Overlay.frame(sw * 0.5 - 85, 50, 170, 26, Color.YELLOW, 1.0)
        Overlay.text(sw * 0.5 - 70, 56, f"FOV: {current_fov:5.1f} DEG", Color.YELLOW, scale=2.0)
