"""Minimal car jump script — press SPACE to jump, R to level upright."""

from d3ml import Car, Game, Key, Vec3

Game.wait_until_running()
Game.log("Jump script active! Press [SPACE] to jump, [R] to flip upright.")

while Game.is_running():
    if Key.pressed(Key.SPACE):
        Car.jump(9.5)  # +9.5 m/s upward impulse (~4.6m jump)

    if Key.pressed(Key.R):
        Car.upright()

    Game.tick()
