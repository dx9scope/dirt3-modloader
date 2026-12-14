"""Win32 shared-memory IPC client for DiRT 3 Modloader ScriptBridge."""

from __future__ import annotations

import atexit
import ctypes
from ctypes import wintypes
import os
import time

SHM_NAME = "Local\\D3ML_ScriptBridge_v1"
FRAME_EVENT0_NAME = "Local\\D3ML_FrameEvent0_v1"
FRAME_EVENT1_NAME = "Local\\D3ML_FrameEvent1_v1"
PHYSICS_EVENT_NAME = "Local\\D3ML_PhysicsEvent_v1"
SLOT_MUTEX_NAME = "Local\\D3ML_SlotMutex_v1"

MAGIC = 0x4C4D3344
VERSION = 1
MAX_CARS = 16
MAX_CLIENTS = 16
MAX_COMMANDS = 64
MAX_OVERLAY_CMDS = 128

CMD_NONE = 0
CMD_JUMP = 1
CMD_ADD_VEL = 2
CMD_SET_VEL = 3
CMD_ADD_ANG_VEL = 4
CMD_SET_ANG_VEL = 5
CMD_ADD_POS = 6
CMD_SET_POS = 7
CMD_BOOST_FWD = 8
CMD_SET_MASS = 9
CMD_LEVEL_HORIZON = 10
CMD_CAMERA_SNAP = 11
CMD_LOG = 12

OV_NONE = 0
OV_RECT = 1
OV_RECT_H = 2
OV_RECT_V = 3
OV_FRAME = 4
OV_TEXT = 5


class CarState(ctypes.Structure):
    _fields_ = [
        ("valid", ctypes.c_uint32),
        ("is_player", ctypes.c_uint32),
        ("ptr_raw", ctypes.c_uint64),
        ("pos", ctypes.c_float * 3),
        ("speed_mps", ctypes.c_float),
        ("vel", ctypes.c_float * 3),
        ("mass", ctypes.c_float),
        ("ang_vel", ctypes.c_float * 3),
        ("distance", ctypes.c_float),
        ("forward", ctypes.c_float * 3),
        ("rpm", ctypes.c_float),
        ("right", ctypes.c_float * 3),
        ("max_rpm", ctypes.c_float),
        ("up", ctypes.c_float * 3),
        ("throttle", ctypes.c_float),
        ("accel", ctypes.c_float * 3),
        ("brake", ctypes.c_float),
        ("steer", ctypes.c_float),
        ("clutch", ctypes.c_float),
        ("gear", ctypes.c_int32),
        ("collision_state", ctypes.c_uint32),
        ("wheel_spin", ctypes.c_uint8),
        ("suspension_lock", ctypes.c_uint8),
        ("tire_compound", ctypes.c_int8),
        ("race_status", ctypes.c_int8),
        ("model", ctypes.c_char * 16),
        ("name", ctypes.c_char * 64),
        ("boost_multiplier", ctypes.c_float),
        ("wheel_count", ctypes.c_int32),
        ("pad0", ctypes.c_uint32),
    ]


class Command(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_uint32),
        ("car_idx", ctypes.c_int32),
        ("flags", ctypes.c_uint32),
        ("f", ctypes.c_float * 4),
        ("text", ctypes.c_char * 52),
    ]


class OverlayCmd(ctypes.Structure):
    _fields_ = [
        ("type", ctypes.c_uint32),
        ("c0", ctypes.c_uint32),
        ("c1", ctypes.c_uint32),
        ("x", ctypes.c_float),
        ("y", ctypes.c_float),
        ("w", ctypes.c_float),
        ("h", ctypes.c_float),
        ("extra", ctypes.c_float),
        ("text", ctypes.c_char * 48),
    ]


class ClientSlot(ctypes.Structure):
    _fields_ = [
        ("active", ctypes.c_uint32),
        ("pid", ctypes.c_uint32),
        ("heartbeat_ms", ctypes.c_uint64),
        ("has_gravity", ctypes.c_uint8),
        ("has_noclip", ctypes.c_uint8),
        ("noclip", ctypes.c_uint8),
        ("has_freeze", ctypes.c_uint8),
        ("freeze", ctypes.c_uint8),
        ("has_fov", ctypes.c_uint8),
        ("has_lock_camera", ctypes.c_uint8),
        ("lock_camera", ctypes.c_uint8),
        ("has_throttle", ctypes.c_uint8),
        ("has_brake", ctypes.c_uint8),
        ("has_steer", ctypes.c_uint8),
        ("has_clutch", ctypes.c_uint8),
        ("has_accel", ctypes.c_uint8),
        ("has_vel_override", ctypes.c_uint8),
        ("has_ang_vel_override", ctypes.c_uint8),
        ("vel_noclip_step", ctypes.c_uint8),
        ("gravity_all", ctypes.c_uint8),
        ("pad_ov", ctypes.c_uint8 * 3),
        ("gravity", ctypes.c_float),
        ("fov_deg", ctypes.c_float),
        ("throttle", ctypes.c_float),
        ("brake", ctypes.c_float),
        ("steer", ctypes.c_float),
        ("clutch", ctypes.c_float),
        ("accel", ctypes.c_float * 3),
        ("vel_override", ctypes.c_float * 3),
        ("ang_vel_override", ctypes.c_float * 3),
        ("cmd_write", ctypes.c_uint32),
        ("cmd_read", ctypes.c_uint32),
        ("cmds", Command * MAX_COMMANDS),
        ("overlay_seq", ctypes.c_uint32),
        ("overlay_count", ctypes.c_uint32),
        ("overlay_cmds", OverlayCmd * MAX_OVERLAY_CMDS),
    ]


class SharedMemory(ctypes.Structure):
    _fields_ = [
        ("magic", ctypes.c_uint32),
        ("version", ctypes.c_uint32),
        ("struct_size", ctypes.c_uint32),
        ("game_pid", ctypes.c_uint32),
        ("frame_seq", ctypes.c_uint64),
        ("physics_seq", ctypes.c_uint64),
        ("game_uptime_ms", ctypes.c_uint64),
        ("frame_dt", ctypes.c_float),
        ("physics_dt", ctypes.c_float),
        ("screen_w", ctypes.c_float),
        ("screen_h", ctypes.c_float),
        ("window_focused", ctypes.c_uint8),
        ("in_race", ctypes.c_uint8),
        ("pad_hdr", ctypes.c_uint8 * 2),
        ("car_count", ctypes.c_uint32),
        ("keys_down", ctypes.c_uint8 * 256),
        ("pad_connected", ctypes.c_uint8),
        ("pad_lt", ctypes.c_uint8),
        ("pad_rt", ctypes.c_uint8),
        ("pad_in0", ctypes.c_uint8),
        ("pad_buttons", ctypes.c_uint16),
        ("pad_lx", ctypes.c_int16),
        ("pad_ly", ctypes.c_int16),
        ("pad_rx", ctypes.c_int16),
        ("pad_ry", ctypes.c_int16),
        ("pad_in1", ctypes.c_uint16),
        ("pad_reserved", ctypes.c_uint32 * 4),
        ("telemetry_seq", ctypes.c_uint32),
        ("pad_tel", ctypes.c_uint32),
        ("cars", CarState * MAX_CARS),
        ("clients", ClientSlot * MAX_CLIENTS),
    ]


# Win32 Kernel32 bindings
_k32 = ctypes.WinDLL("kernel32", use_last_error=True)

_FILE_MAP_ALL_ACCESS = 0x000F001F
_SYNCHRONIZE = 0x00100000
_PROCESS_QUERY_LIMITED_INFORMATION = 0x1000
_STILL_ACTIVE = 259
_WAIT_OBJECT_0 = 0
_WAIT_ABANDONED = 0x80

_k32.OpenFileMappingW.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR]
_k32.OpenFileMappingW.restype = wintypes.HANDLE

_k32.MapViewOfFile.argtypes = [wintypes.HANDLE, wintypes.DWORD, wintypes.DWORD, wintypes.DWORD, ctypes.c_size_t]
_k32.MapViewOfFile.restype = ctypes.c_void_p

_k32.UnmapViewOfFile.argtypes = [ctypes.c_void_p]
_k32.UnmapViewOfFile.restype = wintypes.BOOL

_k32.OpenEventW.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR]
_k32.OpenEventW.restype = wintypes.HANDLE

_k32.OpenMutexW.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.LPCWSTR]
_k32.OpenMutexW.restype = wintypes.HANDLE

_k32.ReleaseMutex.argtypes = [wintypes.HANDLE]
_k32.ReleaseMutex.restype = wintypes.BOOL

_k32.WaitForSingleObject.argtypes = [wintypes.HANDLE, wintypes.DWORD]
_k32.WaitForSingleObject.restype = wintypes.DWORD

_k32.OpenProcess.argtypes = [wintypes.DWORD, wintypes.BOOL, wintypes.DWORD]
_k32.OpenProcess.restype = wintypes.HANDLE

_k32.GetExitCodeProcess.argtypes = [wintypes.HANDLE, ctypes.POINTER(wintypes.DWORD)]
_k32.GetExitCodeProcess.restype = wintypes.BOOL

_k32.CloseHandle.argtypes = [wintypes.HANDLE]
_k32.CloseHandle.restype = wintypes.BOOL


def _is_pid_alive(pid: int) -> bool:
    if pid <= 0:
        return False
    h = _k32.OpenProcess(_PROCESS_QUERY_LIMITED_INFORMATION, False, pid)
    if not h:
        # Access denied means process exists with higher privilege
        return ctypes.get_last_error() == 5
    try:
        code = wintypes.DWORD(0)
        ok = _k32.GetExitCodeProcess(h, ctypes.byref(code))
        return bool(ok and code.value == _STILL_ACTIVE)
    finally:
        _k32.CloseHandle(h)


class BridgeClient:
    """Manages connection, client slot, telemetry reads, and commands over shared memory."""

    def __init__(self) -> None:
        self._h_map: int | None = None
        self._view_ptr: int | None = None
        self._shm: SharedMemory | None = None
        self._h_frame_evts: list[int | None] = [None, None]
        self._h_phys_evt: int | None = None
        self._h_mutex: int | None = None
        self._slot_idx: int = -1
        self._pid: int = os.getpid()
        self._last_pid_check: float = 0.0
        self._last_wait_seq: int = -1
        self._cached_cars: list[CarState] = [CarState() for _ in range(MAX_CARS)]
        self._cached_car_count: int = 0
        self._last_tel_frame: int = -1
        atexit.register(self.disconnect)

    @property
    def connected(self) -> bool:
        return self._shm is not None and self._slot_idx >= 0

    def ensure_connected(self) -> bool:
        if self._shm is not None:
            now = time.monotonic()
            if (now - self._last_pid_check) >= 0.25:
                self._last_pid_check = now
                if not _is_pid_alive(int(self._shm.game_pid)):
                    self.disconnect()
                    return False
            return True

        h_map = _k32.OpenFileMappingW(_FILE_MAP_ALL_ACCESS, False, SHM_NAME)
        if not h_map:
            return False

        view = _k32.MapViewOfFile(h_map, _FILE_MAP_ALL_ACCESS, 0, 0, ctypes.sizeof(SharedMemory))
        if not view:
            _k32.CloseHandle(h_map)
            return False

        shm = SharedMemory.from_address(view)
        if (
            shm.magic != MAGIC
            or shm.version != VERSION
            or shm.struct_size != ctypes.sizeof(SharedMemory)
            or not _is_pid_alive(int(shm.game_pid))
        ):
            _k32.UnmapViewOfFile(view)
            _k32.CloseHandle(h_map)
            return False

        h_frame0 = _k32.OpenEventW(_SYNCHRONIZE, False, FRAME_EVENT0_NAME)
        h_frame1 = _k32.OpenEventW(_SYNCHRONIZE, False, FRAME_EVENT1_NAME)
        h_phys = _k32.OpenEventW(_SYNCHRONIZE, False, PHYSICS_EVENT_NAME)
        h_mutex = _k32.OpenMutexW(_SYNCHRONIZE, False, SLOT_MUTEX_NAME)

        slot_idx = self._claim_slot(shm, h_mutex)
        if slot_idx < 0:
            for h in (h_frame0, h_frame1, h_phys, h_mutex):
                if h:
                    _k32.CloseHandle(h)
            _k32.UnmapViewOfFile(view)
            _k32.CloseHandle(h_map)
            return False

        self._h_map = h_map
        self._view_ptr = view
        self._shm = shm
        self._h_frame_evts = [h_frame0 or None, h_frame1 or None]
        self._h_phys_evt = h_phys or None
        self._h_mutex = h_mutex or None
        self._slot_idx = slot_idx
        self._last_pid_check = time.monotonic()
        self._last_wait_seq = int(shm.frame_seq)
        self._last_tel_frame = -1
        return True

    def _claim_slot(self, shm: SharedMemory, h_mutex: int | None) -> int:
        if h_mutex:
            res = _k32.WaitForSingleObject(h_mutex, 50)
            if res not in (_WAIT_OBJECT_0, _WAIT_ABANDONED):
                return -1
        try:
            for idx in range(MAX_CLIENTS):
                cl = shm.clients[idx]
                if not cl.active or not _is_pid_alive(int(cl.pid)):
                    ctypes.memset(ctypes.byref(cl), 0, ctypes.sizeof(ClientSlot))
                    cl.pid = self._pid
                    cl.heartbeat_ms = int(time.monotonic() * 1000)
                    cl.active = 1
                    return idx
            return -1
        finally:
            if h_mutex:
                _k32.ReleaseMutex(h_mutex)

    def disconnect(self) -> None:
        if self._shm is not None and 0 <= self._slot_idx < MAX_CLIENTS:
            try:
                cl = self._shm.clients[self._slot_idx]
                if cl.pid == self._pid:
                    cl.active = 0
                    cl.has_gravity = 0
                    cl.has_noclip = 0
                    cl.has_freeze = 0
                    cl.has_fov = 0
                    cl.has_lock_camera = 0
                    cl.has_throttle = 0
                    cl.has_brake = 0
                    cl.has_steer = 0
                    cl.has_clutch = 0
                    cl.has_accel = 0
                    cl.has_vel_override = 0
                    cl.has_ang_vel_override = 0
                    cl.vel_noclip_step = 0
                    cl.gravity_all = 0
                    cl.overlay_count = 0
                    cl.overlay_seq += 2
            except Exception:
                pass

        self._slot_idx = -1
        self._shm = None
        if self._view_ptr:
            _k32.UnmapViewOfFile(self._view_ptr)
            self._view_ptr = None
        if self._h_map:
            _k32.CloseHandle(self._h_map)
            self._h_map = None
        for idx in (0, 1):
            if self._h_frame_evts[idx]:
                _k32.CloseHandle(self._h_frame_evts[idx])
                self._h_frame_evts[idx] = None
        for attr in ("_h_phys_evt", "_h_mutex"):
            h = getattr(self, attr)
            if h:
                _k32.CloseHandle(h)
                setattr(self, attr, None)

    @property
    def shm(self) -> SharedMemory | None:
        return self._shm if self.ensure_connected() else None

    @property
    def slot(self) -> ClientSlot | None:
        shm = self.shm
        if shm is None or self._slot_idx < 0:
            return None
        return shm.clients[self._slot_idx]

    def touch_heartbeat(self) -> None:
        cl = self.slot
        if cl is not None:
            cl.heartbeat_ms = int(time.monotonic() * 1000)

    def send_command(
        self,
        cmd_type: int,
        car_idx: int = -1,
        flags: int = 0,
        f0: float = 0.0,
        f1: float = 0.0,
        f2: float = 0.0,
        f3: float = 0.0,
        text: str = "",
    ) -> bool:
        cl = self.slot
        if cl is None:
            return False
        w = int(cl.cmd_write)
        r = int(cl.cmd_read)
        if ((w - r) & 0xFFFFFFFF) >= MAX_COMMANDS:
            return False

        slot_cmd = cl.cmds[w % MAX_COMMANDS]
        slot_cmd.type = cmd_type
        slot_cmd.car_idx = car_idx
        slot_cmd.flags = flags
        slot_cmd.f[0] = float(f0)
        slot_cmd.f[1] = float(f1)
        slot_cmd.f[2] = float(f2)
        slot_cmd.f[3] = float(f3)
        if text:
            encoded = text.encode("utf-8", errors="replace")[:51]
            slot_cmd.text = encoded
        else:
            slot_cmd.text = b""

        cl.cmd_write = (w + 1) & 0xFFFFFFFF
        return True

    def flush_overlay(self, cmds: list[OverlayCmd]) -> None:
        cl = self.slot
        if cl is None:
            return
        cnt = min(len(cmds), MAX_OVERLAY_CMDS)
        seq = int(cl.overlay_seq)
        if (seq & 1) == 0:
            seq += 1
        cl.overlay_seq = seq
        cl.overlay_count = cnt
        for i in range(cnt):
            cl.overlay_cmds[i] = cmds[i]
        cl.overlay_seq = (seq + 1) & 0xFFFFFFFF

    def read_cars(self) -> tuple[int, list[CarState]]:
        shm = self.shm
        if shm is None:
            return 0, self._cached_cars

        cur_frame = int(shm.frame_seq)
        if cur_frame == self._last_tel_frame:
            return self._cached_car_count, self._cached_cars

        for _ in range(4):
            s1 = int(shm.telemetry_seq)
            if s1 & 1:
                continue
            count = min(int(shm.car_count), MAX_CARS)
            buf = (CarState * MAX_CARS)()
            ctypes.memmove(buf, ctypes.byref(shm.cars), ctypes.sizeof(buf))
            s2 = int(shm.telemetry_seq)
            if s1 == s2:
                for i in range(MAX_CARS):
                    self._cached_cars[i] = buf[i]
                self._cached_car_count = count
                self._last_tel_frame = cur_frame
                return count, self._cached_cars

        return self._cached_car_count, self._cached_cars

    def get_car(self, car_idx: int) -> CarState | None:
        count, cars = self.read_cars()
        idx = 0 if car_idx < 0 else car_idx
        if idx >= count or idx >= MAX_CARS:
            return None
        st = cars[idx]
        return st if st.valid else None

    def wait_tick(self, wait_physics: bool = False, timeout_ms: int = 20) -> bool:
        if not self.ensure_connected():
            time.sleep(0.016)
            return False
        self.touch_heartbeat()
        shm = self._shm
        if shm is None:
            return False

        if wait_physics and self._h_phys_evt:
            _k32.WaitForSingleObject(self._h_phys_evt, timeout_ms)
            self._last_wait_seq = int(shm.frame_seq)
            return True

        cur = int(shm.frame_seq)
        if cur == self._last_wait_seq:
            evt = self._h_frame_evts[(cur + 1) & 1]
            if evt:
                _k32.WaitForSingleObject(evt, timeout_ms)
            else:
                time.sleep(0.016)
        self._last_wait_seq = int(shm.frame_seq)
        return True


_client = BridgeClient()


def get_client() -> BridgeClient:
    return _client
