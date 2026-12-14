using D3ML.Internal;

namespace D3ML;

/// <summary>Represents an active vehicle in DiRT 3 (index -1 = player car, 0..15 = slot index).</summary>
public unsafe class CarHandle
{
    public int Index { get; }

    public CarHandle(int index = -1)
    {
        Index = index;
    }

    public bool Exists => SharedBridge.Instance.TryGetCar(Index, out _);
    public bool IsPlayer => SharedBridge.Instance.TryGetCar(Index, out var st) && st.IsPlayer != 0;

    public string Model => SharedBridge.Instance.TryGetCar(Index, out var st)
        ? SharedBridge.ReadFixedAscii(st.Model, 16) : string.Empty;

    public string Name => SharedBridge.Instance.TryGetCar(Index, out var st)
        ? SharedBridge.ReadFixedAscii(st.Name, 64) : string.Empty;

    public Vec3 Pos
    {
        get => SharedBridge.Instance.TryGetCar(Index, out var st) ? new Vec3(st.Pos[0], st.Pos[1], st.Pos[2]) : Vec3.Zero;
        set => SharedBridge.Instance.SendCommand(CommandType.SetPos, Index, 7, value.X, value.Y, value.Z);
    }

    public Vec3 Vel
    {
        get => SharedBridge.Instance.TryGetCar(Index, out var st) ? new Vec3(st.Vel[0], st.Vel[1], st.Vel[2]) : Vec3.Zero;
        set => SharedBridge.Instance.SendCommand(CommandType.SetVel, Index, 7, value.X, value.Y, value.Z);
    }

    public Vec3 AngVel
    {
        get => SharedBridge.Instance.TryGetCar(Index, out var st) ? new Vec3(st.AngVel[0], st.AngVel[1], st.AngVel[2]) : Vec3.Zero;
        set => SharedBridge.Instance.SendCommand(CommandType.SetAngVel, Index, 7, value.X, value.Y, value.Z);
    }

    public Vec3 Forward => SharedBridge.Instance.TryGetCar(Index, out var st)
        ? new Vec3(st.Forward[0], st.Forward[1], st.Forward[2]).Normalized(Vec3.Forward) : Vec3.Forward;

    public Vec3 Right => SharedBridge.Instance.TryGetCar(Index, out var st)
        ? new Vec3(st.Right[0], st.Right[1], st.Right[2]).Normalized(Vec3.Right) : Vec3.Right;

    public Vec3 Up => SharedBridge.Instance.TryGetCar(Index, out var st)
        ? new Vec3(st.Up[0], st.Up[1], st.Up[2]).Normalized(Vec3.Up) : Vec3.Up;

    public float Speed => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.SpeedMps : 0f;
    public float SpeedMps => Speed;
    public float SpeedKmh => Speed * 3.6f;
    public float SpeedMph => Speed * 2.236936f;
    public float Distance => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.Distance : 0f;

    public Vec3 Accel => SharedBridge.Instance.TryGetCar(Index, out var st)
        ? new Vec3(st.Accel[0], st.Accel[1], st.Accel[2]) : Vec3.Zero;

    public Vec3 GForce => Accel / 9.80665f;
    public float Rpm => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.Rpm : 0f;
    public float MaxRpm => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.MaxRpm : 8500f;
    public int Gear => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.Gear : 0;

    public string GearName => Gear switch
    {
        < 0 => "R",
        0 => "N",
        var g => g.ToString(),
    };

    public float Mass
    {
        get => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.Mass : 0f;
        set => SharedBridge.Instance.SendCommand(CommandType.SetMass, Index, f0: value);
    }

    public float Throttle => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.Throttle : 0f;
    public float Brake => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.Brake : 0f;
    public float Steer => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.Steer : 0f;
    public float Clutch => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.Clutch : 0f;
    public bool WheelSpin => SharedBridge.Instance.TryGetCar(Index, out var st) && st.WheelSpin != 0;
    public int TireCompound => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.TireCompound : 0;
    public int RaceStatus => SharedBridge.Instance.TryGetCar(Index, out var st) ? st.RaceStatus : -1;

    public void Jump(float power = 8.0f, float lift = 0.05f) =>
        SharedBridge.Instance.SendCommand(CommandType.Jump, Index, f0: power, f1: lift);

    public void AddVelocity(Vec3 delta) =>
        SharedBridge.Instance.SendCommand(CommandType.AddVel, Index, f0: delta.X, f1: delta.Y, f2: delta.Z);

    public void AddVelocity(float x, float y, float z) => AddVelocity(new Vec3(x, y, z));

    public void AddPos(Vec3 delta) =>
        SharedBridge.Instance.SendCommand(CommandType.AddPos, Index, f0: delta.X, f1: delta.Y, f2: delta.Z);

    public void Teleport(Vec3 pos, bool stop = false)
    {
        Pos = pos;
        if (stop) Stop();
    }

    public void Stop()
    {
        SharedBridge.Instance.SendCommand(CommandType.SetVel, Index, 7, 0f, 0f, 0f);
        SharedBridge.Instance.SendCommand(CommandType.SetAngVel, Index, 7, 0f, 0f, 0f);
    }

    public void Spin(Vec3 angVel) =>
        SharedBridge.Instance.SendCommand(CommandType.AddAngVel, Index, f0: angVel.X, f1: angVel.Y, f2: angVel.Z);

    public void LevelHorizon(float strength = 8.0f) =>
        SharedBridge.Instance.SendCommand(CommandType.LevelHorizon, Index, f0: strength);

    public void BoostForward(float dv) =>
        SharedBridge.Instance.SendCommand(CommandType.BoostFwd, Index, f0: dv);

    public void ScaleVelocity(float factor, bool includeY = false) =>
        SharedBridge.Instance.SendCommand(CommandType.ScaleVel, Index, flags: includeY ? 1u : 0u, f0: factor);
}

/// <summary>Player car static API (telemetry, impulses, and continuous physics/input overrides).</summary>
public static unsafe class Car
{
    private static readonly CarHandle _player = new(-1);

    public static bool Exists => _player.Exists;
    public static string Model => _player.Model;
    public static string Name => _player.Name;

    public static Vec3 Pos { get => _player.Pos; set => _player.Pos = value; }
    public static Vec3 Vel { get => _player.Vel; set => _player.Vel = value; }
    public static Vec3 AngVel { get => _player.AngVel; set => _player.AngVel = value; }
    public static Vec3 Forward => _player.Forward;
    public static Vec3 Right => _player.Right;
    public static Vec3 Up => _player.Up;

    public static float Speed => _player.Speed;
    public static float SpeedMps => _player.SpeedMps;
    public static float SpeedKmh => _player.SpeedKmh;
    public static float SpeedMph => _player.SpeedMph;
    public static float Distance => _player.Distance;
    public static Vec3 Accel => _player.Accel;
    public static Vec3 GForce => _player.GForce;
    public static float Rpm => _player.Rpm;
    public static float MaxRpm => _player.MaxRpm;
    public static int Gear => _player.Gear;
    public static string GearName => _player.GearName;
    public static float Mass { get => _player.Mass; set => _player.Mass = value; }

    public static float Throttle => _player.Throttle;
    public static float Brake => _player.Brake;
    public static float Steer => _player.Steer;
    public static float Clutch => _player.Clutch;
    public static bool WheelSpin => _player.WheelSpin;
    public static int TireCompound => _player.TireCompound;
    public static int RaceStatus => _player.RaceStatus;

    public static void Jump(float power = 8.0f, float lift = 0.05f) => _player.Jump(power, lift);
    public static void AddVelocity(Vec3 delta) => _player.AddVelocity(delta);
    public static void AddVelocity(float x, float y, float z) => _player.AddVelocity(x, y, z);
    public static void AddPos(Vec3 delta) => _player.AddPos(delta);
    public static void Teleport(Vec3 pos, bool stop = false) => _player.Teleport(pos, stop);
    public static void Stop() => _player.Stop();
    public static void Spin(Vec3 angVel) => _player.Spin(angVel);
    public static void LevelHorizon(float strength = 8.0f) => _player.LevelHorizon(strength);
    public static void BoostForward(float dv) => _player.BoostForward(dv);
    public static void ScaleVelocity(float factor, bool includeY = false) => _player.ScaleVelocity(factor, includeY);

    public static float? Gravity
    {
        get
        {
            var cl = SharedBridge.Instance.GetSlot();
            return (cl != null && cl->HasGravity != 0) ? cl->Gravity : null;
        }
        set
        {
            var cl = SharedBridge.Instance.GetSlot();
            if (cl == null) return;
            if (!value.HasValue) { cl->HasGravity = 0; cl->Gravity = 1f; }
            else { cl->Gravity = value.Value; cl->HasGravity = 1; }
        }
    }

    public static bool Noclip
    {
        get
        {
            var cl = SharedBridge.Instance.GetSlot();
            return cl != null && cl->HasNoclip != 0 && cl->Noclip != 0;
        }
        set
        {
            var cl = SharedBridge.Instance.GetSlot();
            if (cl == null) return;
            cl->Noclip = value ? (byte)1 : (byte)0;
            cl->HasNoclip = 1;
        }
    }

    public static void ClearNoclip()
    {
        var cl = SharedBridge.Instance.GetSlot();
        if (cl != null) { cl->HasNoclip = 0; cl->Noclip = 0; }
    }

    public static bool Freeze
    {
        get
        {
            var cl = SharedBridge.Instance.GetSlot();
            return cl != null && cl->HasFreeze != 0 && cl->Freeze != 0;
        }
        set
        {
            var cl = SharedBridge.Instance.GetSlot();
            if (cl == null) return;
            cl->Freeze = value ? (byte)1 : (byte)0;
            cl->HasFreeze = 1;
        }
    }

    public static Vec3? AccelForce
    {
        get
        {
            var cl = SharedBridge.Instance.GetSlot();
            return (cl != null && cl->HasAccel != 0) ? new Vec3(cl->Accel[0], cl->Accel[1], cl->Accel[2]) : null;
        }
        set
        {
            var cl = SharedBridge.Instance.GetSlot();
            if (cl == null) return;
            if (!value.HasValue) { cl->HasAccel = 0; cl->Accel[0] = cl->Accel[1] = cl->Accel[2] = 0f; }
            else { cl->Accel[0] = value.Value.X; cl->Accel[1] = value.Value.Y; cl->Accel[2] = value.Value.Z; cl->HasAccel = 1; }
        }
    }

    public static void SetVelocityOverride(Vec3? vel, bool noclipStep = false)
    {
        var cl = SharedBridge.Instance.GetSlot();
        if (cl == null) return;
        if (!vel.HasValue)
        {
            cl->HasVelOverride = 0;
            cl->VelNoclipStep = 0;
        }
        else
        {
            cl->VelOverride[0] = vel.Value.X;
            cl->VelOverride[1] = vel.Value.Y;
            cl->VelOverride[2] = vel.Value.Z;
            cl->VelNoclipStep = noclipStep ? (byte)1 : (byte)0;
            cl->HasVelOverride = 1;
        }
    }

    public static Vec3? AngularVelocityOverride
    {
        get
        {
            var cl = SharedBridge.Instance.GetSlot();
            return (cl != null && cl->HasAngVelOverride != 0) ? new Vec3(cl->AngVelOverride[0], cl->AngVelOverride[1], cl->AngVelOverride[2]) : null;
        }
        set
        {
            var cl = SharedBridge.Instance.GetSlot();
            if (cl == null) return;
            if (!value.HasValue) { cl->HasAngVelOverride = 0; }
            else { cl->AngVelOverride[0] = value.Value.X; cl->AngVelOverride[1] = value.Value.Y; cl->AngVelOverride[2] = value.Value.Z; cl->HasAngVelOverride = 1; }
        }
    }

    public static void SetThrottle(float? value)
    {
        var cl = SharedBridge.Instance.GetSlot();
        if (cl == null) return;
        if (!value.HasValue) cl->HasThrottle = 0;
        else { cl->Throttle = Math.Clamp(value.Value, 0f, 1f); cl->HasThrottle = 1; }
    }

    public static void SetBrake(float? value)
    {
        var cl = SharedBridge.Instance.GetSlot();
        if (cl == null) return;
        if (!value.HasValue) cl->HasBrake = 0;
        else { cl->Brake = Math.Clamp(value.Value, 0f, 1f); cl->HasBrake = 1; }
    }

    public static void SetSteer(float? value)
    {
        var cl = SharedBridge.Instance.GetSlot();
        if (cl == null) return;
        if (!value.HasValue) cl->HasSteer = 0;
        else { cl->Steer = Math.Clamp(value.Value, -1f, 1f); cl->HasSteer = 1; }
    }

    public static void SetClutch(float? value)
    {
        var cl = SharedBridge.Instance.GetSlot();
        if (cl == null) return;
        if (!value.HasValue) cl->HasClutch = 0;
        else { cl->Clutch = Math.Clamp(value.Value, 0f, 1f); cl->HasClutch = 1; }
    }

    public static void ResetOverrides()
    {
        var cl = SharedBridge.Instance.GetSlot();
        if (cl == null) return;
        cl->HasGravity = 0;
        cl->GravityAll = 0;
        cl->HasNoclip = 0;
        cl->HasFreeze = 0;
        cl->HasThrottle = 0;
        cl->HasBrake = 0;
        cl->HasSteer = 0;
        cl->HasClutch = 0;
        cl->HasAccel = 0;
        cl->HasVelOverride = 0;
        cl->HasAngVelOverride = 0;
        cl->VelNoclipStep = 0;
    }
}

/// <summary>Access all active vehicles in the race (player + AI opponents).</summary>
public static unsafe class Cars
{
    public static int Count => SharedBridge.Instance.ReadCars(out _);

    public static float? Gravity
    {
        get
        {
            var cl = SharedBridge.Instance.GetSlot();
            return (cl != null && cl->HasGravity != 0 && cl->GravityAll != 0) ? cl->Gravity : null;
        }
        set
        {
            var cl = SharedBridge.Instance.GetSlot();
            if (cl == null) return;
            if (!value.HasValue) { cl->HasGravity = 0; cl->GravityAll = 0; cl->Gravity = 1f; }
            else { cl->Gravity = value.Value; cl->GravityAll = 1; cl->HasGravity = 1; }
        }
    }

    public static List<CarHandle> All()
    {
        int cnt = SharedBridge.Instance.ReadCars(out var raw);
        var list = new List<CarHandle>(cnt);
        for (int i = 0; i < cnt; i++)
        {
            if (raw[i].Valid != 0) list.Add(new CarHandle(i));
        }
        return list;
    }

    public static List<CarHandle> Ai()
    {
        int cnt = SharedBridge.Instance.ReadCars(out var raw);
        var list = new List<CarHandle>(cnt);
        for (int i = 0; i < cnt; i++)
        {
            if (raw[i].Valid != 0 && raw[i].IsPlayer == 0) list.Add(new CarHandle(i));
        }
        return list;
    }

    public static void JumpAll(float power = 10.0f, float lift = 0.05f) =>
        SharedBridge.Instance.SendCommand(CommandType.Jump, -2, f0: power, f1: lift);

    public static void ImpulseAll(Vec3 delta) =>
        SharedBridge.Instance.SendCommand(CommandType.AddVel, -2, f0: delta.X, f1: delta.Y, f2: delta.Z);
}
