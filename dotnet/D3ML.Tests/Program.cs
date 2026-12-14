using System.Reflection;
using System.Runtime.InteropServices;
using System.Runtime.Loader;
using D3ML;
using D3ML.Host;
using D3ML.Internal;
using D3ML.Mods;

internal static unsafe class Program
{
    private const uint PageReadWrite = 0x04;
    private const uint FileMapAllAccess = 0x000F001F;
    private static readonly IntPtr InvalidHandle = new(-1);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateFileMappingW(IntPtr hFile, IntPtr lpAttributes, uint flProtect, uint dwMaxHigh, uint dwMaxLow, string lpName);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern void* MapViewOfFile(IntPtr hFileMappingObject, uint dwDesiredAccess, uint dwFileOffsetHigh, uint dwFileOffsetLow, nuint dwNumberOfBytesToMap);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool UnmapViewOfFile(void* lpBaseAddress);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateEventW(IntPtr lpEventAttributes, bool bManualReset, bool bInitialState, string lpName);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool SetEvent(IntPtr hEvent);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool ResetEvent(IntPtr hEvent);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr CreateMutexW(IntPtr lpMutexAttributes, bool bInitialOwner, string lpName);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CloseHandle(IntPtr hObject);

    private static string? _roslynDir;

    private static void Assert(bool cond, string msg)
    {
        if (!cond) throw new InvalidOperationException("ASSERTION FAILED: " + msg);
    }

    private static int Main()
    {
        AssemblyLoadContext.Default.Resolving += ResolveRoslyn;
        return RunAllTests();
    }

    private static Assembly? ResolveRoslyn(AssemblyLoadContext ctx, AssemblyName name)
    {
        if (name.Name is not ("Microsoft.CodeAnalysis" or "Microsoft.CodeAnalysis.CSharp"))
            return null;
        _roslynDir ??= Directory.GetDirectories(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "dotnet", "sdk"))
            .OrderByDescending(Path.GetFileName, StringComparer.OrdinalIgnoreCase)
            .Select(d => Path.Combine(d, "Roslyn", "bincore"))
            .FirstOrDefault(d => File.Exists(Path.Combine(d, "Microsoft.CodeAnalysis.CSharp.dll")));
        if (_roslynDir != null)
        {
            string p = Path.Combine(_roslynDir, name.Name + ".dll");
            if (File.Exists(p)) return ctx.LoadFromAssemblyPath(p);
        }
        return null;
    }

    private static int RunAllTests()
    {
        TestAbiSizes();
        TestMathAndColor();
        TestCameraProjection();
        TestViewProjProjection();
        TestSplineParser();
        TestModReflectionAndLifecycle();
        Console.WriteLine("ALL D3ML C# TESTS PASSED!");
        return 0;
    }

    private static void TestSplineParser()
    {
        string sample = @"D:\SteamLibrary\steamapps\common\DiRT 3 Complete Edition\tracks\locations\finland\finland_rally\route_0\progress_track.xml";
        if (!File.Exists(sample))
        {
            Console.WriteLine("[SKIP] TestSplineParser (no local game track)");
            return;
        }
        var pts = new List<PowerupRallycrossMod.SplinePoint>();
        bool ok = PowerupRallycrossMod.ParseProgressTrackBxml(File.ReadAllBytes(sample), pts, out float total, out float startD, out float finD);
        Assert(ok, "ParseProgressTrackBxml returned true");
        Assert(pts.Count > 100, $"Expected > 100 spline pts, got {pts.Count}");
        Assert(total > 1000f && finD > startD, $"total={total}, start={startD}, finish={finD}");
        Console.WriteLine($"[PASS] TestSplineParser (pts={pts.Count}, total={total:0}m)");
    }

    private static void TestAbiSizes()
    {
        Assert(sizeof(D3MLCarState) == 240, $"D3MLCarState={sizeof(D3MLCarState)}");
        Assert(sizeof(D3MLCommand) == 80, $"D3MLCommand={sizeof(D3MLCommand)}");
        Assert(sizeof(D3MLOverlayCmd) == 80, $"D3MLOverlayCmd={sizeof(D3MLOverlayCmd)}");
        Assert(sizeof(D3MLWorldObj) == 40, $"D3MLWorldObj={sizeof(D3MLWorldObj)}");
        Assert(sizeof(D3MLClientSlot) == BridgeConstants.ClientSlotSize && BridgeConstants.ClientSlotSize == 56440,
            $"D3MLClientSlot={sizeof(D3MLClientSlot)}");
        Assert(sizeof(D3MLSharedHeader) == BridgeConstants.HeaderSize && BridgeConstants.HeaderSize == 872,
            $"D3MLSharedHeader={sizeof(D3MLSharedHeader)}");
        Assert(BridgeConstants.CarsOffset == 872, $"CarsOffset={BridgeConstants.CarsOffset}");
        Assert(BridgeConstants.ClientsOffset == 4712, $"ClientsOffset={BridgeConstants.ClientsOffset}");
        Assert(BridgeConstants.TotalShmSize == 907752, $"TotalShmSize={BridgeConstants.TotalShmSize}");
        Console.WriteLine("[PASS] TestAbiSizes");
    }

    private static void TestCameraProjection()
    {
        Vec3 camPos = new(0f, 5f, 0f);
        Vec3 camRight = Vec3.Right;
        Vec3 camUp = Vec3.Up;
        Vec3 camBack = new(0f, 0f, -1f); // forward is +Z
        float fov = 90f * MathF.PI / 180f;

        Assert(Camera.ProjectPoint(new Vec3(0f, 5f, 20f), camPos, camRight, camUp, camBack, fov, 1280f, 720f,
            out float sx, out float sy, out float depth), "Point in front projects");
        Assert(MathF.Abs(sx - 640f) < 0.1f && MathF.Abs(sy - 360f) < 0.1f, $"Center screen ({sx}, {sy})");
        Assert(MathF.Abs(depth - 20f) < 0.1f, $"Depth={depth}");

        Assert(Camera.ProjectPoint(new Vec3(5f, 8f, 20f), camPos, camRight, camUp, camBack, fov, 1280f, 720f,
            out float sx2, out float sy2, out _), "Off-center projects");
        Assert(sx2 > 640f && sy2 < 360f, $"Right+Up maps to (+X, -Y) screen ({sx2}, {sy2})");

        Assert(!Camera.ProjectPoint(new Vec3(0f, 5f, -10f), camPos, camRight, camUp, camBack, fov, 1280f, 720f,
            out _, out _, out _), "Behind camera culled");
        Console.WriteLine("[PASS] TestCameraProjection");
    }

    private static void TestViewProjProjection()
    {
        // Row-major M_view * M_proj for camera at (0,5,0) looking along +Z (view -Z)
        float aspect = 1280f / 720f;
        float[] mView =
        {
            1f, 0f,  0f, 0f,
            0f, 1f,  0f, 0f,
            0f, 0f, -1f, 0f,
            0f, -5f, 0f, 1f
        };
        float[] mProj =
        {
            1f / aspect, 0f,  0f,      0f,
            0f,          1f,  0f,      0f,
            0f,          0f, -1.0004f,-1f,
            0f,          0f, -0.4f,    0f
        };
        float[] vp = new float[16];
        for (int r = 0; r < 4; r++)
            for (int c = 0; c < 4; c++)
                for (int k = 0; k < 4; k++)
                    vp[r * 4 + c] += mView[r * 4 + k] * mProj[k * 4 + c];

        Assert(Camera.ProjectWithViewProj(new Vec3(0f, 5f, 20f), vp, 1280f, 720f,
            out float sx, out float sy, out float depth), "VP center projects");
        Assert(MathF.Abs(sx - 640f) < 0.1f && MathF.Abs(sy - 360f) < 0.1f, $"VP center ({sx}, {sy})");
        Assert(MathF.Abs(depth - 20f) < 0.1f, $"VP depth={depth}");

        Assert(Camera.ProjectWithViewProj(new Vec3(5f, 8f, 20f), vp, 1280f, 720f,
            out float sx2, out float sy2, out _), "VP off-center projects");
        Assert(sx2 > 640f && sy2 < 360f, $"VP right+up maps to (+X,-Y) ({sx2}, {sy2})");

        Assert(!Camera.ProjectWithViewProj(new Vec3(0f, 5f, -10f), vp, 1280f, 720f,
            out _, out _, out _), "VP behind camera culled");
        Console.WriteLine("[PASS] TestViewProjProjection");
    }

    private static void TestMathAndColor()
    {
        var a = new Vec3(1, 2, 3);
        var b = new Vec3(4, 5, 6);
        Assert(a + b == new Vec3(5, 7, 9), "Vec3 +");
        Assert(Math.Abs(a.Dot(b) - 32f) < 1e-4f, "Vec3 Dot");
        Assert(Vec3.Right.Cross(Vec3.Up) == Vec3.Forward, "Vec3 Cross");
        Assert(Color.Rgba(0x11, 0x22, 0x33, 0x44) == 0x44112233, "Color.Rgba");
        Assert(Color.Hex("#FF8000", 0xAA) == 0xAAFF8000, "Color.Hex");
        Console.WriteLine("[PASS] TestMathAndColor");
    }

    private static void TestModReflectionAndLifecycle()
    {
        SharedBridge.Instance.Disconnect();
        Assert(!Game.IsRunning(), "Not running initially");

        // Test compiling all ModSystem .cs sources directly from D3ML.Mods (without precompiled D3ML.Mods.dll)
        string modsSrcDir = Path.GetFullPath(Path.Combine(AppContext.BaseDirectory, "..", "..", "..", "..", "D3ML.Mods"));
        string tempHostDir = Path.Combine(Path.GetTempPath(), $"d3ml_host_empty_{Environment.ProcessId}");
        string tempLoose = Path.Combine(Path.GetTempPath(), $"d3ml_loose_{Environment.ProcessId}");
        Directory.CreateDirectory(tempHostDir);
        Directory.CreateDirectory(tempLoose);
        foreach (string cs in Directory.GetFiles(modsSrcDir, "*.cs"))
            File.Copy(cs, Path.Combine(tempLoose, Path.GetFileName(cs)), overwrite: true);
        File.WriteAllText(Path.Combine(tempLoose, "JumpTestMod.cs"), """
            public class JumpTestMod : ModSystem
            {
                public override void Update(float deltaTime)
                {
                    if (Key.Pressed(Key.Space))
                        Car.Jump(9.5f);
                }
            }
            """);

        IntPtr hMap = CreateFileMappingW(InvalidHandle, IntPtr.Zero, PageReadWrite, 0, BridgeConstants.TotalShmSize, BridgeConstants.ShmName);
        Assert(hMap != IntPtr.Zero, "CreateFileMappingW");
        void* view = MapViewOfFile(hMap, FileMapAllAccess, 0, 0, (nuint)BridgeConstants.TotalShmSize);
        Assert(view != null, "MapViewOfFile");
        IntPtr hEvt0 = CreateEventW(IntPtr.Zero, true, false, BridgeConstants.FrameEvent0Name);
        IntPtr hEvt1 = CreateEventW(IntPtr.Zero, true, false, BridgeConstants.FrameEvent1Name);
        IntPtr hMtx = CreateMutexW(IntPtr.Zero, false, BridgeConstants.SlotMutexName);

        void PulseFrame(ulong seq)
        {
            ResetEvent((seq & 1) == 0 ? hEvt1 : hEvt0);
            ((D3MLSharedHeader*)view)->FrameSeq = seq;
            SetEvent((seq & 1) == 0 ? hEvt0 : hEvt1);
        }

        try
        {
            NativeMemory.Clear(view, (nuint)BridgeConstants.TotalShmSize);
            var hdr = (D3MLSharedHeader*)view;
            hdr->Magic = BridgeConstants.Magic;
            hdr->Version = BridgeConstants.Version;
            hdr->StructSize = BridgeConstants.TotalShmSize;
            hdr->GamePid = (uint)Environment.ProcessId;
            hdr->WindowFocused = 1;
            hdr->InRace = 1;
            hdr->FrameDt = 0.016f;
            hdr->ScreenW = 1920f;
            hdr->ScreenH = 1080f;
            hdr->CarCount = 1;

            var cars = (D3MLCarState*)((byte*)view + BridgeConstants.CarsOffset);
            cars[0].Valid = 1;
            cars[0].IsPlayer = 1;
            cars[0].Forward[2] = 1f;
            cars[0].Right[0] = 1f;
            cars[0].Up[1] = 1f;
            cars[0].SpeedMps = 20f;
            cars[0].Rpm = 6000f;
            cars[0].MaxRpm = 8000f;
            cars[0].Gear = 3;
            hdr->FrameSeq = 1;

            // Discover all ModSystems via reflection from raw .cs files only (no precompiled mod DLL)
            LoadedModSet set = ModDiscovery.LoadFromDirectory(tempHostDir, tempLoose);
            string[] names = set.Mods.Select(m => m.Name).ToArray();
            Assert(names.Contains("FlyhackMod"), "Discovered FlyhackMod");
            Assert(names.Contains("FovMod"), "Discovered FovMod");
            Assert(names.Contains("GravityMod"), "Discovered GravityMod");
            Assert(names.Contains("NitroMod"), "Discovered NitroMod");
            Assert(names.Contains("TelemetryMod"), "Discovered TelemetryMod");
            Assert(names.Contains("PowerupRallycrossMod"), "Discovered PowerupRallycrossMod");
            Assert(names.Contains("JumpTestMod"), "Discovered loose JumpTestMod");
            Assert(set.Mods.Count == 7, $"Expected 7 mods, got {set.Mods.Count}");

            foreach (var m in set.Mods) m.OnLoad();

            // Prime frame 2 (no keys down)
            PulseFrame(2);
            Game.Tick();
            foreach (var m in set.Mods) m.Update(0.016f);

            // Press F3 (Flyhack ON), F6 (Moon gravity 0.2G), Space (JumpTestMod), LShift (Nitro)
            hdr->KeysDown[Key.F3] = 1;
            hdr->KeysDown[Key.F6] = 1;
            hdr->KeysDown[Key.Space] = 1;
            hdr->KeysDown[Key.LShift] = 1;
            PulseFrame(3);
            Game.Tick();
            foreach (var m in set.Mods) m.Update(0.016f);
            PulseFrame(4);
            Game.Tick(); // flush Overlay queued during Update

            int slotIdx = SharedBridge.Instance.SlotIndex;
            var cl = (D3MLClientSlot*)((byte*)view + BridgeConstants.ClientsOffset + slotIdx * sizeof(D3MLClientSlot));

            Assert(cl->HasNoclip == 1 && cl->Noclip == 1, "FlyhackMod enabled noclip");
            Assert(cl->HasVelOverride == 1, "FlyhackMod enabled velocity override");
            Assert(cl->HasGravity == 1 && cl->GravityAll == 1 && Math.Abs(cl->Gravity - 0.2f) < 0.01f, "GravityMod cycled to Moon 0.2G");
            Assert(cl->HasFov == 1, "FovMod wrote FOV");
            Assert(cl->OverlayCount > 10, $"Overlay drew telemetry+nitro+flyhack ({cl->OverlayCount} cmds)");

            foreach (var m in set.Mods) m.OnUnload();
            Car.ResetOverrides();
            SharedBridge.Instance.Disconnect();
            set.Unload();
            Console.WriteLine($"[PASS] TestModReflectionAndLifecycle ({string.Join(", ", names)})");
        }
        finally
        {
            SharedBridge.Instance.Disconnect();
            if (hEvt0 != IntPtr.Zero) CloseHandle(hEvt0);
            if (hEvt1 != IntPtr.Zero) CloseHandle(hEvt1);
            if (hMtx != IntPtr.Zero) CloseHandle(hMtx);
            UnmapViewOfFile(view);
            CloseHandle(hMap);
            try { Directory.Delete(tempLoose, recursive: true); } catch { }
            try { Directory.Delete(tempHostDir, recursive: true); } catch { }
        }
    }
}
