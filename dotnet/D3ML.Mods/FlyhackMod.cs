using D3ML;

namespace D3ML.Mods;

public class FlyhackMod : ModSystem
{
    private const float FlySpeed = 35.0f;
    private const float BoostMult = 2.5f;
    private const float SlowMult = 0.35f;
    private const float TurnSpeedDeg = 90.0f;
    private const float RollSpeedDeg = 90.0f;
    private const bool UseNoclip = true;
    private const bool LockChaseCamera = true;
    private const float Deg2Rad = MathF.PI / 180.0f;

    private bool _flying;

    public override void OnLoad()
    {
        Game.Log("FlyhackMod ready! Press [F3] or [DPad Up] to toggle.");
    }

    public override void Update(float deltaTime)
    {
        if (!Game.InRace())
        {
            if (_flying)
                DisableFlight(snapCamera: false);
            return;
        }

        if (Key.Pressed(Key.F3) || Pad.Pressed(Pad.DPadUp))
        {
            if (_flying)
                DisableFlight(snapCamera: true);
            else
                EnableFlight();
        }

        if (_flying)
            UpdateFlight();
    }

    public override void OnUnload()
    {
        if (_flying)
            DisableFlight(snapCamera: false);
    }

    private void EnableFlight()
    {
        _flying = true;
        Car.Noclip = UseNoclip;
        Game.LockCamera = LockChaseCamera;
        ApplyFlight(Vec3.Zero, Vec3.Zero);
        Game.Log("Flyhack ON (WASD fly, Space/Ctrl up/down, Arrows/QE rotate, R level)");
    }

    private void DisableFlight(bool snapCamera)
    {
        _flying = false;
        Car.SetVelocityOverride(null);
        Car.AngularVelocityOverride = null;
        Car.Noclip = false;
        Game.LockCamera = null;
        if (snapCamera)
        {
            Car.Vel = new Vec3(0f, -1f, 0f);
            Game.SnapCamera();
            Game.Log("Flyhack OFF");
        }
    }

    private static void ApplyFlight(Vec3 vel, Vec3 angVel)
    {
        Car.SetVelocityOverride(vel, noclipStep: UseNoclip);
        Car.AngularVelocityOverride = angVel;
    }

    private void UpdateFlight()
    {
        float fwdIn = (Key.Held(Key.W) ? 1f : 0f) - (Key.Held(Key.S) ? 1f : 0f);
        float strafeIn = (Key.Held(Key.D) ? 1f : 0f) - (Key.Held(Key.A) ? 1f : 0f);
        float vertIn = (Key.Held(Key.Space) ? 1f : 0f) - ((Key.Held(Key.LCtrl) || Key.Held(Key.C)) ? 1f : 0f);

        float yawIn = (Key.Held(Key.Left) ? 1f : 0f) - (Key.Held(Key.Right) ? 1f : 0f);
        float pitchIn = (Key.Held(Key.Up) ? 1f : 0f) - (Key.Held(Key.Down) ? 1f : 0f);
        float rollIn = (Key.Held(Key.Q) ? 1f : 0f) - (Key.Held(Key.E) ? 1f : 0f);
        bool level = Key.Held(Key.R) || Key.Held(Key.Num5);

        yawIn += (Key.Held(Key.Num4) ? 1f : 0f) - (Key.Held(Key.Num6) ? 1f : 0f);
        pitchIn += (Key.Held(Key.Num8) ? 1f : 0f) - (Key.Held(Key.Num2) ? 1f : 0f);
        rollIn += (Key.Held(Key.Num7) ? 1f : 0f) - (Key.Held(Key.Num9) ? 1f : 0f);

        bool boost = Key.Held(Key.LShift);
        bool slow = Key.Held(Key.LAlt);

        if (Pad.Connected)
        {
            var (lx, ly) = Pad.LeftStick;
            var (rx, ry) = Pad.RightStick;
            strafeIn += lx;
            fwdIn += ly;
            yawIn -= rx;
            pitchIn += ry;
            vertIn += Pad.RT - Pad.LT;
            if (Pad.Held(Pad.LB)) rollIn += 1f;
            if (Pad.Held(Pad.RB)) rollIn -= 1f;
            boost |= Pad.Held(Pad.A);
            slow |= Pad.Held(Pad.B);
            level |= Pad.Held(Pad.X);
        }

        fwdIn = Math.Clamp(fwdIn, -1f, 1f);
        strafeIn = Math.Clamp(strafeIn, -1f, 1f);
        vertIn = Math.Clamp(vertIn, -1f, 1f);
        yawIn = Math.Clamp(yawIn, -1f, 1f);
        pitchIn = Math.Clamp(pitchIn, -1f, 1f);
        rollIn = Math.Clamp(rollIn, -1f, 1f);

        Vec3 fwd = Car.Forward;
        Vec3 right = Car.Right;
        Vec3 up = Car.Up;
        Vec3 moveDir = fwd * fwdIn + right * strafeIn + Vec3.Up * vertIn;

        float speed = FlySpeed * (boost ? BoostMult : 1f) * (slow ? SlowMult : 1f);
        Vec3 targetVel = moveDir.Length > 0.001f ? moveDir.Normalized() * speed : Vec3.Zero;

        Vec3 targetAng;
        if (level)
        {
            Vec3 tiltAxis = up.Cross(Vec3.Up);
            float tilt = tiltAxis.Length;
            targetAng = tilt > 0.005f ? tiltAxis.Normalized() * MathF.Min(tilt * 6f, 5f) : Vec3.Zero;
        }
        else
        {
            float turnRad = TurnSpeedDeg * Deg2Rad;
            float rollRad = RollSpeedDeg * Deg2Rad;
            targetAng = up * (yawIn * turnRad) + right * (pitchIn * turnRad) + fwd * (rollIn * rollRad);
        }

        ApplyFlight(targetVel, targetAng);
        DrawHud(targetVel.Length * 3.6f);
    }

    private static void DrawHud(float speedKmh)
    {
        var (sw, _) = Game.ScreenSize;
        string label = $"FLYHACK ON | {speedKmh:0} KM/H | WASD+SPACE/CTRL | ARROWS/QE | [R] LEVEL";
        Overlay.Rect(sw * 0.5f - 265f, 16f, 530f, 26f, Color.DarkBg);
        Overlay.Frame(sw * 0.5f - 265f, 16f, 530f, 26f, Color.Cyan, 1f);
        Overlay.Text(sw * 0.5f - 252f, 22f, label, Color.Cyan, 2f);
    }
}
