# d3ml — Python Scripting SDK for DiRT 3

Write gameplay scripts, vehicle stunts, physics tweaks, and custom DX9/DX11 HUD overlays for **DiRT 3** in plain Python — no C++ compilation required and zero external Python dependencies.

## Quick Start

1. Make sure `dinput8.dll` and `mods/script_bridge.dll` are installed in your DiRT 3 directory (`xmake` deploys them automatically).
2. Make `d3ml` importable in Python (one-time setup):
   ```powershell
   # Option A (no setuptools required): add a .pth file to site-packages
   python -c "import site, pathlib; sp = [p for p in site.getsitepackages() if p.endswith('site-packages')][0]; (pathlib.Path(sp) / 'd3ml.pth').write_text('d:\\DiRT3Modloader\\modloader\\python\n')"

   # Option B: editable install (requires setuptools)
   pip install -e d:\DiRT3Modloader\modloader\python
   ```
3. Launch DiRT 3 and run any Python script:
   ```python
   from d3ml import Game, Vec3, Key, Car

   while Game.is_running():
       if Key.pressed(Key.SPACE):
           Car.jump(10.0)  # or Car.vel.y += 10
       Game.tick()
   ```

## Auto-Running Scripts (`mods/scripts/`)

Drop any `*.py` script into `<DiRT 3>/mods/scripts/` and `script_bridge.dll` will automatically:
- Launch it when DiRT 3 starts (`AutoRunScripts = 1` in `script_bridge.ini`).
- Forward `print()` output and errors into the modloader console.
- Hot-reload the script whenever you save changes.

Files starting with `_` are ignored. You can also run scripts manually from any terminal at any time (multiple scripts can run concurrently).

## API Reference

- **`Game`** (alias `Camera`):
  - Lifecycle: `is_running()`, `wait_until_running(timeout=None)`, `in_race()`, `is_focused()`, `tick(hz=None, wait_physics=False)`, `sleep(sec)`, `run(fn)`, `@Game.on_tick`
  - Properties & Camera: `dt`, `physics_dt`, `time`, `frame`, `physics_frame`, `screen_size`, `car_count`, `cars`, `fov` (`float | None`), `lock_camera` (`bool | None`), `snap_camera()`
  - Logging: `log(msg)`, `warn(msg)`, `error(msg)`
- **`Car`** (player car) & **`Cars`** (`Cars.all()`, `Cars.ai()`, `Cars.count`, `Cars.jump_all(power)`, `Cars.impulse_all(vec)`):
  - Actions: `jump(power=8.0)`, `boost(power=12.0)`, `add_velocity(vec)`, `push(dir, power)`, `teleport(pos, stop=False)`, `stop()`, `spin(ang_vel)`, `barrel_roll(speed=7.0)`, `backflip(speed=6.0)`, `upright()`
  - Read/Write: `pos`, `vel`, `ang_vel`, `mass`, `gravity`, `noclip`, `freeze`, `accel_force`, `throttle`, `brake`, `steer`, `clutch`, `reset_overrides()`
  - Read-only telemetry: `exists`, `model`, `name`, `forward`, `right`, `up`, `speed`, `speed_kmh`, `speed_mph`, `rpm`, `max_rpm`, `gear`, `gear_name`, `accel`, `g_force`, `distance`, `wheel_spin`, `tire_compound`, `race_status`
- **`Key`** & **`Pad`**:
  - `Key.pressed(key)` (single tick on key down), `Key.held(key)` (while held), `Key.released(key)` (on key up); supports `Key.SPACE`, `Key.LSHIFT`, `Key.W`..`Key.Z`, `Key.F1`..`Key.F12`, or string names like `"SPACE"`.
  - `Pad.pressed(...)`, `Pad.held(...)`, `Pad.released(...)`, `Pad.left_stick`, `Pad.right_stick`, `Pad.lt`, `Pad.rt`, `Pad.connected`.
- **`Overlay`** & **`Color`**:
  - Immediate-mode HUD flushed on `Game.tick()`: `Overlay.text(x, y, msg, color, scale)`, `Overlay.rect(...)`, `Overlay.rect_h(...)`, `Overlay.rect_v(...)`, `Overlay.frame(...)`, `Overlay.bar(x, y, w, h, ratio, color)`.
- **`Vec3`**:
  - 3D vector (`+Y` is up) with `+`, `-`, `*`, `/`, `dot()`, `cross()`, `normalized()`, `dist()`, `lerp()`, `flat()`, `Vec3.ZERO`, `Vec3.UP`, `Vec3.FORWARD`, `Vec3.RIGHT`.

## Included Mod Scripts (`scripts/`)

All built-in mods are implemented as auto-loaded Python scripts in [scripts/](scripts/) (deployed to `<DiRT 3>/mods/scripts/`):
- [flyhack.py](scripts/flyhack.py) — 6-DOF noclip flight (`F3` / `DPad Up`, `WASD`, `Space`/`LCtrl`, Arrows/`Q`/`E`, `R` level, gamepad support).
- [fov.py](scripts/fov.py) — Smooth chase-camera FOV changer (`]` / `[`, `Backspace` to reset).
- [gravity.py](scripts/gravity.py) — Gravity presets (`F6`, `PgUp`/`PgDn`, `Home` to reset).
- [nitro.py](scripts/nitro.py) — Nitro boost with tank, regen, DX9/DX11 gauge, and speed vignette (`LShift` / `L3`).
- [telemetry.py](scripts/telemetry.py) — Live DX9/DX11 telemetry HUD (`F9` to toggle).

Additional small snippets are in [examples/](examples/) (`jump.py`, `acrobatics.py`, `low_gravity_hud.py`, `nitro_simple.py`, `chaos_ai.py`).

## Tests

```powershell
python -m unittest discover -s modloader\python\tests -v
```
