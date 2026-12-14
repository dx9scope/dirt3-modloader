using System.Runtime.InteropServices;

namespace D3ML.Internal;

public static class BridgeConstants
{
    public const string ShmName = @"Local\D3ML_ScriptBridge_v1";
    public const string FrameEvent0Name = @"Local\D3ML_FrameEvent0_v1";
    public const string FrameEvent1Name = @"Local\D3ML_FrameEvent1_v1";
    public const string PhysicsEventName = @"Local\D3ML_PhysicsEvent_v1";
    public const string SlotMutexName = @"Local\D3ML_SlotMutex_v1";

    public const uint Magic = 0x4C4D3344;
    public const uint Version = 3;
    public const int MaxCars = 16;
    public const int MaxClients = 16;
    public const int MaxCommands = 128;
    public const int MaxOverlayCmds = 512;
    public const int MaxWorldObjs = 128;

    public const int ClientCmdsOffset = 104;
    public const int ClientOverlaySeqOffset = 10344;
    public const int ClientOverlayCmdsOffset = 10352;
    public const int ClientWorldSeqOffset = 51312;
    public const int ClientWorldObjsOffset = 51320;
    public const int ClientSlotSize = 56440;

    public const int HeaderSize = 872;
    public const int CarsOffset = 872;
    public const int ClientsOffset = 4712;
    public const int TotalShmSize = 907752;
}

public enum CommandType : uint
{
    None = 0,
    Jump = 1,
    AddVel = 2,
    SetVel = 3,
    AddAngVel = 4,
    SetAngVel = 5,
    AddPos = 6,
    SetPos = 7,
    BoostFwd = 8,
    SetMass = 9,
    LevelHorizon = 10,
    CameraSnap = 11,
    Log = 12,
    ScaleVel = 13,
}

public enum OverlayCmdType : uint
{
    None = 0,
    Rect = 1,
    RectH = 2,
    RectV = 3,
    Frame = 4,
    Text = 5,
    Tri = 6,
    Quad = 7,
}

public enum World3DType : byte
{
    Pad = 0,
    Missile = 1,
    Mine = 2,
    Shockwave = 3,
    Shield = 4,
    Lightning = 5,
    Lock = 6,
}

[StructLayout(LayoutKind.Explicit, Size = 40)]
public unsafe struct D3MLWorldObj
{
    [FieldOffset(0)] public byte Type;
    [FieldOffset(1)] public byte Flags;
    [FieldOffset(4)] public uint Color;
    [FieldOffset(8)] public fixed float Pos[3];
    [FieldOffset(20)] public fixed float Dir[3];
    [FieldOffset(32)] public float Scale;
    [FieldOffset(36)] public float Phase;
}

[StructLayout(LayoutKind.Explicit, Size = 240)]
public unsafe struct D3MLCarState
{
    [FieldOffset(0)] public uint Valid;
    [FieldOffset(4)] public uint IsPlayer;
    [FieldOffset(8)] public ulong PtrRaw;

    [FieldOffset(16)] public fixed float Pos[3];
    [FieldOffset(28)] public float SpeedMps;

    [FieldOffset(32)] public fixed float Vel[3];
    [FieldOffset(44)] public float Mass;

    [FieldOffset(48)] public fixed float AngVel[3];
    [FieldOffset(60)] public float Distance;

    [FieldOffset(64)] public fixed float Forward[3];
    [FieldOffset(76)] public float Rpm;

    [FieldOffset(80)] public fixed float Right[3];
    [FieldOffset(92)] public float MaxRpm;

    [FieldOffset(96)] public fixed float Up[3];
    [FieldOffset(108)] public float Throttle;

    [FieldOffset(112)] public fixed float Accel[3];
    [FieldOffset(124)] public float Brake;

    [FieldOffset(128)] public float Steer;
    [FieldOffset(132)] public float Clutch;
    [FieldOffset(136)] public int Gear;
    [FieldOffset(140)] public uint CollisionState;

    [FieldOffset(144)] public byte WheelSpin;
    [FieldOffset(145)] public byte SuspensionLock;
    [FieldOffset(146)] public sbyte TireCompound;
    [FieldOffset(147)] public sbyte RaceStatus;

    [FieldOffset(148)] public fixed byte Model[16];
    [FieldOffset(164)] public fixed byte Name[64];

    [FieldOffset(228)] public float BoostMultiplier;
    [FieldOffset(232)] public int WheelCount;
    [FieldOffset(236)] public uint Pad0;
}

[StructLayout(LayoutKind.Explicit, Size = 80)]
public unsafe struct D3MLCommand
{
    [FieldOffset(0)] public uint Type;
    [FieldOffset(4)] public int CarIdx;
    [FieldOffset(8)] public uint Flags;
    [FieldOffset(12)] public fixed float F[4];
    [FieldOffset(28)] public fixed byte Text[52];
}

[StructLayout(LayoutKind.Explicit, Size = 80)]
public unsafe struct D3MLOverlayCmd
{
    [FieldOffset(0)] public uint Type;
    [FieldOffset(4)] public uint C0;
    [FieldOffset(8)] public uint C1;
    [FieldOffset(12)] public float X;
    [FieldOffset(16)] public float Y;
    [FieldOffset(20)] public float W;
    [FieldOffset(24)] public float H;
    [FieldOffset(28)] public float Extra;
    [FieldOffset(32)] public fixed byte Text[48];
    [FieldOffset(32)] public float Y2;
    [FieldOffset(36)] public uint TriC2;
    [FieldOffset(36)] public float X3;
    [FieldOffset(40)] public float Y3;
    [FieldOffset(44)] public uint QuadC2;
    [FieldOffset(48)] public uint QuadC3;
}

[StructLayout(LayoutKind.Explicit, Size = 56440)]
public unsafe struct D3MLClientSlot
{
    [FieldOffset(0)] public uint Active;
    [FieldOffset(4)] public uint Pid;
    [FieldOffset(8)] public ulong HeartbeatMs;

    [FieldOffset(16)] public byte HasGravity;
    [FieldOffset(17)] public byte HasNoclip;
    [FieldOffset(18)] public byte Noclip;
    [FieldOffset(19)] public byte HasFreeze;

    [FieldOffset(20)] public byte Freeze;
    [FieldOffset(21)] public byte HasFov;
    [FieldOffset(22)] public byte HasLockCamera;
    [FieldOffset(23)] public byte LockCamera;

    [FieldOffset(24)] public byte HasThrottle;
    [FieldOffset(25)] public byte HasBrake;
    [FieldOffset(26)] public byte HasSteer;
    [FieldOffset(27)] public byte HasClutch;

    [FieldOffset(28)] public byte HasAccel;
    [FieldOffset(29)] public byte HasVelOverride;
    [FieldOffset(30)] public byte HasAngVelOverride;
    [FieldOffset(31)] public byte VelNoclipStep;

    [FieldOffset(32)] public byte GravityAll;

    [FieldOffset(36)] public float Gravity;
    [FieldOffset(40)] public float FovDeg;
    [FieldOffset(44)] public float Throttle;
    [FieldOffset(48)] public float Brake;
    [FieldOffset(52)] public float Steer;
    [FieldOffset(56)] public float Clutch;
    [FieldOffset(60)] public fixed float Accel[3];
    [FieldOffset(72)] public fixed float VelOverride[3];
    [FieldOffset(84)] public fixed float AngVelOverride[3];

    [FieldOffset(96)] public uint CmdWrite;
    [FieldOffset(100)] public uint CmdRead;
    // Offset 104: D3MLCommand[128] (10240 bytes)

    [FieldOffset(10344)] public uint OverlaySeq;
    [FieldOffset(10348)] public uint OverlayCount;
    // Offset 10352: D3MLOverlayCmd[512] (40960 bytes)

    [FieldOffset(51312)] public uint WorldSeq;
    [FieldOffset(51316)] public uint WorldCount;
    // Offset 51320: D3MLWorldObj[128] (5120 bytes)
}

[StructLayout(LayoutKind.Explicit, Size = 872)]
public unsafe struct D3MLSharedHeader
{
    [FieldOffset(0)] public uint Magic;
    [FieldOffset(4)] public uint Version;
    [FieldOffset(8)] public uint StructSize;
    [FieldOffset(12)] public uint GamePid;

    [FieldOffset(16)] public ulong FrameSeq;
    [FieldOffset(24)] public ulong PhysicsSeq;
    [FieldOffset(32)] public ulong GameUptimeMs;

    [FieldOffset(40)] public float FrameDt;
    [FieldOffset(44)] public float PhysicsDt;
    [FieldOffset(48)] public float ScreenW;
    [FieldOffset(52)] public float ScreenH;

    [FieldOffset(56)] public byte WindowFocused;
    [FieldOffset(57)] public byte InRace;
    [FieldOffset(60)] public uint CarCount;

    [FieldOffset(64)] public fixed byte KeysDown[256];
    [FieldOffset(320)] public byte PadConnected;
    [FieldOffset(321)] public byte PadLt;
    [FieldOffset(322)] public byte PadRt;
    [FieldOffset(324)] public ushort PadButtons;
    [FieldOffset(326)] public short PadLx;
    [FieldOffset(328)] public short PadLy;
    [FieldOffset(330)] public short PadRx;
    [FieldOffset(332)] public short PadRy;

    [FieldOffset(352)] public uint TelemetrySeq;
    [FieldOffset(356)] public uint CamValid;

    [FieldOffset(360)] public float CamFovRad;
    [FieldOffset(364)] public fixed float CamPos[3];
    [FieldOffset(376)] public fixed float CamRight[3];
    [FieldOffset(388)] public fixed float CamUp[3];
    [FieldOffset(400)] public fixed float CamBack[3];
    [FieldOffset(412)] public int SrDisciplineId;
    [FieldOffset(416)] public uint TrackLoadSeq;
    [FieldOffset(420)] public uint CamVpValid;

    [FieldOffset(424)] public fixed byte TrackProgressPath[192];
    [FieldOffset(616)] public fixed byte GameDir[192];
    [FieldOffset(808)] public fixed float CamVp[16];
}
