"""Nitro Mod with DX9/DX11 gauge & speed vignette for DiRT 3 (replaces nitro_mod.dll).

Controls:
  LShift / Gamepad L3 - Hold to activate nitro boost
"""

import math

from d3ml import Car, Color, Game, Key, Overlay, Pad

ACCELERATION = 14.0      # m/s^2 extra forward acceleration
MAX_SPEED_KMH = 300.0    # boost fades out approaching this speed (0 = uncapped)
CAPACITY = 100.0
BURN_RATE = 25.0         # units/s
REGEN_RATE = 10.0        # units/s
REGEN_DELAY = 1.5        # seconds after boost stops
MIN_TO_ACTIVATE = 10.0
INFINITE = False
HUD_SCALE = 1.0

tank = CAPACITY
regen_cooldown = 0.0
latched = False
visual_boost = 0.0
anim_time = 0.0

calib_sum = 0.0
calib_time = 0.0
dir_sign = 1.0
calibrated = False

Game.wait_until_running()
Game.log("Nitro script ready! Hold [LShift] or [L3] to boost.")

while Game.is_running():
    dt = Game.tick()
    anim_time += dt

    if not Game.in_race():
        tank = CAPACITY
        regen_cooldown = 0.0
        latched = False
        visual_boost = max(0.0, visual_boost - dt * 5.0)
        Car.accel_force = None
        continue

    # Auto-calibrate forward vector sign on first acceleration under throttle
    if not calibrated and Car.throttle > 0.5 and abs(Car.speed_mps) > 8.0:
        vel = Car.vel
        vlen = vel.length
        if vlen > 8.0:
            calib_sum += (vel.dot(Car.forward) / vlen) * dt
            calib_time += dt
            if calib_time >= 1.5:
                dir_sign = -1.0 if (calib_sum / calib_time) < -0.3 else 1.0
                calibrated = True

    held = (Key.held(Key.LSHIFT) or Pad.held(Pad.L3)) and not Car.noclip
    if not held:
        latched = False
    elif not latched and (tank >= MIN_TO_ACTIVATE or INFINITE):
        latched = True
    if not INFINITE and tank <= 0.0:
        latched = False

    boosting = latched
    speed_kmh = abs(Car.speed_kmh)

    if boosting:
        if not INFINITE:
            tank = max(0.0, tank - BURN_RATE * dt)
        regen_cooldown = REGEN_DELAY

        scale = 1.0
        if MAX_SPEED_KMH > 0.0:
            fade_start = MAX_SPEED_KMH * 0.85
            if speed_kmh >= MAX_SPEED_KMH:
                scale = 0.0
            elif speed_kmh > fade_start:
                scale = (MAX_SPEED_KMH - speed_kmh) / (MAX_SPEED_KMH - fade_start)

        Car.accel_force = Car.forward * (ACCELERATION * scale * dir_sign)
        visual_boost = min(1.0, visual_boost + dt * 8.0)
    else:
        Car.accel_force = None
        if regen_cooldown > 0.0:
            regen_cooldown = max(0.0, regen_cooldown - dt)
        else:
            tank = min(CAPACITY, tank + REGEN_RATE * dt)
        visual_boost = max(0.0, visual_boost - dt * 3.5)

    sw, sh = Game.screen_size

    # Speed vignette & edge streaks when boosting
    if visual_boost > 0.01:
        edge_w = sw * 0.16
        edge_h = sh * 0.16
        a_edge = int(min(255.0, visual_boost * 120.0))
        a_dark = int(min(255.0, visual_boost * 150.0))
        col_edge = Color.rgba(0, 160, 240, a_edge)
        col_dark = Color.rgba(0, 15, 35, a_dark)
        col_zero = Color.rgba(0, 160, 240, 0)
        col_dzero = Color.rgba(0, 15, 35, 0)

        Overlay.rect_h(0.0, 0.0, edge_w, sh, col_edge, col_zero)
        Overlay.rect_h(0.0, 0.0, edge_w * 0.45, sh, col_dark, col_dzero)
        Overlay.rect_h(sw - edge_w, 0.0, edge_w, sh, col_zero, col_edge)
        Overlay.rect_h(sw - edge_w * 0.45, 0.0, edge_w * 0.45, sh, col_dzero, col_dark)
        Overlay.rect_v(0.0, 0.0, sw, edge_h, Color.rgba(0, 140, 220, int(a_edge * 0.7)), Color.rgba(0, 140, 220, 0))
        Overlay.rect_v(0.0, sh - edge_h, sw, edge_h, Color.rgba(0, 140, 220, 0), Color.rgba(0, 140, 220, int(a_edge * 0.7)))

        speed_ratio = max(0.6, min(2.5, speed_kmh / 100.0))
        for i in range(14):
            y = ((i * 0.0714 + anim_time * 0.3 * speed_ratio) % 1.0) * sh
            slen = 50.0 + 140.0 * (0.5 + 0.5 * math.sin(i * 3.7 + anim_time * 10.0))
            astr = visual_boost * (0.35 + 0.45 * (0.5 + 0.5 * math.cos(i * 5.3 + anim_time * 14.0)))
            a = int(min(255.0, max(0.0, astr * 255.0)))
            if a > 10:
                c_in = Color.rgba(200, 245, 255, a)
                c_out = Color.rgba(0, 180, 255, 0)
                Overlay.rect_h(0.0, y, slen, 2.0, c_in, c_out)
                Overlay.rect_h(sw - slen, y, slen, 2.0, c_out, c_in)

    # Bottom-right Nitro gauge HUD
    s = HUD_SCALE
    bar_w = 200.0 * s
    bar_h = 14.0 * s
    pad = 40.0 * s
    x = sw - bar_w - pad
    y = sh - bar_h - pad
    bg_x, bg_y = x - 6.0 * s, y - 20.0 * s
    bg_w, bg_h = bar_w + 12.0 * s, bar_h + 26.0 * s

    Overlay.rect(bg_x, bg_y, bg_w, bg_h, Color.rgba(10, 14, 20, 190))
    Overlay.frame(bg_x, bg_y, bg_w, bg_h, Color.rgba(55, 70, 90, 210), 1.0 * s)

    if visual_boost > 0.05:
        a_glow = int(min(255.0, visual_boost * 140.0))
        Overlay.frame(bg_x - 2.0, bg_y - 2.0, bg_w + 4.0, bg_h + 4.0, Color.rgba(0, 210, 255, a_glow), 1.5 * s)

    if boosting:
        pulse = 0.5 + 0.5 * math.sin(anim_time * 15.0)
        Overlay.text(bg_x + 6.0 * s, bg_y + 4.0 * s, ">> BOOST <<", Color.rgba(255, int(180 + pulse * 75), 60, 255), 1.8 * s, shadow=False)
    else:
        Overlay.text(bg_x + 6.0 * s, bg_y + 4.0 * s, "NITRO", Color.rgba(0, 210, 255, 240), 1.8 * s, shadow=False)

    ratio = max(0.0, min(1.0, tank / CAPACITY)) if CAPACITY > 0.0 else 0.0
    Overlay.text(bg_x + bg_w - 44.0 * s, bg_y + 4.0 * s, f"{round(ratio * 100):3d}%", Color.rgba(220, 230, 240, 240), 1.8 * s, shadow=False)

    Overlay.rect(x, y, bar_w, bar_h, Color.rgba(16, 20, 26, 230))
    Overlay.frame(x, y, bar_w, bar_h, Color.rgba(35, 45, 58, 180), 1.0)

    fill_w = bar_w * ratio
    if fill_w > 1.5:
        iw, ih = fill_w - 2.0, bar_h - 2.0
        if boosting:
            pulse = 0.5 + 0.5 * math.sin(anim_time * 20.0)
            Overlay.rect_h(x + 1.0, y + 1.0, iw, ih, Color.rgba(0, 200, 255, 255), Color.rgba(int(100 + pulse * 155), 240, 255, 255))
            Overlay.rect(x + 1.0, y + 1.0, iw, 2.0 * s, Color.rgba(220, 250, 255, 200))
        elif tank < MIN_TO_ACTIVATE:
            Overlay.rect_h(x + 1.0, y + 1.0, iw, ih, Color.rgba(210, 60, 40, 240), Color.rgba(160, 30, 20, 240))
        else:
            Overlay.rect_h(x + 1.0, y + 1.0, iw, ih, Color.rgba(0, 190, 255, 240), Color.rgba(0, 110, 210, 240))
            Overlay.rect(x + 1.0, y + 1.0, iw, 2.0 * s, Color.rgba(180, 235, 255, 150))

    for seg in range(1, 5):
        Overlay.rect(x + (bar_w * seg / 5.0), y, 1.0, bar_h, Color.rgba(12, 16, 22, 210))
