"""Automated verification tests for d3ml shared-memory ABI and scripting API."""

from __future__ import annotations

import ctypes
from ctypes import wintypes
import os
from pathlib import Path
import sys
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))

from d3ml import Car, Cars, Color, Game, Key, Overlay, Pad, Vec3  # noqa: E402
from d3ml._ipc import (  # noqa: E402
    CMD_ADD_POS,
    CMD_ADD_VEL,
    CMD_BOOST_FWD,
    CMD_JUMP,
    CMD_LOG,
    CMD_SET_POS,
    CMD_SET_VEL,
    CarState,
    ClientSlot,
    Command,
    FRAME_EVENT0_NAME,
    FRAME_EVENT1_NAME,
    MAGIC,
    MAX_OVERLAY_CMDS,
    OV_FRAME,
    OV_RECT,
    OV_TEXT,
    OverlayCmd,
    SHM_NAME,
    SLOT_MUTEX_NAME,
    SharedMemory,
    VERSION,
    get_client,
)

_k32 = ctypes.WinDLL("kernel32", use_last_error=True)
_INVALID_HANDLE_VALUE = ctypes.c_void_p(-1).value
_PAGE_READWRITE = 0x04
_FILE_MAP_ALL_ACCESS = 0x000F001F


class TestD3MLProtocolAndAPI(unittest.TestCase):
    def test_abi_sizes_and_alignment(self) -> None:
        self.assertEqual(ctypes.sizeof(CarState), 240)
        self.assertEqual(ctypes.sizeof(Command), 80)
        self.assertEqual(ctypes.sizeof(OverlayCmd), 80)
        self.assertEqual(MAX_OVERLAY_CMDS, 128)
        self.assertEqual(ctypes.sizeof(ClientSlot) % 8, 0)
        self.assertEqual(ctypes.sizeof(SharedMemory) % 8, 0)

        self.assertEqual(SharedMemory.magic.offset, 0)
        self.assertEqual(SharedMemory.frame_seq.offset, 16)
        self.assertEqual(SharedMemory.keys_down.offset, 64)
        self.assertEqual(SharedMemory.telemetry_seq.offset, 352)
        self.assertEqual(SharedMemory.cars.offset, 360)

    def test_vec3_and_color_math(self) -> None:
        a = Vec3(1.0, 2.0, 3.0)
        b = Vec3(4.0, 5.0, 6.0)
        self.assertEqual(a + b, Vec3(5.0, 7.0, 9.0))
        self.assertEqual(b - a, Vec3(3.0, 3.0, 3.0))
        self.assertEqual(a * 2.0, Vec3(2.0, 4.0, 6.0))
        self.assertAlmostEqual(a.dot(b), 32.0)
        self.assertEqual(Vec3.RIGHT.cross(Vec3.UP), Vec3.FORWARD)
        self.assertEqual(Color.rgba(0x11, 0x22, 0x33, 0x44), 0x44112233)
        self.assertEqual(Color.hex("#FF8000", 0xAA), 0xAAFF8000)

    def test_mock_bridge_end_to_end(self) -> None:
        get_client().disconnect()
        self.assertFalse(Game.is_running())

        _k32.CreateFileMappingW.argtypes = [
            wintypes.HANDLE,
            ctypes.c_void_p,
            wintypes.DWORD,
            wintypes.DWORD,
            wintypes.DWORD,
            wintypes.LPCWSTR,
        ]
        _k32.CreateFileMappingW.restype = wintypes.HANDLE
        _k32.MapViewOfFile.argtypes = [
            wintypes.HANDLE,
            wintypes.DWORD,
            wintypes.DWORD,
            wintypes.DWORD,
            ctypes.c_size_t,
        ]
        _k32.MapViewOfFile.restype = ctypes.c_void_p
        _k32.UnmapViewOfFile.argtypes = [ctypes.c_void_p]
        _k32.UnmapViewOfFile.restype = wintypes.BOOL
        _k32.CloseHandle.argtypes = [wintypes.HANDLE]
        _k32.CloseHandle.restype = wintypes.BOOL
        _k32.CreateEventW.argtypes = [ctypes.c_void_p, wintypes.BOOL, wintypes.BOOL, wintypes.LPCWSTR]
        _k32.CreateEventW.restype = wintypes.HANDLE
        _k32.CreateMutexW.argtypes = [ctypes.c_void_p, wintypes.BOOL, wintypes.LPCWSTR]
        _k32.CreateMutexW.restype = wintypes.HANDLE
        _k32.SetEvent.argtypes = [wintypes.HANDLE]
        _k32.SetEvent.restype = wintypes.BOOL

        h_map = _k32.CreateFileMappingW(
            _INVALID_HANDLE_VALUE, None, _PAGE_READWRITE, 0, ctypes.sizeof(SharedMemory), SHM_NAME
        )
        self.assertTrue(h_map)
        view = _k32.MapViewOfFile(h_map, _FILE_MAP_ALL_ACCESS, 0, 0, ctypes.sizeof(SharedMemory))
        self.assertTrue(view)
        h_evt0 = _k32.CreateEventW(None, True, False, FRAME_EVENT0_NAME)
        h_evt1 = _k32.CreateEventW(None, True, False, FRAME_EVENT1_NAME)
        h_mtx = _k32.CreateMutexW(None, False, SLOT_MUTEX_NAME)

        def pulse_frame(seq: int) -> None:
            _k32.ResetEvent(h_evt1 if (seq & 1) == 0 else h_evt0)
            host.frame_seq = seq
            _k32.SetEvent(h_evt0 if (seq & 1) == 0 else h_evt1)

        _k32.ResetEvent.argtypes = [wintypes.HANDLE]
        _k32.ResetEvent.restype = wintypes.BOOL

        try:
            host = SharedMemory.from_address(view)
            ctypes.memset(view, 0, ctypes.sizeof(SharedMemory))
            host.magic = MAGIC
            host.version = VERSION
            host.struct_size = ctypes.sizeof(SharedMemory)
            host.game_pid = os.getpid()
            host.window_focused = 1
            host.in_race = 1
            host.frame_dt = 0.016
            host.screen_w = 1920.0
            host.screen_h = 1080.0
            host.car_count = 2

            # Player car (slot 0)
            p = host.cars[0]
            p.valid = 1
            p.is_player = 1
            p.pos[0], p.pos[1], p.pos[2] = 10.0, 20.0, 30.0
            p.vel[0], p.vel[1], p.vel[2] = 0.0, 0.0, 20.0
            p.forward[0], p.forward[1], p.forward[2] = 0.0, 0.0, 1.0
            p.right[0], p.right[1], p.right[2] = 1.0, 0.0, 0.0
            p.up[0], p.up[1], p.up[2] = 0.0, 1.0, 0.0
            p.speed_mps = 20.0
            p.rpm = 6500.0
            p.max_rpm = 8000.0
            p.gear = 3
            p.mass = 1230.0
            p.model = b"r35"
            p.name = b"Nissan GT-R R35"

            # AI car (slot 1)
            ai = host.cars[1]
            ai.valid = 1
            ai.is_player = 0
            ai.pos[0], ai.pos[1], ai.pos[2] = 15.0, 20.0, 40.0
            ai.speed_mps = 18.0
            host.frame_seq = 1

            self.assertTrue(Game.is_running())
            self.assertTrue(Game.in_race())
            self.assertTrue(Game.is_focused())
            self.assertTrue(Car.exists)
            self.assertEqual(Car.model, "r35")
            self.assertEqual(Car.name, "Nissan GT-R R35")
            self.assertAlmostEqual(Car.speed_kmh, 72.0, places=3)
            self.assertEqual(Car.gear_name, "3")
            self.assertEqual(Car.pos, Vec3(10.0, 20.0, 30.0))
            self.assertEqual(len(Cars.all()), 2)
            self.assertEqual(len(Cars.ai()), 1)

            # Prime initial key snapshot (key up), then press SPACE on next tick
            pulse_frame(2)
            Game.tick()
            self.assertFalse(Key.pressed(Key.SPACE))

            # Key edge-detection across ticks
            host.keys_down[Key.SPACE] = 1
            pulse_frame(3)
            Game.tick()
            self.assertTrue(Key.pressed(Key.SPACE))
            self.assertTrue(Key.held(Key.SPACE))
            self.assertFalse(Key.released(Key.SPACE))

            pulse_frame(4)
            Game.tick()
            self.assertFalse(Key.pressed(Key.SPACE))
            self.assertTrue(Key.held(Key.SPACE))

            host.keys_down[Key.SPACE] = 0
            pulse_frame(5)
            Game.tick()
            self.assertTrue(Key.released(Key.SPACE))

            # Commands & bound vector mutations
            Car.jump(9.5)
            Car.boost(14.0)
            Car.vel += Vec3(1.0, 2.0, 3.0)
            Car.vel.y += 5.0
            Car.pos.y += 4.0
            Cars.jump_all(11.0)
            Game.log("Hello DiRT 3")

            cl = get_client().slot
            self.assertIsNotNone(cl)
            assert cl is not None
            self.assertEqual(cl.cmd_write, 7)
            self.assertEqual(cl.cmds[0].type, CMD_JUMP)
            self.assertAlmostEqual(cl.cmds[0].f[0], 9.5, places=4)
            self.assertEqual(cl.cmds[1].type, CMD_BOOST_FWD)
            self.assertEqual(cl.cmds[2].type, CMD_SET_VEL)
            self.assertEqual(cl.cmds[2].flags, 7)
            self.assertEqual(cl.cmds[3].type, CMD_SET_VEL)
            self.assertEqual(cl.cmds[3].flags, 2)
            self.assertAlmostEqual(cl.cmds[3].f[1], 5.0, places=4)
            self.assertEqual(cl.cmds[4].type, CMD_SET_POS)
            self.assertEqual(cl.cmds[4].flags, 2)
            self.assertAlmostEqual(cl.cmds[4].f[1], 24.0, places=4)
            self.assertEqual(cl.cmds[5].type, CMD_JUMP)
            self.assertEqual(cl.cmds[5].car_idx, -2)
            self.assertEqual(cl.cmds[6].type, CMD_LOG)
            self.assertEqual(cl.cmds[6].text, b"Hello DiRT 3")

            # Continuous overrides, flyhack vel override, global gravity & Overlay
            Cars.gravity = 0.2
            Car.noclip = True
            Car.fly(Vec3(1.0, 2.0, 3.0), Vec3(0.0, 1.5, 0.0), noclip=True)
            Game.fov = 105.0
            Overlay.text(10, 20, "HI", Color.CYAN, scale=2.0)
            Overlay.bar(10, 40, 100, 10, 0.5, Color.GREEN)
            pulse_frame(6)
            Game.tick()

            self.assertEqual(cl.has_gravity, 1)
            self.assertEqual(cl.gravity_all, 1)
            self.assertAlmostEqual(cl.gravity, 0.2, places=4)
            self.assertEqual(cl.has_noclip, 1)
            self.assertEqual(cl.noclip, 1)
            self.assertEqual(cl.has_vel_override, 1)
            self.assertEqual(cl.vel_noclip_step, 1)
            self.assertAlmostEqual(cl.vel_override[1], 2.0, places=4)
            self.assertEqual(cl.has_ang_vel_override, 1)
            self.assertAlmostEqual(cl.ang_vel_override[1], 1.5, places=4)
            self.assertEqual(cl.has_fov, 1)
            self.assertAlmostEqual(cl.fov_deg, 105.0, places=4)
            self.assertGreaterEqual(cl.overlay_count, 5)
            self.assertEqual(cl.overlay_seq % 2, 0)

            slot_idx = get_client()._slot_idx
            get_client().disconnect()
            self.assertEqual(host.clients[slot_idx].active, 0)
            self.assertEqual(host.clients[slot_idx].has_gravity, 0)
            self.assertEqual(host.clients[slot_idx].has_vel_override, 0)
            self.assertEqual(host.clients[slot_idx].has_fov, 0)
        finally:
            get_client().disconnect()
            for h in (h_evt0, h_evt1, h_mtx):
                if h:
                    _k32.CloseHandle(h)
            _k32.UnmapViewOfFile(view)
            _k32.CloseHandle(h_map)


if __name__ == "__main__":
    unittest.main()
