"""Vehicle control and telemetry API (`Car` and `Cars`) for d3ml."""

from __future__ import annotations

from ._ipc import (
    CMD_ADD_ANG_VEL,
    CMD_ADD_POS,
    CMD_ADD_VEL,
    CMD_BOOST_FWD,
    CMD_JUMP,
    CMD_LEVEL_HORIZON,
    CMD_SET_ANG_VEL,
    CMD_SET_MASS,
    CMD_SET_POS,
    CMD_SET_VEL,
    get_client,
)
from .math3d import Vec3, _BoundVec3


class CarHandle:
    """Represents a vehicle in DiRT 3 (index -1 = player car, 0..15 = specific car slot)."""

    def __init__(self, car_idx: int = -1) -> None:
        self._idx = car_idx

    def __repr__(self) -> str:
        st = get_client().get_car(self._idx)
        if st is None:
            return f"<CarHandle idx={self._idx} (inactive)>"
        model = st.model.decode("utf-8", errors="ignore").rstrip("\x00") or "?"
        return f"<CarHandle idx={self._idx} model={model!r} speed={st.speed_mps * 3.6:.1f} km/h>"

    def __bool__(self) -> bool:
        return self.exists

    @property
    def index(self) -> int:
        return self._idx

    @property
    def exists(self) -> bool:
        return get_client().get_car(self._idx) is not None

    @property
    def is_player(self) -> bool:
        st = get_client().get_car(self._idx)
        return bool(st is not None and st.is_player)

    @property
    def model(self) -> str:
        st = get_client().get_car(self._idx)
        return st.model.decode("utf-8", errors="ignore").rstrip("\x00") if st else ""

    @property
    def name(self) -> str:
        st = get_client().get_car(self._idx)
        return st.name.decode("utf-8", errors="ignore").rstrip("\x00") if st else ""

    @property
    def pos(self) -> Vec3:
        st = get_client().get_car(self._idx)
        if st is None:
            return Vec3.ZERO
        def _on_set(axis: int, val: float) -> None:
            mask = 1 << axis
            args = [0.0, 0.0, 0.0]
            args[axis] = val
            get_client().send_command(CMD_SET_POS, self._idx, flags=mask, f0=args[0], f1=args[1], f2=args[2])
        return _BoundVec3(st.pos[0], st.pos[1], st.pos[2], _on_set)

    @pos.setter
    def pos(self, value: Vec3 | tuple[float, float, float]) -> None:
        v = value if isinstance(value, Vec3) else Vec3(*value)
        get_client().send_command(CMD_SET_POS, self._idx, flags=7, f0=v.x, f1=v.y, f2=v.z)

    @property
    def vel(self) -> Vec3:
        st = get_client().get_car(self._idx)
        if st is None:
            return Vec3.ZERO
        def _on_set(axis: int, val: float) -> None:
            mask = 1 << axis
            args = [0.0, 0.0, 0.0]
            args[axis] = val
            get_client().send_command(CMD_SET_VEL, self._idx, flags=mask, f0=args[0], f1=args[1], f2=args[2])
        return _BoundVec3(st.vel[0], st.vel[1], st.vel[2], _on_set)

    @vel.setter
    def vel(self, value: Vec3 | tuple[float, float, float]) -> None:
        v = value if isinstance(value, Vec3) else Vec3(*value)
        get_client().send_command(CMD_SET_VEL, self._idx, flags=7, f0=v.x, f1=v.y, f2=v.z)

    @property
    def ang_vel(self) -> Vec3:
        st = get_client().get_car(self._idx)
        if st is None:
            return Vec3.ZERO
        def _on_set(axis: int, val: float) -> None:
            mask = 1 << axis
            args = [0.0, 0.0, 0.0]
            args[axis] = val
            get_client().send_command(CMD_SET_ANG_VEL, self._idx, flags=mask, f0=args[0], f1=args[1], f2=args[2])
        return _BoundVec3(st.ang_vel[0], st.ang_vel[1], st.ang_vel[2], _on_set)

    @ang_vel.setter
    def ang_vel(self, value: Vec3 | tuple[float, float, float]) -> None:
        v = value if isinstance(value, Vec3) else Vec3(*value)
        get_client().send_command(CMD_SET_ANG_VEL, self._idx, flags=7, f0=v.x, f1=v.y, f2=v.z)

    @property
    def forward(self) -> Vec3:
        st = get_client().get_car(self._idx)
        return Vec3(st.forward[0], st.forward[1], st.forward[2]).normalized(Vec3.FORWARD) if st else Vec3.FORWARD

    @property
    def right(self) -> Vec3:
        st = get_client().get_car(self._idx)
        return Vec3(st.right[0], st.right[1], st.right[2]).normalized(Vec3.RIGHT) if st else Vec3.RIGHT

    @property
    def up(self) -> Vec3:
        st = get_client().get_car(self._idx)
        return Vec3(st.up[0], st.up[1], st.up[2]).normalized(Vec3.UP) if st else Vec3.UP

    @property
    def speed(self) -> float:
        """Forward speed in m/s."""
        st = get_client().get_car(self._idx)
        return float(st.speed_mps) if st else 0.0

    speed_mps = speed

    @property
    def speed_kmh(self) -> float:
        return self.speed * 3.6

    @property
    def speed_mph(self) -> float:
        return self.speed * 2.236936

    @property
    def distance(self) -> float:
        st = get_client().get_car(self._idx)
        return float(st.distance) if st else 0.0

    @property
    def accel(self) -> Vec3:
        st = get_client().get_car(self._idx)
        return Vec3(st.accel[0], st.accel[1], st.accel[2]) if st else Vec3.ZERO

    @property
    def g_force(self) -> Vec3:
        return self.accel / 9.80665

    @property
    def rpm(self) -> float:
        st = get_client().get_car(self._idx)
        return float(st.rpm) if st else 0.0

    @property
    def max_rpm(self) -> float:
        st = get_client().get_car(self._idx)
        return float(st.max_rpm) if st else 8500.0

    @property
    def gear(self) -> int:
        st = get_client().get_car(self._idx)
        return int(st.gear) if st else 0

    @property
    def gear_name(self) -> str:
        g = self.gear
        if g < 0:
            return "R"
        if g == 0:
            return "N"
        return str(g)

    @property
    def mass(self) -> float:
        st = get_client().get_car(self._idx)
        return float(st.mass) if st else 0.0

    @mass.setter
    def mass(self, kg: float) -> None:
        get_client().send_command(CMD_SET_MASS, self._idx, f0=float(kg))

    @property
    def throttle(self) -> float:
        st = get_client().get_car(self._idx)
        return float(st.throttle) if st else 0.0

    @property
    def brake(self) -> float:
        st = get_client().get_car(self._idx)
        return float(st.brake) if st else 0.0

    @property
    def steer(self) -> float:
        st = get_client().get_car(self._idx)
        return float(st.steer) if st else 0.0

    @property
    def clutch(self) -> float:
        st = get_client().get_car(self._idx)
        return float(st.clutch) if st else 0.0

    @property
    def wheel_spin(self) -> bool:
        st = get_client().get_car(self._idx)
        return bool(st.wheel_spin) if st else False

    @property
    def tire_compound(self) -> int:
        st = get_client().get_car(self._idx)
        return int(st.tire_compound) if st else 0

    @property
    def race_status(self) -> int:
        st = get_client().get_car(self._idx)
        return int(st.race_status) if st else -1

    # -------------------------------------------------------------------------
    # Fun & Physics Actions (One-Shot)
    # -------------------------------------------------------------------------
    def jump(self, power: float = 8.0, lift: float = 0.05) -> None:
        """Launch the car upward (+Y) with `power` m/s vertical velocity."""
        get_client().send_command(CMD_JUMP, self._idx, f0=float(power), f1=float(lift))

    def boost(self, power: float = 12.0) -> None:
        """Add `power` m/s forward velocity impulse along the car's nose."""
        get_client().send_command(CMD_BOOST_FWD, self._idx, f0=float(power))

    def add_velocity(self, delta: Vec3 | tuple[float, float, float]) -> None:
        """Add world velocity vector (m/s)."""
        v = delta if isinstance(delta, Vec3) else Vec3(*delta)
        get_client().send_command(CMD_ADD_VEL, self._idx, f0=v.x, f1=v.y, f2=v.z)

    impulse = add_velocity

    def push(self, direction: Vec3, power: float = 10.0) -> None:
        """Add velocity in the normalized `direction` scaled by `power` m/s."""
        self.add_velocity(direction.normalized() * float(power))

    def set_velocity(self, vel: Vec3 | tuple[float, float, float]) -> None:
        self.vel = vel

    def add_pos(self, delta: Vec3 | tuple[float, float, float]) -> None:
        v = delta if isinstance(delta, Vec3) else Vec3(*delta)
        get_client().send_command(CMD_ADD_POS, self._idx, f0=v.x, f1=v.y, f2=v.z)

    def teleport(self, pos: Vec3 | tuple[float, float, float], stop: bool = False) -> None:
        """Teleport car to world coordinates `pos`."""
        self.pos = pos
        if stop:
            self.stop()

    def stop(self) -> None:
        """Immediately halt linear and angular velocity."""
        get_client().send_command(CMD_SET_VEL, self._idx, flags=7, f0=0.0, f1=0.0, f2=0.0)
        get_client().send_command(CMD_SET_ANG_VEL, self._idx, flags=7, f0=0.0, f1=0.0, f2=0.0)

    def spin(self, ang_vel: Vec3 | tuple[float, float, float]) -> None:
        """Add angular velocity (rad/s) around world XYZ axes."""
        v = ang_vel if isinstance(ang_vel, Vec3) else Vec3(*ang_vel)
        get_client().send_command(CMD_ADD_ANG_VEL, self._idx, f0=v.x, f1=v.y, f2=v.z)

    add_angular_velocity = spin

    def barrel_roll(self, speed: float = 7.0) -> None:
        """Spin around the car's forward axis."""
        self.spin(self.forward * float(speed))

    def backflip(self, speed: float = 6.0) -> None:
        """Pitch nose up around the car's right axis."""
        self.spin(self.right * (-float(speed)))

    def upright(self, lift: float = 0.6, strength: float = 8.0) -> None:
        """Nudge car upward and level horizon back toward upright."""
        if lift != 0.0:
            self.add_pos(Vec3(0.0, float(lift), 0.0))
        get_client().send_command(CMD_LEVEL_HORIZON, self._idx, f0=float(strength))


class PlayerCar(CarHandle):
    """Player car proxy with continuous physics & control override properties."""

    def __init__(self) -> None:
        super().__init__(-1)

    @property
    def gravity(self) -> float:
        cl = get_client().slot
        return float(cl.gravity) if (cl is not None and cl.has_gravity) else 1.0

    @gravity.setter
    def gravity(self, scale: float | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if scale is None:
            cl.has_gravity = 0
            cl.gravity = 1.0
        else:
            cl.gravity = float(scale)
            cl.has_gravity = 1

    @property
    def noclip(self) -> bool:
        cl = get_client().slot
        return bool(cl.noclip) if (cl is not None and cl.has_noclip) else False

    @noclip.setter
    def noclip(self, enabled: bool | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if enabled is None:
            cl.has_noclip = 0
            cl.noclip = 0
        else:
            cl.noclip = 1 if enabled else 0
            cl.has_noclip = 1

    @property
    def freeze(self) -> bool:
        cl = get_client().slot
        return bool(cl.freeze) if (cl is not None and cl.has_freeze) else False

    @freeze.setter
    def freeze(self, enabled: bool | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if enabled is None:
            cl.has_freeze = 0
            cl.freeze = 0
        else:
            cl.freeze = 1 if enabled else 0
            cl.has_freeze = 1

    @property
    def accel_force(self) -> Vec3 | None:
        cl = get_client().slot
        if cl is None or not cl.has_accel:
            return None
        return Vec3(cl.accel[0], cl.accel[1], cl.accel[2])

    @accel_force.setter
    def accel_force(self, vec: Vec3 | tuple[float, float, float] | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if vec is None:
            cl.has_accel = 0
            cl.accel[0] = cl.accel[1] = cl.accel[2] = 0.0
        else:
            v = vec if isinstance(vec, Vec3) else Vec3(*vec)
            cl.accel[0] = v.x
            cl.accel[1] = v.y
            cl.accel[2] = v.z
            cl.has_accel = 1

    @property
    def hold_vel(self) -> Vec3 | None:
        cl = get_client().slot
        if cl is None or not cl.has_vel_override:
            return None
        return Vec3(cl.vel_override[0], cl.vel_override[1], cl.vel_override[2])

    @hold_vel.setter
    def hold_vel(self, vec: Vec3 | tuple[float, float, float] | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if vec is None:
            cl.has_vel_override = 0
            cl.vel_noclip_step = 0
        else:
            v = vec if isinstance(vec, Vec3) else Vec3(*vec)
            cl.vel_override[0] = v.x
            cl.vel_override[1] = v.y
            cl.vel_override[2] = v.z
            cl.has_vel_override = 1

    @property
    def hold_ang_vel(self) -> Vec3 | None:
        cl = get_client().slot
        if cl is None or not cl.has_ang_vel_override:
            return None
        return Vec3(cl.ang_vel_override[0], cl.ang_vel_override[1], cl.ang_vel_override[2])

    @hold_ang_vel.setter
    def hold_ang_vel(self, vec: Vec3 | tuple[float, float, float] | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if vec is None:
            cl.has_ang_vel_override = 0
        else:
            v = vec if isinstance(vec, Vec3) else Vec3(*vec)
            cl.ang_vel_override[0] = v.x
            cl.ang_vel_override[1] = v.y
            cl.ang_vel_override[2] = v.z
            cl.has_ang_vel_override = 1

    def fly(
        self,
        vel: Vec3 | tuple[float, float, float] | None = None,
        ang_vel: Vec3 | tuple[float, float, float] | None = None,
        noclip: bool = True,
    ) -> None:
        """Continuously hold flight velocity & angular velocity on every physics step (pass None to stop)."""
        cl = get_client().slot
        if cl is None:
            return
        if vel is None and ang_vel is None:
            cl.has_vel_override = 0
            cl.has_ang_vel_override = 0
            cl.vel_noclip_step = 0
            return
        if vel is not None:
            v = vel if isinstance(vel, Vec3) else Vec3(*vel)
            cl.vel_override[0] = v.x
            cl.vel_override[1] = v.y
            cl.vel_override[2] = v.z
            cl.vel_noclip_step = 1 if noclip else 0
            cl.has_vel_override = 1
        if ang_vel is not None:
            w = ang_vel if isinstance(ang_vel, Vec3) else Vec3(*ang_vel)
            cl.ang_vel_override[0] = w.x
            cl.ang_vel_override[1] = w.y
            cl.ang_vel_override[2] = w.z
            cl.has_ang_vel_override = 1

    # Allow setting Car.throttle = 1.0 (or None to release override) while keeping getter reading live telemetry
    @CarHandle.throttle.setter
    def throttle(self, value: float | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if value is None:
            cl.has_throttle = 0
        else:
            cl.throttle = max(0.0, min(1.0, float(value)))
            cl.has_throttle = 1

    @CarHandle.brake.setter
    def brake(self, value: float | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if value is None:
            cl.has_brake = 0
        else:
            cl.brake = max(0.0, min(1.0, float(value)))
            cl.has_brake = 1

    @CarHandle.steer.setter
    def steer(self, value: float | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if value is None:
            cl.has_steer = 0
        else:
            cl.steer = max(-1.0, min(1.0, float(value)))
            cl.has_steer = 1

    @CarHandle.clutch.setter
    def clutch(self, value: float | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if value is None:
            cl.has_clutch = 0
        else:
            cl.clutch = max(0.0, min(1.0, float(value)))
            cl.has_clutch = 1

    def reset_overrides(self) -> None:
        """Clear all continuous overrides set by this script."""
        cl = get_client().slot
        if cl is None:
            return
        cl.has_gravity = 0
        cl.gravity_all = 0
        cl.has_noclip = 0
        cl.has_freeze = 0
        cl.has_throttle = 0
        cl.has_brake = 0
        cl.has_steer = 0
        cl.has_clutch = 0
        cl.has_accel = 0
        cl.has_vel_override = 0
        cl.has_ang_vel_override = 0
        cl.vel_noclip_step = 0


class _CarsCollection:
    """Access all active cars in the current race (player + AI / opponents)."""

    @property
    def gravity(self) -> float:
        cl = get_client().slot
        return float(cl.gravity) if (cl is not None and cl.has_gravity and cl.gravity_all) else 1.0

    @gravity.setter
    def gravity(self, scale: float | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if scale is None:
            cl.has_gravity = 0
            cl.gravity_all = 0
            cl.gravity = 1.0
        else:
            cl.gravity = float(scale)
            cl.gravity_all = 1
            cl.has_gravity = 1

    @property
    def count(self) -> int:
        cnt, _ = get_client().read_cars()
        return cnt

    def all(self) -> list[CarHandle]:
        cnt, raw = get_client().read_cars()
        return [CarHandle(i) for i in range(cnt) if raw[i].valid]

    def ai(self) -> list[CarHandle]:
        cnt, raw = get_client().read_cars()
        return [CarHandle(i) for i in range(cnt) if raw[i].valid and not raw[i].is_player]

    def __getitem__(self, idx: int) -> CarHandle:
        return CarHandle(idx)

    def __len__(self) -> int:
        return self.count

    def jump_all(self, power: float = 10.0, lift: float = 0.05) -> None:
        """Make every active car on the track jump at once."""
        get_client().send_command(CMD_JUMP, -2, f0=float(power), f1=float(lift))

    def impulse_all(self, delta: Vec3 | tuple[float, float, float]) -> None:
        v = delta if isinstance(delta, Vec3) else Vec3(*delta)
        get_client().send_command(CMD_ADD_VEL, -2, f0=v.x, f1=v.y, f2=v.z)


Car = PlayerCar()
Cars = _CarsCollection()
