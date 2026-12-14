"""6-DOF Flyhack / Noclip Mod for DiRT 3 (replaces flyhack_mod.dll).

Controls:
  F3 / D-Pad Up   - Toggle Flyhack ON/OFF
  W/A/S/D         - Move forward/backward/strafe (or Left Stick)
  Space / LCtrl,C - Fly up / down (or RT / LT)
  LShift / LAlt   - Boost (x2.5) / Slow (x0.35) (or Gamepad A / B)
  Arrows / Q, E   - Yaw, Pitch, Roll (or Right Stick / LB, RB)
  Numpad 4/6/8/2/7/9/5 - Alternate rotation & level horizon
  R / Numpad 5    - Level horizon (or Gamepad X)
"""

import math

from d3ml import Car, Color, Game, Key, Overlay, Pad, Vec3

FLY_SPEED = 35.0       # m/s (~126 km/h)
BOOST_MULT = 2.5
SLOW_MULT = 0.35
TURN_SPEED_DEG = 90.0
ROLL_SPEED_DEG = 90.0
NOCLIP = True
LOCK_CAMERA = True

DEG2RAD = math.pi / 180.0
flying = False

Game.wait_until_running()
Game.log("Flyhack script ready! Press [F3] or [DPad Up] to toggle.")

while Game.is_running():
    if Key.pressed(Key.F3) or Pad.pressed(Pad.DPAD_UP):
        if Game.in_race():
            flying = not flying
            if flying:
                Car.noclip = NOCLIP
                Game.lock_camera = LOCK_CAMERA
                Car.fly(Vec3.ZERO, Vec3.ZERO, noclip=NOCLIP)
                Game.log("Flyhack ON (WASD fly, Space/Ctrl up/down, Arrows/QE rotate, R level)")
            else:
                Car.fly(None, None)
                Car.noclip = False
                Game.lock_camera = None
                Car.vel = Vec3(0.0, -1.0, 0.0)
                Game.snap_camera()
                Game.log("Flyhack OFF")

    if flying and not Game.in_race():
        flying = False
        Car.fly(None, None)
        Car.noclip = False
        Game.lock_camera = None

    if flying:
        fwd_in = (1.0 if Key.held(Key.W) else 0.0) - (1.0 if Key.held(Key.S) else 0.0)
        strafe_in = (1.0 if Key.held(Key.D) else 0.0) - (1.0 if Key.held(Key.A) else 0.0)
        vert_in = (1.0 if Key.held(Key.SPACE) else 0.0) - (1.0 if (Key.held(Key.LCTRL) or Key.held(Key.C)) else 0.0)

        yaw_in = (1.0 if Key.held(Key.LEFT) else 0.0) - (1.0 if Key.held(Key.RIGHT) else 0.0)
        pitch_in = (1.0 if Key.held(Key.UP) else 0.0) - (1.0 if Key.held(Key.DOWN) else 0.0)
        roll_in = (1.0 if Key.held(Key.Q) else 0.0) - (1.0 if Key.held(Key.E) else 0.0)
        level = Key.held(Key.R) or Key.held(Key.NUM5)

        yaw_in += (1.0 if Key.held(Key.NUM4) else 0.0) - (1.0 if Key.held(Key.NUM6) else 0.0)
        pitch_in += (1.0 if Key.held(Key.NUM8) else 0.0) - (1.0 if Key.held(Key.NUM2) else 0.0)
        roll_in += (1.0 if Key.held(Key.NUM7) else 0.0) - (1.0 if Key.held(Key.NUM9) else 0.0)

        boost = Key.held(Key.LSHIFT)
        slow = Key.held(Key.LALT)

        if Pad.connected:
            lx, ly = Pad.left_stick
            rx, ry = Pad.right_stick
            strafe_in += lx
            fwd_in += ly
            yaw_in -= rx
            pitch_in += ry
            vert_in += Pad.rt - Pad.lt
            if Pad.held(Pad.LB):
                roll_in += 1.0
            if Pad.held(Pad.RB):
                roll_in -= 1.0
            boost = boost or Pad.held(Pad.A)
            slow = slow or Pad.held(Pad.B)
            level = level or Pad.held(Pad.X)

        fwd_in = max(-1.0, min(1.0, fwd_in))
        strafe_in = max(-1.0, min(1.0, strafe_in))
        vert_in = max(-1.0, min(1.0, vert_in))
        yaw_in = max(-1.0, min(1.0, yaw_in))
        pitch_in = max(-1.0, min(1.0, pitch_in))
        roll_in = max(-1.0, min(1.0, roll_in))

        fwd, right, up = Car.forward, Car.right, Car.up
        move_dir = fwd * fwd_in + right * strafe_in + Vec3.UP * vert_in

        speed = FLY_SPEED * (BOOST_MULT if boost else 1.0) * (SLOW_MULT if slow else 1.0)
        target_vel = move_dir.normalized() * speed if move_dir.length > 0.001 else Vec3.ZERO

        if level:
            tilt_axis = up.cross(Vec3.UP)
            tilt = tilt_axis.length
            target_ang = tilt_axis.normalized() * min(tilt * 6.0, 5.0) if tilt > 0.005 else Vec3.ZERO
        else:
            turn_rad = TURN_SPEED_DEG * DEG2RAD
            roll_rad = ROLL_SPEED_DEG * DEG2RAD
            target_ang = (
                up * (yaw_in * turn_rad)
                + right * (pitch_in * turn_rad)
                + fwd * (roll_in * roll_rad)
            )

        Car.fly(target_vel, target_ang, noclip=NOCLIP)

        sw, _ = Game.screen_size
        spd_kmh = target_vel.length * 3.6
        label = f"FLYHACK ON | {spd_kmh:.0f} KM/H | WASD+SPACE/CTRL | ARROWS/QE | [R] LEVEL"
        Overlay.rect(sw * 0.5 - 265, 16, 530, 26, Color.DARK_BG)
        Overlay.frame(sw * 0.5 - 265, 16, 530, 26, Color.CYAN, 1.0)
        Overlay.text(sw * 0.5 - 252, 22, label, Color.CYAN, scale=2.0)

    Game.tick()
