"""Moon gravity toggle + live telemetry HUD + dynamic speed FOV."""

from d3ml import Car, Color, Game, Key, Overlay

presets = [("EARTH 1.0G", 1.0), ("MOON 0.2G", 0.2), ("ZERO-G", 0.0), ("HEAVY 2.0G", 2.0)]
idx = 0

Game.wait_until_running()

while Game.is_running():
    if Key.pressed(Key.F7):
        idx = (idx + 1) % len(presets)
        name, g = presets[idx]
        Car.gravity = g
        Game.log(f"Gravity -> {name}")

    if Game.in_race():
        # Dynamic FOV based on speed (65..100 deg)
        Game.fov = 65.0 + min(35.0, Car.speed_kmh * 0.18)

        name, _ = presets[idx]
        Overlay.rect(20, 20, 270, 74, Color.DARK_BG)
        Overlay.frame(20, 20, 270, 74, Color.CYAN, 1.0)
        Overlay.text(30, 28, f"SPEED: {Car.speed_kmh:3.0f} KM/H   GEAR: {Car.gear_name}", Color.WHITE, scale=2)
        Overlay.text(30, 50, f"GRAV:  {name} [F7]", Color.YELLOW, scale=2)
        Overlay.bar(30, 72, 250, 12, Car.rpm / max(1.0, Car.max_rpm), Color.GREEN)
    else:
        Game.fov = None

    Game.tick()
