"""Acrobatics & stunts: Space=Jump, Q/E=Barrel Roll, F=Backflip, R=Level Upright."""

from d3ml import Car, Color, Game, Key, Overlay

Game.wait_until_running()

while Game.is_running():
    if Key.pressed(Key.SPACE):
        Car.jump(10.0)
    if Key.held(Key.Q):
        Car.barrel_roll(-4.5 * Game.dt * 10.0)
    if Key.held(Key.E):
        Car.barrel_roll(4.5 * Game.dt * 10.0)
    if Key.pressed(Key.F):
        Car.backflip(7.0)
    if Key.pressed(Key.R):
        Car.upright()

    if Game.in_race():
        Overlay.text(24, 24, "STUNT MODE: [SPACE] JUMP  [F] BACKFLIP  [R] UPRIGHT", Color.YELLOW, scale=2)

    Game.tick()
