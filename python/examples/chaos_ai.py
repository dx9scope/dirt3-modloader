"""Chaos mode: press K to launch ALL opponent cars into the air!"""

from d3ml import Cars, Color, Game, Key, Overlay, Vec3

Game.wait_until_running()

while Game.is_running():
    if Key.pressed(Key.K):
        for ai_car in Cars.ai():
            ai_car.add_velocity(Vec3(0.0, 14.0, 0.0))
            ai_car.barrel_roll(8.0)
        Game.log(f"Launched {len(Cars.ai())} AI cars!")

    if Key.pressed(Key.J):
        Cars.jump_all(12.0)

    if Game.in_race():
        Overlay.text(24, 60, f"CARS: {Cars.count} | [K] YEET AI  [J] JUMP ALL", Color.MAGENTA, scale=2)

    Game.tick()
