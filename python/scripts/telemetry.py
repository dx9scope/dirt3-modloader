"""Real-time DX9/DX11 Telemetry HUD for DiRT 3 (replaces telemetry_mod.dll).

Controls:
  F9 - Toggle telemetry overlay ON/OFF
"""

from d3ml import Car, Color, Game, Key, Overlay

visible = True

Game.wait_until_running()
Game.log("Telemetry script ready! Press [F9] to toggle HUD.")

while Game.is_running():
    if Key.pressed(Key.F9):
        visible = not visible
        Game.log(f"Telemetry HUD {'ON' if visible else 'OFF'}")

    if visible and Game.in_race():
        x, y = 20.0, 20.0
        w, h = 300.0, 204.0

        Overlay.rect(x, y, w, h, Color.rgba(10, 14, 20, 200))
        Overlay.frame(x, y, w, h, Color.rgba(65, 85, 110, 220), 1.0)

        car_label = (Car.name or Car.model or "VEHICLE").upper()[:24]
        Overlay.text(x + 10, y + 8, car_label, Color.CYAN, scale=1.6, shadow=False)
        Overlay.text(x + 10, y + 24, f"{Car.speed_kmh:3.0f} KM/H ({Car.speed_mph:3.0f} MPH)  G:[{Car.gear_name}]", Color.WHITE, scale=1.8, shadow=False)

        rpm_ratio = max(0.0, min(1.0, Car.rpm / max(1.0, Car.max_rpm)))
        rpm_col = Color.RED if rpm_ratio > 0.88 else (Color.YELLOW if rpm_ratio > 0.7 else Color.GREEN)
        Overlay.text(x + 10, y + 46, f"RPM {Car.rpm:4.0f}/{Car.max_rpm:.0f}", Color.GRAY, scale=1.5, shadow=False)
        Overlay.bar(x + 10, y + 60, w - 20, 10, rpm_ratio, rpm_col, bg=Color.rgba(20, 26, 34, 230), border=Color.rgba(45, 58, 74, 200))

        # Pedals: Throttle, Brake, Clutch
        rows = [
            ("THR", Car.throttle, Color.GREEN),
            ("BRK", Car.brake, Color.RED),
            ("CLT", Car.clutch, Color.YELLOW),
        ]
        ry = y + 80
        for label, val, col in rows:
            Overlay.text(x + 10, ry, f"{label} {val * 100:3.0f}%", Color.WHITE, scale=1.4, shadow=False)
            Overlay.bar(x + 92, ry + 1, w - 104, 9, val, col, bg=Color.rgba(20, 26, 34, 230), border=Color.rgba(45, 58, 74, 200))
            ry += 18

        # Bidirectional steer bar
        steer = max(-1.0, min(1.0, Car.steer))
        sx, sw_bar = x + 92, w - 104
        mid = sx + sw_bar * 0.5
        Overlay.text(x + 10, ry, f"STR {steer * 100:+4.0f}%", Color.WHITE, scale=1.4, shadow=False)
        Overlay.rect(sx, ry + 1, sw_bar, 9, Color.rgba(20, 26, 34, 230))
        Overlay.frame(sx, ry + 1, sw_bar, 9, Color.rgba(45, 58, 74, 200), 1.0)
        if steer >= 0.0:
            Overlay.rect(mid, ry + 2, (sw_bar * 0.5 - 1) * steer, 7, Color.CYAN)
        else:
            bw = (sw_bar * 0.5 - 1) * (-steer)
            Overlay.rect(mid - bw, ry + 2, bw, 7, Color.CYAN)
        Overlay.rect(mid, ry + 1, 1.0, 9, Color.WHITE)

        gf = Car.g_force
        pos = Car.pos
        Overlay.text(x + 10, y + 158, f"G-LAT: {gf.x:+5.2f}  G-LON: {gf.z:+5.2f}", Color.GRAY, scale=1.5, shadow=False)
        Overlay.text(x + 10, y + 178, f"XYZ: {pos.x:6.1f} {pos.y:5.1f} {pos.z:6.1f}", Color.GRAY, scale=1.5, shadow=False)

    Game.tick()
