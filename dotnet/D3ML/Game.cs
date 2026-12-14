using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;
using D3ML.Internal;

namespace D3ML;

/// <summary>Immediate-mode DX9/DX11 HUD overlay flushed on every Game.Tick().</summary>
public static unsafe class Overlay
{
    private static readonly List<D3MLOverlayCmd> _cmds = new(BridgeConstants.MaxOverlayCmds);

    public static void Clear() => _cmds.Clear();

    private static void Push(OverlayCmdType type, float x, float y, float w = 0f, float h = 0f, float extra = 0f, uint c0 = Color.White, uint c1 = Color.White, string? text = null)
    {
        if (_cmds.Count >= BridgeConstants.MaxOverlayCmds) return;
        D3MLOverlayCmd cmd = default;
        cmd.Type = (uint)type;
        cmd.C0 = c0;
        cmd.C1 = c1;
        cmd.X = x;
        cmd.Y = y;
        cmd.W = w;
        cmd.H = h;
        cmd.Extra = extra;
        if (!string.IsNullOrEmpty(text))
        {
            var bytes = Encoding.ASCII.GetBytes(text);
            int len = Math.Min(bytes.Length, 47);
            Marshal.Copy(bytes, 0, (IntPtr)cmd.Text, len);
        }
        _cmds.Add(cmd);
    }

    public static void Rect(float x, float y, float w, float h, uint color = Color.DarkBg) =>
        Push(OverlayCmdType.Rect, x, y, w, h, c0: color);

    public static void RectH(float x, float y, float w, float h, uint colorLeft, uint colorRight) =>
        Push(OverlayCmdType.RectH, x, y, w, h, c0: colorLeft, c1: colorRight);

    public static void RectV(float x, float y, float w, float h, uint colorTop, uint colorBottom) =>
        Push(OverlayCmdType.RectV, x, y, w, h, c0: colorTop, c1: colorBottom);

    public static void Frame(float x, float y, float w, float h, uint color = Color.White, float thickness = 1f) =>
        Push(OverlayCmdType.Frame, x, y, w, h, extra: thickness, c0: color);

    public static void Bar(float x, float y, float w, float h, float ratio, uint color = Color.Cyan, uint bg = Color.DarkBg, uint border = Color.Gray)
    {
        float r = Math.Clamp(ratio, 0f, 1f);
        Rect(x, y, w, h, bg);
        if (r > 0.005f)
            Rect(x + 1f, y + 1f, Math.Max(1f, (w - 2f) * r), Math.Max(1f, h - 2f), color);
        if (border != 0)
            Frame(x, y, w, h, border, 1f);
    }

    public static void Text(float x, float y, string msg, uint color = Color.White, float scale = 2.0f, bool shadow = true)
    {
        if (shadow)
        {
            float off = Math.Max(1f, scale * 0.5f);
            Push(OverlayCmdType.Text, x + off, y + off, extra: scale, c0: 0xCC000000, text: msg);
        }
        Push(OverlayCmdType.Text, x, y, extra: scale, c0: color, text: msg);
    }

    public static void Tri(float x0, float y0, float x1, float y1, float x2, float y2, uint c0, uint c1, uint c2)
    {
        if (_cmds.Count >= BridgeConstants.MaxOverlayCmds) return;
        D3MLOverlayCmd cmd = default;
        cmd.Type = (uint)OverlayCmdType.Tri;
        cmd.C0 = c0;
        cmd.C1 = c1;
        cmd.X = x0;
        cmd.Y = y0;
        cmd.W = x1;
        cmd.H = y1;
        cmd.Extra = x2;
        cmd.Y2 = y2;
        cmd.TriC2 = c2;
        _cmds.Add(cmd);
    }

    public static void Tri(float x0, float y0, float x1, float y1, float x2, float y2, uint color) =>
        Tri(x0, y0, x1, y1, x2, y2, color, color, color);

    public static void Quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3,
                            uint c0, uint c1, uint c2, uint c3)
    {
        if (_cmds.Count >= BridgeConstants.MaxOverlayCmds) return;
        D3MLOverlayCmd cmd = default;
        cmd.Type = (uint)OverlayCmdType.Quad;
        cmd.C0 = c0;
        cmd.C1 = c1;
        cmd.X = x0;
        cmd.Y = y0;
        cmd.W = x1;
        cmd.H = y1;
        cmd.Extra = x2;
        cmd.Y2 = y2;
        cmd.X3 = x3;
        cmd.Y3 = y3;
        cmd.QuadC2 = c2;
        cmd.QuadC3 = c3;
        _cmds.Add(cmd);
    }

    public static void Quad(float x0, float y0, float x1, float y1, float x2, float y2, float x3, float y3, uint color) =>
        Quad(x0, y0, x1, y1, x2, y2, x3, y3, color, color, color, color);

    public static void Line(float x0, float y0, float x1, float y1, float thickness, uint color)
    {
        float dx = x1 - x0;
        float dy = y1 - y0;
        float len = MathF.Sqrt(dx * dx + dy * dy);
        if (len < 0.5f || thickness <= 0f) return;
        float nx = (-dy / len) * (thickness * 0.5f);
        float ny = (dx / len) * (thickness * 0.5f);
        Quad(x0 + nx, y0 + ny, x1 + nx, y1 + ny, x1 - nx, y1 - ny, x0 - nx, y0 - ny, color);
    }

    internal static void Flush()
    {
        SharedBridge.Instance.FlushOverlay(_cmds);
        _cmds.Clear();
    }
}

/// <summary>Native DX11 3D world-space mesh primitives flushed every Game.Tick().</summary>
public static unsafe class World3D
{
    private static readonly List<D3MLWorldObj> _objs = new(BridgeConstants.MaxWorldObjs);

    public static void Clear() => _objs.Clear();

    public static void Add(World3DType type, Vec3 pos, Vec3 dir, float scale, uint color, float phase = 0f, byte flags = 0)
    {
        if (_objs.Count >= BridgeConstants.MaxWorldObjs) return;
        D3MLWorldObj o = default;
        o.Type = (byte)type;
        o.Flags = flags;
        o.Color = color;
        o.Pos[0] = pos.X; o.Pos[1] = pos.Y; o.Pos[2] = pos.Z;
        o.Dir[0] = dir.X; o.Dir[1] = dir.Y; o.Dir[2] = dir.Z;
        o.Scale = scale;
        o.Phase = phase;
        _objs.Add(o);
    }

    public static void Pad(Vec3 pos, float scale, uint color, float phase = 0f) =>
        Add(World3DType.Pad, pos, Vec3.Forward, scale, color, phase);

    public static void Missile(Vec3 pos, Vec3 dir, float scale, uint color, float phase = 0f) =>
        Add(World3DType.Missile, pos, dir, scale, color, phase);

    public static void Mine(Vec3 pos, float scale, uint color, float phase = 0f) =>
        Add(World3DType.Mine, pos, Vec3.Forward, scale, color, phase);

    public static void Shockwave(Vec3 pos, float radius, uint color, float phase = 0f) =>
        Add(World3DType.Shockwave, pos, Vec3.Up, radius, color, phase);

    public static void Shield(Vec3 pos, float radius, uint color, float phase = 0f) =>
        Add(World3DType.Shield, pos, Vec3.Up, radius, color, phase);

    public static void Lightning(Vec3 pos, float scale, uint color, float phase = 0f) =>
        Add(World3DType.Lightning, pos, Vec3.Up, scale, color, phase);

    public static void Lock(Vec3 pos, Vec3 dir, float scale, uint color, float phase = 0f) =>
        Add(World3DType.Lock, pos, dir, scale, color, phase);

    internal static void Flush()
    {
        SharedBridge.Instance.FlushWorld3D(_objs);
        _objs.Clear();
    }
}

/// <summary>Main entry point for DiRT 3 script lifecycle, ticks, camera/FOV, and logging.</summary>
public static unsafe class Game
{
    private static long _lastTickStamp = Stopwatch.GetTimestamp();
    private static float _dt = 1f / 60f;

    public static bool IsRunning() => SharedBridge.Instance.EnsureConnected();

    public static bool WaitUntilRunning(double? timeoutSeconds = null, int pollIntervalMs = 100)
    {
        long start = Stopwatch.GetTimestamp();
        while (!IsRunning())
        {
            if (timeoutSeconds.HasValue)
            {
                double elapsed = (Stopwatch.GetTimestamp() - start) / (double)Stopwatch.Frequency;
                if (elapsed >= timeoutSeconds.Value) return false;
            }
            Thread.Sleep(pollIntervalMs);
        }
        return true;
    }

    public static bool InRace()
    {
        var hdr = SharedBridge.Instance.GetHeader();
        return hdr != null && hdr->InRace != 0;
    }

    public static bool IsFocused()
    {
        var hdr = SharedBridge.Instance.GetHeader();
        return hdr != null && hdr->WindowFocused != 0;
    }

    public static float Tick(double? hz = null, bool waitPhysics = false)
    {
        Overlay.Flush();
        World3D.Flush();

        if (hz.HasValue && hz.Value > 0)
        {
            double targetSec = 1.0 / hz.Value;
            double elapsed = (Stopwatch.GetTimestamp() - _lastTickStamp) / (double)Stopwatch.Frequency;
            if (elapsed < targetSec)
                Thread.Sleep((int)((targetSec - elapsed) * 1000.0));
            SharedBridge.Instance.TouchHeartbeat();
        }
        else
        {
            SharedBridge.Instance.WaitTick(waitPhysics);
        }

        long now = Stopwatch.GetTimestamp();
        float elapsedDt = (float)((now - _lastTickStamp) / (double)Stopwatch.Frequency);
        _dt = Math.Clamp(elapsedDt, 1e-4f, 0.25f);
        _lastTickStamp = now;

        Key.AdvanceTick();
        Pad.AdvanceTick();
        return _dt;
    }

    public static void Sleep(double seconds)
    {
        long end = Stopwatch.GetTimestamp() + (long)(seconds * Stopwatch.Frequency);
        while (Stopwatch.GetTimestamp() < end && IsRunning())
            Tick();
    }

    public static float Dt
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->FrameDt > 0f) ? hdr->FrameDt : _dt;
        }
    }

    public static float DeltaTime => Dt;

    public static float PhysicsDt
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? hdr->PhysicsDt : 0.016f;
        }
    }

    public static float Time
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? hdr->GameUptimeMs / 1000f : 0f;
        }
    }

    public static ulong Frame
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? hdr->FrameSeq : 0UL;
        }
    }

    public static ulong PhysicsFrame
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? hdr->PhysicsSeq : 0UL;
        }
    }

    public static (float Width, float Height) ScreenSize
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? (hdr->ScreenW, hdr->ScreenH) : (1280f, 720f);
        }
    }

    public static int CarCount => Cars.Count;

    public static int SrDisciplineId
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? hdr->SrDisciplineId : -1;
        }
    }

    public static uint TrackLoadSeq
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? hdr->TrackLoadSeq : 0u;
        }
    }

    public static string TrackProgressPath
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? SharedBridge.ReadFixedAscii(hdr->TrackProgressPath, 192) : string.Empty;
        }
    }

    public static string GameDir
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null ? SharedBridge.ReadFixedAscii(hdr->GameDir, 192) : string.Empty;
        }
    }

    public static float? Fov
    {
        get
        {
            var cl = SharedBridge.Instance.GetSlot();
            return (cl != null && cl->HasFov != 0) ? cl->FovDeg : null;
        }
        set
        {
            var cl = SharedBridge.Instance.GetSlot();
            if (cl == null) return;
            if (!value.HasValue) cl->HasFov = 0;
            else { cl->FovDeg = Math.Clamp(value.Value, 15f, 165f); cl->HasFov = 1; }
        }
    }

    public static bool? LockCamera
    {
        get
        {
            var cl = SharedBridge.Instance.GetSlot();
            return (cl != null && cl->HasLockCamera != 0) ? (cl->LockCamera != 0) : null;
        }
        set
        {
            var cl = SharedBridge.Instance.GetSlot();
            if (cl == null) return;
            if (!value.HasValue) { cl->HasLockCamera = 0; cl->LockCamera = 0; }
            else { cl->LockCamera = value.Value ? (byte)1 : (byte)0; cl->HasLockCamera = 1; }
        }
    }

    public static void SnapCamera() => SharedBridge.Instance.SendCommand(CommandType.CameraSnap, -1);

    private static void SendLog(uint level, string msg)
    {
        if (string.IsNullOrEmpty(msg)) return;
        for (int i = 0; i < msg.Length; i += 50)
        {
            string chunk = msg.Substring(i, Math.Min(50, msg.Length - i));
            SharedBridge.Instance.SendCommand(CommandType.Log, -1, flags: level, text: chunk);
        }
    }

    public static void Log(string msg) => SendLog(0, msg);
    public static void Warn(string msg) => SendLog(1, msg);
    public static void Error(string msg) => SendLog(2, msg);

    public static void Run(Action<float> onTick, bool wait = true)
    {
        if (wait && !IsRunning()) WaitUntilRunning();
        while (IsRunning())
        {
            float dt = Tick();
            onTick(dt);
        }
    }
}

public static unsafe class Camera
{
    public static float? Fov { get => Game.Fov; set => Game.Fov = value; }
    public static bool? Lock { get => Game.LockCamera; set => Game.LockCamera = value; }
    public static void Snap() => Game.SnapCamera();

    public static bool Valid
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null && (hdr->CamVpValid != 0 || hdr->CamValid != 0);
        }
    }

    public static bool HasViewProj
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null && hdr->CamVpValid != 0;
        }
    }

    public static float FovRad
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->CamValid != 0) ? hdr->CamFovRad : (65f * MathF.PI / 180f);
        }
    }

    public static Vec3 Pos
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->CamValid != 0) ? new Vec3(hdr->CamPos[0], hdr->CamPos[1], hdr->CamPos[2]) : Vec3.Zero;
        }
    }

    public static Vec3 Right
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->CamValid != 0) ? new Vec3(hdr->CamRight[0], hdr->CamRight[1], hdr->CamRight[2]).Normalized(Vec3.Right) : Vec3.Right;
        }
    }

    public static Vec3 Up
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->CamValid != 0) ? new Vec3(hdr->CamUp[0], hdr->CamUp[1], hdr->CamUp[2]).Normalized(Vec3.Up) : Vec3.Up;
        }
    }

    public static Vec3 Back
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->CamValid != 0) ? new Vec3(hdr->CamBack[0], hdr->CamBack[1], hdr->CamBack[2]).Normalized(Vec3.Forward) : Vec3.Forward;
        }
    }

    public static Vec3 Forward => -Back;

    public static bool WorldToScreen(Vec3 worldPos, out float sx, out float sy, out float depth, bool flipForward = false)
    {
        sx = 0f;
        sy = 0f;
        depth = 0f;
        var hdr = SharedBridge.Instance.GetHeader();
        if (hdr == null) return false;

        float sw = hdr->ScreenW > 1f ? hdr->ScreenW : 1280f;
        float sh = hdr->ScreenH > 1f ? hdr->ScreenH : 720f;

        if (hdr->CamVpValid != 0)
        {
            Span<float> vp = stackalloc float[16];
            for (int i = 0; i < 16; i++) vp[i] = hdr->CamVp[i];
            return ProjectWithViewProj(worldPos, vp, sw, sh, out sx, out sy, out depth);
        }

        if (hdr->CamValid == 0) return false;

        Vec3 camPos = new(hdr->CamPos[0], hdr->CamPos[1], hdr->CamPos[2]);
        Vec3 camRight = new Vec3(hdr->CamRight[0], hdr->CamRight[1], hdr->CamRight[2]).Normalized(Vec3.Right);
        Vec3 camUp = new Vec3(hdr->CamUp[0], hdr->CamUp[1], hdr->CamUp[2]).Normalized(Vec3.Up);
        Vec3 camBack = new Vec3(hdr->CamBack[0], hdr->CamBack[1], hdr->CamBack[2]).Normalized(Vec3.Forward);
        float fovRad = hdr->CamFovRad;

        return ProjectPoint(worldPos, camPos, camRight, camUp, camBack, fovRad, sw, sh, out sx, out sy, out depth, flipForward);
    }

    public static bool ProjectWithViewProj(Vec3 worldPos, ReadOnlySpan<float> vp, float screenW, float screenH,
                                           out float sx, out float sy, out float depth)
    {
        sx = 0f;
        sy = 0f;
        depth = 0f;
        if (vp.Length < 16) return false;

        float w = worldPos.X * vp[3] + worldPos.Y * vp[7] + worldPos.Z * vp[11] + vp[15];
        if (w <= 0.05f || !float.IsFinite(w)) return false;

        float cx = worldPos.X * vp[0] + worldPos.Y * vp[4] + worldPos.Z * vp[8]  + vp[12];
        float cy = worldPos.X * vp[1] + worldPos.Y * vp[5] + worldPos.Z * vp[9]  + vp[13];

        sx = (0.5f + 0.5f * (cx / w)) * screenW;
        sy = (0.5f - 0.5f * (cy / w)) * screenH;
        depth = w;
        return float.IsFinite(sx) && float.IsFinite(sy);
    }

    public static bool ProjectPoint(Vec3 worldPos, Vec3 camPos, Vec3 camRight, Vec3 camUp, Vec3 camBack,
                                    float fovRad, float screenW, float screenH,
                                    out float sx, out float sy, out float depth, bool flipForward = false)
    {
        sx = 0f;
        sy = 0f;
        Vec3 delta = worldPos - camPos;
        Vec3 lookDir = flipForward ? camBack : -camBack;
        depth = delta.Dot(lookDir);
        if (depth <= 0.25f) return false;

        float tanHalfV = MathF.Tan(Math.Clamp(fovRad, 0.1f, 3.0f) * 0.5f);
        float aspect = screenW / MathF.Max(1f, screenH);
        Vec3 rightDir = flipForward ? -camRight : camRight;
        float cx = delta.Dot(rightDir);
        float cy = delta.Dot(camUp);

        float ndcX = (cx / depth) / (tanHalfV * aspect);
        float ndcY = (cy / depth) / tanHalfV;

        sx = (0.5f + 0.5f * ndcX) * screenW;
        sy = (0.5f - 0.5f * ndcY) * screenH;
        return float.IsFinite(sx) && float.IsFinite(sy);
    }
}
