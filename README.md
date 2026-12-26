# !! AI DISCLOSURE !!
this project is **entirely vibecoded** using antigravity (gemini 3.8 flash, 4 neon/hydrogen) and wasn't really thoroughly tested, so, expect bugs and other stuff 🙏


# DiRT 3 Modloader

A lightweight modloader and plugin framework for **DiRT 3 Complete Edition** (Steam, 32-bit x86).

## Features

- **Drop-in `dinput8.dll` proxy** — Loads automatically at game startup, handles Steam DRM unpacking, and logs errors cleanly.
- **Virtual File System (VFS)** — Replace textures, models, tracks, and configs by placing loose files in `mods/<ModName>/...` without repacking `.nefs` archives.
- **Dynamic Database Injector** — Edit vehicle specs, add custom stages, and inject localized strings via `mods/<ModName>/database.ini`.
- **Vehicle & Class Unlocks** — Unlocks DLC/bonus vehicles and lifts multiplayer/Outbreak class restrictions (ACAT).
- **Plugins & C# Mods (`D3ML`)** — Loads `.dll` / `.asi` plugins from `mods/` and hosts `ModSystem` C# mods via reflection with live hot-reload (`script_bridge.dll` + `D3ML.Host`).

## Installation

1. Copy `dinput8.dll` into your DiRT 3 game folder (next to `dirt3_game.exe`).
2. Create a `mods/` folder in the same directory and place plugins (`*.dll` / `*.ini`) inside it.
3. For file-replacement mods or database tweaks, put them in subfolders like `mods/MyMod/cars/...` or `mods/MyMod/database.ini`.
4. *(Optional)* Create an empty `disable_console.txt` next to `dirt3_game.exe` to hide the debug console window.

## Building from Source

Requires **Visual Studio 2022** (C++ x86 build tools) and **[xmake](https://xmake.io/)**.  
Update `steam_game_dir` in [xmake.lua](xmake.lua) if you want `xmake` to auto-deploy builds to your Steam folder.

```powershell
cd modloader
xmake f -p windows -a x86 -m release
xmake
```

Compiled binaries are placed in `modloader/build/windows/x86/release/`.

## Technical Docs

- [C# ModSystem SDK (`D3ML`)](dotnet/README.md)
- Engine reversing notes: [Init & Main Loop](REVERSING_NOTES_INIT_MAINLOOP.md), [Physics & Vehicles](REVERSING_NOTES_PHYSICS_VEHICLES.md), [VFS & NeFS](REVERSING_NOTES_VFS_NEFS.md), [Gameplay & Modloader](REVERSING_NOTES_GAMEPLAY_MODLOADER.md)
