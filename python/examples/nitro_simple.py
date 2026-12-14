"""25-line Python nitro booster with on-screen bar (hold LSHIFT)."""

from d3ml import Car, Color, Game, Key, Overlay

tank = 100.0
Game.wait_until_running()

while Game.is_running():
    dt = Game.tick()
    boosting = Game.in_race() and Key.held(Key.LSHIFT) and tank > 0.0

    if boosting:
        tank = max(0.0, tank - 25.0 * dt)
        Car.accel_force = Car.forward * 16.0
    else:
        tank = min(100.0, tank + 12.0 * dt)
        Car.accel_force = None

    if Game.in_race():
        col = Color.ORANGE if boosting else Color.CYAN
        Overlay.text(24, 110, "PY NITRO", col, scale=2)
        Overlay.bar(24, 130, 180, 14, tank / 100.0, col)
