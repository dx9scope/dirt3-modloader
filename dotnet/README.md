# D3ML — C# ModSystem SDK for DiRT 3

Write DiRT 3 mods as clean C# classes inheriting from `ModSystem` inside `D3ML.sln` (or drop loose `.cs` `ModSystem` files into `mods/dotnet/src/`).  
`D3ML.Host` discovers all non-abstract `ModSystem` subclasses via reflection, creates one instance of each, and invokes `OnLoad()`, `Update(float deltaTime)`, `OnRaceStart()`, `OnRaceEnd()`, and `OnUnload()` — with live hot-reload whenever `D3ML.Mods.dll` is rebuilt.

## Solution & Game Layout

- **`D3ML`** — Core SDK (`ModSystem`, `Game`, `Camera`, `Overlay`, `Car`, `Cars`, `Key`, `Pad`, `Vec3`, `Color`).
- **`D3ML.Host`** — Reflection host that compiles `.cs` files from `<DiRT 3>/mods/dotnet/src/` (and loads any `.dll` assemblies in `<DiRT 3>/mods/dotnet/`), instantiates every `ModSystem`, and hot-reloads on save.
- **`D3ML.Mods`** — Built-in mod source files deployed uncompiled into `<DiRT 3>/mods/dotnet/src/`:
  - [FlyhackMod.cs](D3ML.Mods/FlyhackMod.cs) — 6-DOF flight + noclip (`F3` / `DPad Up`)
  - [FovMod.cs](D3ML.Mods/FovMod.cs) — Smooth chase-camera FOV (`[` / `]`, `Backspace` reset)
  - [GravityMod.cs](D3ML.Mods/GravityMod.cs) — Global gravity presets (`F6`, `PgUp`/`PgDn`, `Home` reset)
  - [NitroMod.cs](D3ML.Mods/NitroMod.cs) — Nitro boost + DX9/DX11 gauge & vignette (`LShift` / `L3`)
  - [TelemetryMod.cs](D3ML.Mods/TelemetryMod.cs) — Real-time DX9/DX11 telemetry HUD (`F9` toggle)
- **`D3ML.Tests`** — Automated ABI, Roslyn compilation, reflection discovery, and mock-bridge verification.

## Writing a Mod

Drop a new `.cs` file into `<DiRT 3>/mods/dotnet/src/` (or edit one inside `D3ML.Mods/` for full IDE IntelliSense):

```csharp
using D3ML;

namespace D3ML.Mods;

public class JumpMod : ModSystem
{
    public override void Update(float deltaTime)
    {
        if (!Game.InRace())
            return;

        if (Key.Pressed(Key.Space))
            Car.Jump(9.5f);
    }
}
```

## Build & Run

```powershell
dotnet build modloader\dotnet\D3ML.sln -c Release
cd modloader && xmake
```

- When DiRT 3 starts, `script_bridge.dll` automatically launches `mods/dotnet/D3ML.Host.exe`.
- Rebuilding `D3ML.Mods` while DiRT 3 is running hot-reloads all mods automatically.
- Run tests:
  ```powershell
  dotnet run --project modloader\dotnet\D3ML.Tests -c Release
  ```
