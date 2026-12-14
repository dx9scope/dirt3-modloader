"""3D Vector math and ARGB color utilities for d3ml."""

from __future__ import annotations

import math
from typing import Callable, Iterator


class Vec3:
    """Lightweight 3D vector (+Y is UP in DiRT 3 world space)."""

    __slots__ = ("x", "y", "z")

    def __init__(self, x: float = 0.0, y: float = 0.0, z: float = 0.0) -> None:
        self.x = float(x)
        self.y = float(y)
        self.z = float(z)

    def __repr__(self) -> str:
        return f"Vec3({self.x:.3f}, {self.y:.3f}, {self.z:.3f})"

    def __iter__(self) -> Iterator[float]:
        yield self.x
        yield self.y
        yield self.z

    def __len__(self) -> int:
        return 3

    def __getitem__(self, idx: int) -> float:
        if idx == 0:
            return self.x
        if idx == 1:
            return self.y
        if idx == 2:
            return self.z
        raise IndexError(idx)

    def __eq__(self, other: object) -> bool:
        if not isinstance(other, Vec3):
            return False
        return self.x == other.x and self.y == other.y and self.z == other.z

    def __neg__(self) -> Vec3:
        return Vec3(-self.x, -self.y, -self.z)

    def __pos__(self) -> Vec3:
        return Vec3(self.x, self.y, self.z)

    def __add__(self, other: Vec3 | tuple[float, float, float]) -> Vec3:
        if isinstance(other, Vec3):
            return Vec3(self.x + other.x, self.y + other.y, self.z + other.z)
        return Vec3(self.x + other[0], self.y + other[1], self.z + other[2])

    def __radd__(self, other: Vec3 | tuple[float, float, float]) -> Vec3:
        return self.__add__(other)

    def __sub__(self, other: Vec3 | tuple[float, float, float]) -> Vec3:
        if isinstance(other, Vec3):
            return Vec3(self.x - other.x, self.y - other.y, self.z - other.z)
        return Vec3(self.x - other[0], self.y - other[1], self.z - other[2])

    def __rsub__(self, other: Vec3 | tuple[float, float, float]) -> Vec3:
        return Vec3(other[0] - self.x, other[1] - self.y, other[2] - self.z)

    def __mul__(self, other: float | Vec3) -> Vec3:
        if isinstance(other, Vec3):
            return Vec3(self.x * other.x, self.y * other.y, self.z * other.z)
        s = float(other)
        return Vec3(self.x * s, self.y * s, self.z * s)

    def __rmul__(self, other: float) -> Vec3:
        return self.__mul__(other)

    def __truediv__(self, other: float | Vec3) -> Vec3:
        if isinstance(other, Vec3):
            return Vec3(self.x / other.x, self.y / other.y, self.z / other.z)
        s = float(other)
        return Vec3(self.x / s, self.y / s, self.z / s)

    @property
    def length(self) -> float:
        return math.sqrt(self.x * self.x + self.y * self.y + self.z * self.z)

    def len(self) -> float:
        return self.length

    def length_sq(self) -> float:
        return self.x * self.x + self.y * self.y + self.z * self.z

    def normalized(self, fallback: Vec3 | None = None) -> Vec3:
        l = self.length
        if l < 1e-6 or not math.isfinite(l):
            return fallback if fallback is not None else Vec3(0.0, 0.0, 1.0)
        return Vec3(self.x / l, self.y / l, self.z / l)

    def dot(self, other: Vec3) -> float:
        return self.x * other.x + self.y * other.y + self.z * other.z

    def cross(self, other: Vec3) -> Vec3:
        return Vec3(
            self.y * other.z - self.z * other.y,
            self.z * other.x - self.x * other.z,
            self.x * other.y - self.y * other.x,
        )

    def dist(self, other: Vec3) -> float:
        return (self - other).length

    def distance_to(self, other: Vec3) -> float:
        return (self - other).length

    def lerp(self, other: Vec3, t: float) -> Vec3:
        t = float(t)
        return Vec3(
            self.x + (other.x - self.x) * t,
            self.y + (other.y - self.y) * t,
            self.z + (other.z - self.z) * t,
        )

    def flat(self) -> Vec3:
        """Horizontal XZ projection (y = 0)."""
        return Vec3(self.x, 0.0, self.z)

    def with_x(self, x: float) -> Vec3:
        return Vec3(x, self.y, self.z)

    def with_y(self, y: float) -> Vec3:
        return Vec3(self.x, y, self.z)

    def with_z(self, z: float) -> Vec3:
        return Vec3(self.x, self.y, z)

    def to_tuple(self) -> tuple[float, float, float]:
        return (self.x, self.y, self.z)


Vec3.ZERO = Vec3(0.0, 0.0, 0.0)
Vec3.UP = Vec3(0.0, 1.0, 0.0)
Vec3.DOWN = Vec3(0.0, -1.0, 0.0)
Vec3.FORWARD = Vec3(0.0, 0.0, 1.0)
Vec3.RIGHT = Vec3(1.0, 0.0, 0.0)


class _BoundVec3(Vec3):
    """Vec3 returned by Car.pos / Car.vel / Car.ang_vel that supports `Car.vel.y += 10`."""

    __slots__ = ("_on_set",)

    def __init__(self, x: float, y: float, z: float, on_set: Callable[[int, float], None]) -> None:
        object.__setattr__(self, "_on_set", None)
        super().__init__(x, y, z)
        object.__setattr__(self, "_on_set", on_set)

    def __setattr__(self, name: str, value: float) -> None:
        idx = {"x": 0, "y": 1, "z": 2}.get(name)
        if idx is None:
            super().__setattr__(name, value)
            return
        val = float(value)
        super().__setattr__(name, val)
        cb = object.__getattribute__(self, "_on_set")
        if cb is not None:
            cb(idx, val)


class Color:
    """0xAARRGGBB color constants and constructors for Overlay drawing."""

    WHITE = 0xFFFFFFFF
    BLACK = 0xFF000000
    RED = 0xFFFF3838
    GREEN = 0xFF32E875
    BLUE = 0xFF3A8DFF
    CYAN = 0xFF00D4FF
    YELLOW = 0xFFFFD83A
    ORANGE = 0xFFFF8C2B
    MAGENTA = 0xFFE84DFF
    GRAY = 0xFF8C9BAE
    DARK_BG = 0xBE0A0E14
    TRANSPARENT = 0x00000000

    @staticmethod
    def rgba(r: int, g: int, b: int, a: int = 255) -> int:
        return (
            ((int(a) & 0xFF) << 24)
            | ((int(r) & 0xFF) << 16)
            | ((int(g) & 0xFF) << 8)
            | (int(b) & 0xFF)
        )

    @staticmethod
    def rgb(r: int, g: int, b: int, a: int = 255) -> int:
        return Color.rgba(r, g, b, a)

    @staticmethod
    def hex(code: str, a: int = 255) -> int:
        s = code.lstrip("#")
        if len(s) == 6:
            return ((int(a) & 0xFF) << 24) | int(s, 16)
        if len(s) == 8:
            return int(s, 16)
        raise ValueError(f"Invalid hex color: {code!r}")
