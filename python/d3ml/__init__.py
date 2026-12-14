"""Lightweight Python scripting library for DiRT 3 Modloader."""

from .car import Car, CarHandle, Cars
from .game import Camera, Game, Overlay
from .keys import Key, Pad
from .math3d import Color, Vec3

__version__ = "1.0.0"

__all__ = [
    "Game",
    "Camera",
    "Overlay",
    "Car",
    "Cars",
    "CarHandle",
    "Vec3",
    "Color",
    "Key",
    "Pad",
]
