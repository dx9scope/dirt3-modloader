"""Keyboard (Key) and XInput gamepad (Pad) helpers for d3ml."""

from __future__ import annotations

from ._ipc import get_client


def _resolve_vk(key: int | str) -> int:
    if isinstance(key, int):
        return key
    name = key.strip().upper()
    if len(name) == 1 and name.isalnum():
        return ord(name)
    vk = _NAME_TO_VK.get(name)
    if vk is not None:
        return vk
    if name.startswith("F") and name[1:].isdigit():
        num = int(name[1:])
        if 1 <= num <= 24:
            return 0x70 + num - 1
    raise ValueError(f"Unknown key: {key!r}")


_NAME_TO_VK: dict[str, int] = {
    "MOUSE_LEFT": 0x01,
    "LMB": 0x01,
    "MOUSE_RIGHT": 0x02,
    "RMB": 0x02,
    "MOUSE_MIDDLE": 0x04,
    "MMB": 0x04,
    "MOUSE4": 0x05,
    "MOUSE5": 0x06,
    "BACKSPACE": 0x08,
    "BACK": 0x08,
    "TAB": 0x09,
    "ENTER": 0x0D,
    "RETURN": 0x0D,
    "SHIFT": 0x10,
    "CTRL": 0x11,
    "CONTROL": 0x11,
    "ALT": 0x12,
    "PAUSE": 0x13,
    "CAPS": 0x14,
    "CAPSLOCK": 0x14,
    "ESC": 0x1B,
    "ESCAPE": 0x1B,
    "SPACE": 0x20,
    "PAGE_UP": 0x21,
    "PAGEUP": 0x21,
    "PGUP": 0x21,
    "PAGE_DOWN": 0x22,
    "PAGEDOWN": 0x22,
    "PGDN": 0x22,
    "END": 0x23,
    "HOME": 0x24,
    "LEFT": 0x25,
    "UP": 0x26,
    "RIGHT": 0x27,
    "DOWN": 0x28,
    "INSERT": 0x2D,
    "DELETE": 0x2E,
    "DEL": 0x2E,
    "NUM0": 0x60,
    "NUM1": 0x61,
    "NUM2": 0x62,
    "NUM3": 0x63,
    "NUM4": 0x64,
    "NUM5": 0x65,
    "NUM6": 0x66,
    "NUM7": 0x67,
    "NUM8": 0x68,
    "NUM9": 0x69,
    "LSHIFT": 0xA0,
    "RSHIFT": 0xA1,
    "LCTRL": 0xA2,
    "RCTRL": 0xA3,
    "LALT": 0xA4,
    "RALT": 0xA5,
    "PLUS": 0xBB,
    "=": 0xBB,
    "COMMA": 0xBC,
    ",": 0xBC,
    "MINUS": 0xBD,
    "-": 0xBD,
    "PERIOD": 0xBE,
    ".": 0xBE,
    "SLASH": 0xBF,
    "/": 0xBF,
    "TILDE": 0xC0,
    "`": 0xC0,
    "LBRACKET": 0xDB,
    "[": 0xDB,
    "BACKSLASH": 0xDC,
    "RBRACKET": 0xDD,
    "]": 0xDD,
}


class _KeyInput:
    """Keyboard input helper.

    - `Key.pressed(Key.SPACE)` -> True only on the tick the key was just pressed (edge-triggered).
    - `Key.held(Key.LSHIFT)`   -> True every tick while the key is held down.
    - `Key.released(Key.SPACE)`-> True on the tick the key was released.
    """

    require_focus: bool = True

    MOUSE_LEFT = 0x01
    MOUSE_RIGHT = 0x02
    MOUSE_MIDDLE = 0x04
    MOUSE4 = 0x05
    MOUSE5 = 0x06

    BACKSPACE = 0x08
    TAB = 0x09
    ENTER = 0x0D
    SHIFT = 0x10
    CTRL = 0x11
    ALT = 0x12
    CAPS = 0x14
    ESC = 0x1B
    SPACE = 0x20
    PAGE_UP = 0x21
    PAGE_DOWN = 0x22
    END = 0x23
    HOME = 0x24
    LEFT = 0x25
    UP = 0x26
    RIGHT = 0x27
    DOWN = 0x28
    INSERT = 0x2D
    DELETE = 0x2E

    K0, K1, K2, K3, K4, K5, K6, K7, K8, K9 = range(0x30, 0x3A)
    A, B, C, D, E, F, G, H, I, J, K, L, M = range(0x41, 0x4E)
    N, O, P, Q, R, S, T, U, V, W, X, Y, Z = range(0x4E, 0x5B)

    NUM0, NUM1, NUM2, NUM3, NUM4, NUM5, NUM6, NUM7, NUM8, NUM9 = range(0x60, 0x6A)
    F1, F2, F3, F4, F5, F6, F7, F8, F9, F10, F11, F12 = range(0x70, 0x7C)

    LSHIFT = 0xA0
    RSHIFT = 0xA1
    LCTRL = 0xA2
    RCTRL = 0xA3
    LALT = 0xA4
    RALT = 0xA5

    PLUS = 0xBB
    MINUS = 0xBD
    TILDE = 0xC0
    LBRACKET = 0xDB
    RBRACKET = 0xDD

    def __init__(self) -> None:
        self._curr: list[int] = [0] * 256
        self._prev: list[int] = [0] * 256
        self._initialized: bool = False

    def _sync_if_needed(self) -> None:
        if not self._initialized:
            self.advance_tick()
            self._prev = list(self._curr)

    def advance_tick(self) -> None:
        """Called automatically by Game.tick() to snapshot current and previous key states."""
        shm = get_client().shm
        self._prev = self._curr
        if shm is None or (self.require_focus and not shm.window_focused):
            self._curr = [0] * 256
        else:
            self._curr = list(shm.keys_down)
        self._initialized = True

    def held(self, key: int | str) -> bool:
        """True while the key is held down."""
        self._sync_if_needed()
        vk = _resolve_vk(key)
        return 0 <= vk < 256 and bool(self._curr[vk])

    down = held
    is_down = held

    def pressed(self, key: int | str) -> bool:
        """True only on the tick the key transitions from UP to DOWN."""
        self._sync_if_needed()
        vk = _resolve_vk(key)
        return 0 <= vk < 256 and bool(self._curr[vk]) and not bool(self._prev[vk])

    just_pressed = pressed

    def released(self, key: int | str) -> bool:
        """True only on the tick the key transitions from DOWN to UP."""
        self._sync_if_needed()
        vk = _resolve_vk(key)
        return 0 <= vk < 256 and not bool(self._curr[vk]) and bool(self._prev[vk])

    just_released = released


class _PadInput:
    """Xbox / XInput gamepad input helper."""

    require_focus: bool = True

    DPAD_UP = 0x0001
    DPAD_DOWN = 0x0002
    DPAD_LEFT = 0x0004
    DPAD_RIGHT = 0x0008
    START = 0x0010
    BACK = 0x0020
    L3 = 0x0040
    R3 = 0x0080
    LB = 0x0100
    RB = 0x0200
    A = 0x1000
    B = 0x2000
    X = 0x4000
    Y = 0x8000

    def __init__(self) -> None:
        self._curr_buttons: int = 0
        self._prev_buttons: int = 0
        self._initialized: bool = False

    def _sync_if_needed(self) -> None:
        if not self._initialized:
            self.advance_tick()
            self._prev_buttons = self._curr_buttons

    def advance_tick(self) -> None:
        shm = get_client().shm
        self._prev_buttons = self._curr_buttons
        if shm is None or not shm.pad_connected or (self.require_focus and not shm.window_focused):
            self._curr_buttons = 0
        else:
            self._curr_buttons = int(shm.pad_buttons)
        self._initialized = True

    @property
    def connected(self) -> bool:
        shm = get_client().shm
        return bool(shm is not None and shm.pad_connected)

    def held(self, button_mask: int) -> bool:
        self._sync_if_needed()
        return (self._curr_buttons & button_mask) != 0

    def pressed(self, button_mask: int) -> bool:
        self._sync_if_needed()
        return ((self._curr_buttons & button_mask) != 0) and ((self._prev_buttons & button_mask) == 0)

    def released(self, button_mask: int) -> bool:
        self._sync_if_needed()
        return ((self._curr_buttons & button_mask) == 0) and ((self._prev_buttons & button_mask) != 0)

    @property
    def lt(self) -> float:
        shm = get_client().shm
        return (shm.pad_lt / 255.0) if (shm is not None and shm.pad_connected) else 0.0

    @property
    def rt(self) -> float:
        shm = get_client().shm
        return (shm.pad_rt / 255.0) if (shm is not None and shm.pad_connected) else 0.0

    @staticmethod
    def _stick(raw: int, deadzone: int = 7000) -> float:
        if abs(raw) < deadzone:
            return 0.0
        return max(-1.0, min(1.0, raw / 32767.0))

    @property
    def left_stick(self) -> tuple[float, float]:
        shm = get_client().shm
        if shm is None or not shm.pad_connected:
            return (0.0, 0.0)
        return (self._stick(shm.pad_lx), self._stick(shm.pad_ly))

    @property
    def right_stick(self) -> tuple[float, float]:
        shm = get_client().shm
        if shm is None or not shm.pad_connected:
            return (0.0, 0.0)
        return (self._stick(shm.pad_rx), self._stick(shm.pad_ry))


Key = _KeyInput()
Pad = _PadInput()
