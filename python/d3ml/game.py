"""Game lifecycle, tick loop, logging, camera/FOV, and immediate-mode HUD Overlay."""

from __future__ import annotations

import time
from typing import Callable

from ._ipc import (
    CMD_CAMERA_SNAP,
    CMD_LOG,
    MAX_OVERLAY_CMDS,
    OV_FRAME,
    OV_RECT,
    OV_RECT_H,
    OV_RECT_V,
    OV_TEXT,
    OverlayCmd,
    get_client,
)
from .car import CarHandle, Cars
from .keys import Key, Pad
from .math3d import Color


class _OverlayCanvas:
    """Immediate-mode HUD overlay queued each frame and flushed on Game.tick()."""

    def __init__(self) -> None:
        self._cmds: list[OverlayCmd] = []

    def clear(self) -> None:
        self._cmds.clear()

    def _push(
        self,
        ov_type: int,
        x: float,
        y: float,
        w: float = 0.0,
        h: float = 0.0,
        extra: float = 0.0,
        c0: int = Color.WHITE,
        c1: int = Color.WHITE,
        text: str = "",
    ) -> None:
        if len(self._cmds) >= MAX_OVERLAY_CMDS:
            return
        cmd = OverlayCmd()
        cmd.type = ov_type
        cmd.c0 = int(c0) & 0xFFFFFFFF
        cmd.c1 = int(c1) & 0xFFFFFFFF
        cmd.x = float(x)
        cmd.y = float(y)
        cmd.w = float(w)
        cmd.h = float(h)
        cmd.extra = float(extra)
        if text:
            cmd.text = text.encode("ascii", errors="replace")[:47]
        self._cmds.append(cmd)

    def rect(self, x: float, y: float, w: float, h: float, color: int = Color.DARK_BG) -> None:
        self._push(OV_RECT, x, y, w, h, c0=color)

    def rect_h(self, x: float, y: float, w: float, h: float, color_left: int, color_right: int) -> None:
        self._push(OV_RECT_H, x, y, w, h, c0=color_left, c1=color_right)

    def rect_v(self, x: float, y: float, w: float, h: float, color_top: int, color_bottom: int) -> None:
        self._push(OV_RECT_V, x, y, w, h, c0=color_top, c1=color_bottom)

    def frame(self, x: float, y: float, w: float, h: float, color: int = Color.WHITE, thickness: float = 1.0) -> None:
        self._push(OV_FRAME, x, y, w, h, extra=thickness, c0=color)

    def bar(
        self,
        x: float,
        y: float,
        w: float,
        h: float,
        ratio: float,
        color: int = Color.CYAN,
        bg: int = Color.DARK_BG,
        border: int = Color.GRAY,
    ) -> None:
        r = max(0.0, min(1.0, float(ratio)))
        self.rect(x, y, w, h, bg)
        if r > 0.005:
            self.rect(x + 1.0, y + 1.0, max(1.0, (w - 2.0) * r), max(1.0, h - 2.0), color)
        if border:
            self.frame(x, y, w, h, border, 1.0)

    def text(
        self,
        x: float,
        y: float,
        msg: str,
        color: int = Color.WHITE,
        scale: float = 2.0,
        shadow: bool = True,
    ) -> None:
        s = str(msg)
        if shadow:
            self._push(OV_TEXT, x + max(1.0, scale * 0.5), y + max(1.0, scale * 0.5), extra=scale, c0=0xCC000000, text=s)
        self._push(OV_TEXT, x, y, extra=scale, c0=color, text=s)

    def flush(self) -> None:
        get_client().flush_overlay(self._cmds)
        self._cmds.clear()


Overlay = _OverlayCanvas()


class _GameAPI:
    """Main entry point for DiRT 3 script lifecycle, ticks, camera, and logging."""

    def __init__(self) -> None:
        self._last_tick_time = time.monotonic()
        self._dt = 1.0 / 60.0

    def is_running(self) -> bool:
        """True while DiRT 3 is running with Modloader ScriptBridge loaded."""
        return get_client().ensure_connected()

    def wait_until_running(self, timeout: float | None = None, poll_interval: float = 0.1) -> bool:
        """Block until DiRT 3 is running (or timeout expires)."""
        start = time.monotonic()
        while not self.is_running():
            if timeout is not None and (time.monotonic() - start) >= timeout:
                return False
            time.sleep(poll_interval)
        return True

    def in_race(self) -> bool:
        """True when in an active race / free-roam session (False in menus)."""
        shm = get_client().shm
        return bool(shm is not None and shm.in_race)

    def is_focused(self) -> bool:
        """True when the DiRT 3 game window has focus."""
        shm = get_client().shm
        return bool(shm is not None and shm.window_focused)

    def tick(self, hz: float | None = None, wait_physics: bool = False) -> float:
        """Flush overlay/state, sync to the next game frame, advance Key/Pad state, and return dt."""
        Overlay.flush()
        client = get_client()

        if hz is not None and hz > 0.0:
            target = 1.0 / float(hz)
            elapsed = time.monotonic() - self._last_tick_time
            if elapsed < target:
                time.sleep(target - elapsed)
            client.touch_heartbeat()
        else:
            client.wait_tick(wait_physics=wait_physics, timeout_ms=30)

        now = time.monotonic()
        self._dt = max(1e-4, min(0.25, now - self._last_tick_time))
        self._last_tick_time = now

        Key.advance_tick()
        Pad.advance_tick()
        return self._dt

    def sleep(self, seconds: float) -> None:
        """Wait `seconds` while continuing to tick & keep overrides/overlay alive."""
        end = time.monotonic() + float(seconds)
        while time.monotonic() < end and self.is_running():
            self.tick()

    @property
    def dt(self) -> float:
        shm = get_client().shm
        if shm is not None and shm.frame_dt > 0.0:
            return float(shm.frame_dt)
        return self._dt

    delta_time = dt

    @property
    def physics_dt(self) -> float:
        shm = get_client().shm
        return float(shm.physics_dt) if shm is not None else 0.016

    @property
    def time(self) -> float:
        shm = get_client().shm
        return (shm.game_uptime_ms / 1000.0) if shm is not None else 0.0

    @property
    def frame(self) -> int:
        shm = get_client().shm
        return int(shm.frame_seq) if shm is not None else 0

    @property
    def physics_frame(self) -> int:
        shm = get_client().shm
        return int(shm.physics_seq) if shm is not None else 0

    @property
    def screen_size(self) -> tuple[float, float]:
        shm = get_client().shm
        return (float(shm.screen_w), float(shm.screen_h)) if shm is not None else (1280.0, 720.0)

    @property
    def car_count(self) -> int:
        return Cars.count

    @property
    def cars(self) -> list[CarHandle]:
        return Cars.all()

    @property
    def fov(self) -> float | None:
        cl = get_client().slot
        return float(cl.fov_deg) if (cl is not None and cl.has_fov) else None

    @fov.setter
    def fov(self, degrees: float | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if degrees is None:
            cl.has_fov = 0
        else:
            cl.fov_deg = max(15.0, min(165.0, float(degrees)))
            cl.has_fov = 1

    @property
    def lock_camera(self) -> bool:
        cl = get_client().slot
        return bool(cl.lock_camera) if (cl is not None and cl.has_lock_camera) else False

    @lock_camera.setter
    def lock_camera(self, enabled: bool | None) -> None:
        cl = get_client().slot
        if cl is None:
            return
        if enabled is None:
            cl.has_lock_camera = 0
            cl.lock_camera = 0
        else:
            cl.lock_camera = 1 if enabled else 0
            cl.has_lock_camera = 1

    def snap_camera(self) -> None:
        """Instantly snap the chase camera behind the player car."""
        get_client().send_command(CMD_CAMERA_SNAP, -1)

    def _send_log(self, level: int, msg: str) -> None:
        text = str(msg)
        # Split long messages into 50-char chunks so nothing is truncated in Modloader console
        if not text:
            return
        for i in range(0, len(text), 50):
            get_client().send_command(CMD_LOG, -1, flags=level, text=text[i : i + 50])

    def log(self, msg: object) -> None:
        self._send_log(0, str(msg))

    def warn(self, msg: object) -> None:
        self._send_log(1, str(msg))

    def error(self, msg: object) -> None:
        self._send_log(2, str(msg))

    def run(self, callback: Callable[[float], object], wait: bool = True) -> None:
        """Optional callback loop helper: calls `callback(dt)` every tick until Game exits or callback returns False."""
        if wait and not self.is_running():
            self.wait_until_running()
        while self.is_running():
            dt = self.tick()
            if callback(dt) is False:
                break

    def on_tick(self, fn: Callable[[float], object]) -> Callable[[float], object]:
        """Decorator shorthand that immediately runs `fn(dt)` every game tick."""
        self.run(fn)
        return fn


Game = _GameAPI()
Camera = Game
