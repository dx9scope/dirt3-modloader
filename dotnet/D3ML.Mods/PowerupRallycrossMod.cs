using System.Globalization;
using System.Text;
using D3ML;

namespace D3ML.Mods;

public enum PowerupType
{
    None = 0,
    Turbo = 1,
    Missile = 2,
    Shockwave = 3,
    Emp = 4,
    Shield = 5,
    Mine = 6,
    JumpJet = 7,
}

public class PowerupRallycrossMod : ModSystem
{
    private const int PowerupRxSrDisciplineId = 10;
    private const float RowSpacingMeters = 155.0f;
    private const float PadLateralOffset = 2.2f;
    private const float PadHoverHeight = 0.95f;
    private const float PadPickupRadius = 3.6f;
    private const float PadRespawnSeconds = 8.0f;
    private const int MaxRenderedPads = 10;

    private enum OverrideMode
    {
        Auto = 0,
        ForceOn = 1,
        ForceOff = 2,
    }

    public sealed class SplinePoint
    {
        public Vec3 Pos;
        public Vec3 Forward;
        public Vec3 Right;
        public float Dist;
    }

    private sealed class PowerupPad
    {
        public int RowId;
        public Vec3 Pos;
        public PowerupType Type;
        public float RespawnTimer;
        public float Phase;
    }

    private sealed class ActiveMissile
    {
        public int OwnerIdx;
        public int TargetIdx;
        public Vec3 Pos;
        public Vec3 Vel;
        public float Life;
        public float WarnTimer;
    }

    private sealed class ActiveMine
    {
        public int OwnerIdx;
        public Vec3 Pos;
        public float ArmTimer;
        public float Life;
        public float Phase;
    }

    private sealed class ShockRing
    {
        public Vec3 Center;
        public float Radius;
        public float MaxRadius;
        public float Age;
        public float Duration;
        public uint Color;
    }

    private sealed class LightningArc
    {
        public Vec3 Start;
        public Vec3 End;
        public float Age;
        public float Duration;
        public uint Color;
    }

    private sealed class CarRuntime
    {
        public float TurboTimer;
        public float ShieldTimer;
        public float EmpTimer;
        public float BaseMass;
        public bool MassBoosted;
        public float EmpWobbleSign = 1f;
        public PowerupType AiHeld = PowerupType.None;
        public float AiDecisionTimer = 1.8f;
        public float ForwardSign = 1f;
        public float CalibSum;
        public float CalibTime;
        public bool Calibrated;
    }

    private sealed class ToastMessage
    {
        public string Text = string.Empty;
        public uint Color;
        public float Timer;
    }

    private OverrideMode _overrideMode = OverrideMode.Auto;
    private bool _activeThisRace;
    private bool _wasInRace;
    private float _animTime;
    private float _modeToastTimer;
    private string _modeToastText = string.Empty;

    private uint _loadedTrackSeq;
    private readonly List<SplinePoint> _spline = new();
    private float _splineTotalDist;
    private float _startGateDist;
    private float _finishGateDist;
    private bool _hasSpline;

    private readonly List<PowerupPad> _pads = new();
    private readonly List<ActiveMissile> _missiles = new();
    private readonly List<ActiveMine> _mines = new();
    private readonly List<ShockRing> _rings = new();
    private readonly List<LightningArc> _arcs = new();
    private readonly List<ToastMessage> _toasts = new();
    private readonly Dictionary<int, CarRuntime> _carState = new();

    private PowerupType _primarySlot = PowerupType.None;
    private PowerupType _backupSlot = PowerupType.None;
    private float _flashAlpha;
    private uint _flashColor;
    private float _incomingWarnTimer;

    private Vec3 _fallbackLastRowPos;
    private int _fallbackRowCounter;
    private ulong _lastPhysicsSeq;
    private float _physStaleTimer;
    private readonly Random _rng = new(1337);

    public override void OnLoad()
    {
        Game.Log("PowerupRallycrossMod ready! Select POWERUP RALLYCROSS in Single Race or press [F7] / [DPad Down] anytime.");
    }

    public override void OnRaceStart()
    {
        ResetRaceState();
        TryLoadSplineFromBridge();
    }

    public override void OnRaceEnd()
    {
        RestoreAllModifiedMasses();
        ResetRaceState();
    }

    public override void OnUnload()
    {
        RestoreAllModifiedMasses();
    }

    public override void Update(float deltaTime)
    {
        float dt = Math.Clamp(deltaTime, 0.0005f, 0.1f);
        _animTime += dt;

        if (Key.Pressed(Key.F7) || Pad.Pressed(Pad.DPadDown))
        {
            _overrideMode = (OverrideMode)(((int)_overrideMode + 1) % 3);
            _modeToastText = _overrideMode switch
            {
                OverrideMode.Auto => "POWERUP RX: AUTO (MODE DETECT)",
                OverrideMode.ForceOn => "POWERUP RX: FORCE ON (ALL MODES)",
                OverrideMode.ForceOff => "POWERUP RX: DISABLED",
                _ => "POWERUP RX",
            };
            _modeToastTimer = 2.6f;
            if (!IsModeEnabled())
                RestoreAllModifiedMasses();
        }

        if (_modeToastTimer > 0f)
        {
            _modeToastTimer = MathF.Max(0f, _modeToastTimer - dt);
            DrawModeToast();
        }

        bool inRace = Game.InRace();
        if (!inRace)
        {
            if (_wasInRace)
            {
                RestoreAllModifiedMasses();
                ResetRaceState();
            }
            _wasInRace = false;
            return;
        }
        _wasInRace = true;

        _activeThisRace = IsModeEnabled();
        if (!_activeThisRace)
            return;

        // Auto-hide HUD and 3D powerups while the game is paused (physics stops advancing)
        ulong pseq = Game.PhysicsFrame;
        if (pseq != _lastPhysicsSeq)
        {
            _lastPhysicsSeq = pseq;
            _physStaleTimer = 0f;
        }
        else
        {
            _physStaleTimer += dt;
        }
        if (_physStaleTimer > 0.15f)
            return;

        uint seq = Game.TrackLoadSeq;
        if (seq != 0 && seq != _loadedTrackSeq)
            TryLoadSplineFromBridge();

        var cars = Cars.All();
        if (cars.Count == 0)
            return;

        CarHandle? player = cars.FirstOrDefault(c => c.IsPlayer) ?? cars[0];

        foreach (var car in cars)
        {
            var rt = GetOrCreateRuntime(car.Index);
            CalibrateForwardSign(car, rt);
            UpdateCarEffects(car, rt, dt);
        }

        if (!_hasSpline)
            UpdateFallbackPads(player);

        UpdatePadsAndPickups(cars, dt);
        HandlePlayerInput(player, cars);
        UpdateAiDecisions(cars, dt);
        UpdateMissiles(cars, dt);
        UpdateMines(cars, dt);
        UpdateVisualEffects(dt);

        DrawWorldEntities(player, cars);
        DrawHud(player, cars);
    }

    private bool IsModeEnabled()
    {
        return _overrideMode switch
        {
            OverrideMode.ForceOn => true,
            OverrideMode.ForceOff => false,
            _ => Game.SrDisciplineId == PowerupRxSrDisciplineId,
        };
    }

    private void ResetRaceState()
    {
        _pads.Clear();
        _missiles.Clear();
        _mines.Clear();
        _rings.Clear();
        _arcs.Clear();
        _toasts.Clear();
        _carState.Clear();
        _primarySlot = PowerupType.None;
        _backupSlot = PowerupType.None;
        _flashAlpha = 0f;
        _incomingWarnTimer = 0f;
        _fallbackLastRowPos = Vec3.Zero;
        _fallbackRowCounter = 0;
        _physStaleTimer = 0f;
        _lastPhysicsSeq = Game.PhysicsFrame;
        if (_hasSpline)
            GeneratePadsFromSpline();
    }

    private void RestoreAllModifiedMasses()
    {
        foreach (var kv in _carState)
        {
            if (kv.Value.MassBoosted && kv.Value.BaseMass > 10f)
            {
                var handle = new CarHandle(kv.Key);
                if (handle.Exists)
                    handle.Mass = kv.Value.BaseMass;
                kv.Value.MassBoosted = false;
            }
        }
    }

    private CarRuntime GetOrCreateRuntime(int idx)
    {
        if (!_carState.TryGetValue(idx, out var rt))
        {
            rt = new CarRuntime();
            _carState[idx] = rt;
        }
        return rt;
    }

    private static void CalibrateForwardSign(CarHandle car, CarRuntime rt)
    {
        if (rt.Calibrated || MathF.Abs(car.SpeedMps) <= 7.0f) return;
        Vec3 vel = car.Vel;
        float len = vel.Length;
        if (len <= 7.0f) return;

        rt.CalibSum += vel.Dot(car.Forward) / len;
        rt.CalibTime += 1f;
        if (rt.CalibTime >= 8f)
        {
            rt.ForwardSign = (rt.CalibSum / rt.CalibTime) < -0.3f ? -1f : 1f;
            rt.Calibrated = true;
        }
    }

    private static Vec3 GetCarMoveForward(CarHandle car, CarRuntime rt)
    {
        return (car.Forward * rt.ForwardSign).Normalized(Vec3.Forward);
    }

    private void TryLoadSplineFromBridge()
    {
        _loadedTrackSeq = Game.TrackLoadSeq;
        string rawPath = Game.TrackProgressPath;
        _hasSpline = false;
        _spline.Clear();
        _pads.Clear();

        if (string.IsNullOrWhiteSpace(rawPath))
            return;

        string? resolved = ResolveTrackPath(rawPath, Game.GameDir);
        if (resolved == null || !File.Exists(resolved))
            return;

        try
        {
            byte[] bytes = File.ReadAllBytes(resolved);
            if (ParseProgressTrackBxml(bytes, _spline, out float totalDist, out float startDist, out float finishDist)
                && _spline.Count >= 10)
            {
                _splineTotalDist = totalDist;
                _startGateDist = startDist;
                _finishGateDist = finishDist;
                _hasSpline = true;
                GeneratePadsFromSpline();
                AddToast($"TRACK LOADED: {_pads.Count} POWERUP PADS", Color.Cyan);
            }
        }
        catch (Exception ex)
        {
            Game.Warn($"[PowerupRX] Failed to parse '{resolved}': {ex.Message}");
        }
    }

    private static string? ResolveTrackPath(string rawPath, string gameDir)
    {
        string norm = rawPath.Replace('/', Path.DirectorySeparatorChar);
        if (File.Exists(norm)) return norm;
        if (!string.IsNullOrWhiteSpace(gameDir))
        {
            string combined = Path.Combine(gameDir, norm.TrimStart(Path.DirectorySeparatorChar));
            if (File.Exists(combined)) return combined;
        }
        return null;
    }

    private void GeneratePadsFromSpline()
    {
        _pads.Clear();
        if (_spline.Count < 4) return;

        float firstDist = MathF.Max(110f, _startGateDist + 95f);
        float lastDist = MathF.Min(_splineTotalDist - 90f, (_finishGateDist > firstDist ? _finishGateDist : _splineTotalDist) - 110f);
        if (lastDist <= firstDist) lastDist = _splineTotalDist - 80f;

        int rowIdx = 0;
        for (float d = firstDist; d <= lastDist; d += RowSpacingMeters)
        {
            SplinePoint sp = SampleSplineAtDistance(d);
            PowerupType[] rowTypes = PickRowTriplet(rowIdx);
            float[] offsets = { -PadLateralOffset, 0f, PadLateralOffset };
            for (int lane = 0; lane < 3; lane++)
            {
                Vec3 pos = sp.Pos + sp.Right * offsets[lane] + Vec3.Up * PadHoverHeight;
                _pads.Add(new PowerupPad
                {
                    RowId = rowIdx,
                    Pos = pos,
                    Type = rowTypes[lane],
                    RespawnTimer = 0f,
                    Phase = (rowIdx * 1.1f) + lane * 0.8f,
                });
            }
            rowIdx++;
        }
    }

    private PowerupType[] PickRowTriplet(int rowIdx)
    {
        // Diverse 3-lane mix: offensive, speed/jump, defensive/trap
        PowerupType[][] presets =
        [
            [PowerupType.Turbo, PowerupType.Missile, PowerupType.Shield],
            [PowerupType.Emp, PowerupType.Turbo, PowerupType.Mine],
            [PowerupType.Shockwave, PowerupType.JumpJet, PowerupType.Missile],
            [PowerupType.Shield, PowerupType.Emp, PowerupType.Turbo],
            [PowerupType.Mine, PowerupType.Shockwave, PowerupType.JumpJet],
        ];
        return presets[rowIdx % presets.Length];
    }

    private SplinePoint SampleSplineAtDistance(float dist)
    {
        if (_spline.Count == 0) return new SplinePoint();
        if (dist <= _spline[0].Dist) return _spline[0];
        if (dist >= _spline[^1].Dist) return _spline[^1];

        int lo = 0, hi = _spline.Count - 1;
        while (lo + 1 < hi)
        {
            int mid = (lo + hi) >> 1;
            if (_spline[mid].Dist <= dist) lo = mid;
            else hi = mid;
        }
        var a = _spline[lo];
        var b = _spline[hi];
        float span = MathF.Max(0.001f, b.Dist - a.Dist);
        float t = Math.Clamp((dist - a.Dist) / span, 0f, 1f);
        Vec3 fwd = a.Forward.Lerp(b.Forward, t).Normalized(Vec3.Forward);
        Vec3 right = new Vec3(fwd.Z, 0f, -fwd.X).Normalized(Vec3.Right);
        return new SplinePoint
        {
            Pos = a.Pos.Lerp(b.Pos, t),
            Forward = fwd,
            Right = right,
            Dist = dist,
        };
    }

    private void UpdateFallbackPads(CarHandle player)
    {
        if (_fallbackLastRowPos == Vec3.Zero)
        {
            _fallbackLastRowPos = player.Pos;
            SpawnFallbackRowAhead(player, 75f);
            return;
        }
        float moved = (player.Pos - _fallbackLastRowPos).Flat().Length;
        if (moved >= 120f)
        {
            _fallbackLastRowPos = player.Pos;
            SpawnFallbackRowAhead(player, 85f);
            if (_pads.Count > 30)
                _pads.RemoveRange(0, _pads.Count - 30);
        }
    }

    private void SpawnFallbackRowAhead(CarHandle player, float aheadMeters)
    {
        var rt = GetOrCreateRuntime(player.Index);
        Vec3 fwd = GetCarMoveForward(player, rt).Flat().Normalized(Vec3.Forward);
        Vec3 right = new Vec3(fwd.Z, 0f, -fwd.X).Normalized(Vec3.Right);
        Vec3 center = player.Pos + fwd * aheadMeters + Vec3.Up * PadHoverHeight;
        PowerupType[] rowTypes = PickRowTriplet(_fallbackRowCounter++);
        float[] offsets = { -PadLateralOffset, 0f, PadLateralOffset };
        for (int i = 0; i < 3; i++)
        {
            _pads.Add(new PowerupPad
            {
                RowId = _fallbackRowCounter,
                Pos = center + right * offsets[i],
                Type = rowTypes[i],
                Phase = i * 0.9f,
            });
        }
    }

    private void UpdatePadsAndPickups(List<CarHandle> cars, float dt)
    {
        for (int i = 0; i < _pads.Count; i++)
        {
            var pad = _pads[i];
            if (pad.RespawnTimer > 0f)
            {
                pad.RespawnTimer = MathF.Max(0f, pad.RespawnTimer - dt);
                continue;
            }

            foreach (var car in cars)
            {
                Vec3 d = car.Pos - pad.Pos;
                if (d.X * d.X + d.Z * d.Z <= PadPickupRadius * PadPickupRadius && MathF.Abs(d.Y) <= 3.5f)
                {
                    pad.RespawnTimer = PadRespawnSeconds;
                    // Also trigger cooldown on sibling pads in same row for clean single-pick-per-row feel for that instant
                    OnCarPickedPad(car, pad.Type);
                    break;
                }
            }
        }
    }

    private void OnCarPickedPad(CarHandle car, PowerupType type)
    {
        if (car.IsPlayer)
        {
            if (_primarySlot == PowerupType.None)
                _primarySlot = type;
            else if (_backupSlot == PowerupType.None)
                _backupSlot = type;
            else
                _backupSlot = type;

            TriggerFlash(GetPowerupColor(type), 0.35f);
            AddToast($"+ {GetPowerupName(type)}", GetPowerupColor(type));
        }
        else
        {
            var rt = GetOrCreateRuntime(car.Index);
            if (rt.AiHeld == PowerupType.None)
            {
                rt.AiHeld = type;
                rt.AiDecisionTimer = 1.2f + (float)_rng.NextDouble() * 2.2f;
            }
        }
    }

    private void HandlePlayerInput(CarHandle player, List<CarHandle> cars)
    {
        if (Key.Pressed(Key.Q) || Pad.Pressed(Pad.LB))
        {
            (_primarySlot, _backupSlot) = (_backupSlot, _primarySlot);
        }

        if (Key.Pressed(Key.E) || Key.Pressed(Key.Space) || Pad.Pressed(Pad.RB) || Pad.Pressed(Pad.X))
        {
            if (_primarySlot != PowerupType.None)
            {
                PowerupType useType = _primarySlot;
                _primarySlot = _backupSlot;
                _backupSlot = PowerupType.None;
                ActivatePowerup(player, cars, useType);
            }
        }
    }

    private void UpdateAiDecisions(List<CarHandle> cars, float dt)
    {
        foreach (var car in cars)
        {
            if (car.IsPlayer) continue;
            var rt = GetOrCreateRuntime(car.Index);
            if (rt.AiHeld == PowerupType.None) continue;

            rt.AiDecisionTimer -= dt;
            if (rt.AiDecisionTimer > 0f) continue;

            bool shouldFire = false;
            switch (rt.AiHeld)
            {
                case PowerupType.Turbo:
                    shouldFire = car.SpeedMps > 12f && MathF.Abs(car.Steer) < 0.35f;
                    break;
                case PowerupType.Missile:
                case PowerupType.Emp:
                    shouldFire = FindTargetAhead(car, rt, cars, 120f) != null;
                    break;
                case PowerupType.Shockwave:
                    shouldFire = cars.Any(o => o.Index != car.Index && o.Pos.DistanceTo(car.Pos) < 18f);
                    break;
                case PowerupType.Mine:
                    shouldFire = cars.Any(o => o.Index != car.Index && o.Pos.DistanceTo(car.Pos) < 35f);
                    break;
                case PowerupType.Shield:
                case PowerupType.JumpJet:
                    shouldFire = car.SpeedMps > 10f;
                    break;
            }

            if (shouldFire)
            {
                PowerupType fired = rt.AiHeld;
                rt.AiHeld = PowerupType.None;
                ActivatePowerup(car, cars, fired);
            }
            else
            {
                rt.AiDecisionTimer = 0.6f;
            }
        }
    }

    private void ActivatePowerup(CarHandle user, List<CarHandle> cars, PowerupType type)
    {
        var rt = GetOrCreateRuntime(user.Index);
        Vec3 fwd = GetCarMoveForward(user, rt);

        switch (type)
        {
            case PowerupType.Turbo:
                rt.TurboTimer = 2.6f;
                rt.EmpTimer = 0f;
                user.AddVelocity(fwd * 5.0f);
                if (user.IsPlayer)
                {
                    TriggerFlash(Color.Cyan, 0.55f);
                    AddToast("TURBO OVERDRIVE!", Color.Cyan);
                }
                break;

            case PowerupType.Missile:
            {
                CarHandle? target = FindTargetAhead(user, rt, cars, 145f);
                Vec3 startPos = user.Pos + fwd * 3.8f + Vec3.Up * 1.1f;
                Vec3 launchVel = fwd * MathF.Max(65f, user.SpeedMps + 45f);
                _missiles.Add(new ActiveMissile
                {
                    OwnerIdx = user.Index,
                    TargetIdx = target?.Index ?? -1,
                    Pos = startPos,
                    Vel = launchVel,
                    Life = 4.2f,
                    WarnTimer = (target != null && target.IsPlayer) ? 1.1f : 0f,
                });
                if (user.IsPlayer)
                    AddToast(target != null ? $"MISSILE LOCKED -> {ShortName(target)}" : "MISSILE FIRED!", Color.Red);
                else if (target != null && target.IsPlayer)
                    _incomingWarnTimer = 1.25f;
                break;
            }

            case PowerupType.Shockwave:
            {
                _rings.Add(new ShockRing
                {
                    Center = user.Pos + Vec3.Up * 0.5f,
                    Radius = 2f,
                    MaxRadius = 26f,
                    Duration = 0.55f,
                    Color = Color.Yellow,
                });

                int hits = 0;
                foreach (var other in cars)
                {
                    if (other.Index == user.Index) continue;
                    Vec3 diff = other.Pos - user.Pos;
                    float dist = diff.Length;
                    if (dist <= 26f && dist > 0.1f)
                    {
                        var ort = GetOrCreateRuntime(other.Index);
                        if (ort.ShieldTimer > 0f)
                        {
                            ort.ShieldTimer = 0f;
                            if (other.IsPlayer) AddToast("SHIELD BLOCKED SHOCKWAVE!", Color.Green);
                            continue;
                        }
                        Vec3 push = diff.Flat().Normalized(Vec3.Right) * 16.0f + Vec3.Up * 5.5f;
                        other.AddVelocity(push);
                        other.Spin(new Vec3(0f, ((_rng.Next(2) == 0) ? 1f : -1f) * 3.8f, 0f));
                        hits++;
                    }
                }

                // Clear nearby enemy mines
                _mines.RemoveAll(m => m.OwnerIdx != user.Index && m.Pos.DistanceTo(user.Pos) <= 26f);

                if (user.IsPlayer)
                {
                    TriggerFlash(Color.Yellow, 0.45f);
                    AddToast(hits > 0 ? $"SHOCKWAVE HIT {hits} RIVAL(S)!" : "SHOCKWAVE BLAST!", Color.Yellow);
                }
                break;
            }

            case PowerupType.Emp:
            {
                int struck = 0;
                foreach (var other in cars
                    .Where(c => c.Index != user.Index)
                    .OrderBy(c => c.Pos.DistanceTo(user.Pos)))
                {
                    Vec3 toOther = other.Pos - user.Pos;
                    float dist = toOther.Length;
                    if (dist > 65f || dist < 1f) continue;
                    if (toOther.Normalized().Dot(fwd) < 0.25f) continue;

                    _arcs.Add(new LightningArc
                    {
                        Start = user.Pos + Vec3.Up * 1.2f,
                        End = other.Pos + Vec3.Up * 1.0f,
                        Duration = 0.65f,
                        Color = Color.Magenta,
                    });

                    var ort = GetOrCreateRuntime(other.Index);
                    if (ort.ShieldTimer > 0f)
                    {
                        ort.ShieldTimer = 0f;
                        if (other.IsPlayer) AddToast("SHIELD ABSORBED EMP!", Color.Green);
                    }
                    else
                    {
                        ort.EmpTimer = 3.0f;
                        ort.EmpWobbleSign = (_rng.Next(2) == 0) ? 1f : -1f;
                        other.ScaleVelocity(0.72f);
                        if (other.IsPlayer)
                        {
                            TriggerFlash(Color.Magenta, 0.6f);
                            AddToast("HIT BY EMP!", Color.Magenta);
                        }
                    }
                    struck++;
                    if (struck >= 2) break;
                }
                if (user.IsPlayer)
                    AddToast(struck > 0 ? $"EMP ZAPPED {struck} RIVAL(S)!" : "EMP PULSE (NO TARGET)", Color.Magenta);
                break;
            }

            case PowerupType.Shield:
                rt.ShieldTimer = 5.5f;
                if (!rt.MassBoosted)
                {
                    float m = user.Mass;
                    if (m > 10f)
                    {
                        rt.BaseMass = m;
                        user.Mass = m * 2.4f;
                        rt.MassBoosted = true;
                    }
                }
                if (user.IsPlayer)
                {
                    TriggerFlash(Color.Green, 0.4f);
                    AddToast("ENERGY SHIELD ACTIVE!", Color.Green);
                }
                break;

            case PowerupType.Mine:
                _mines.Add(new ActiveMine
                {
                    OwnerIdx = user.Index,
                    Pos = user.Pos - fwd * 4.5f + Vec3.Up * 0.45f,
                    ArmTimer = 0.5f,
                    Life = 25.0f,
                });
                if (user.IsPlayer)
                    AddToast("PROXIMITY MINE DROPPED!", Color.Orange);
                break;

            case PowerupType.JumpJet:
                user.Jump(7.2f, 0.1f);
                user.AddVelocity(fwd * 7.5f);
                user.LevelHorizon(10.0f);
                if (user.IsPlayer)
                {
                    TriggerFlash(Color.Cyan, 0.35f);
                    AddToast("JUMP JETS!", Color.Cyan);
                }
                break;
        }
    }

    private void UpdateCarEffects(CarHandle car, CarRuntime rt, float dt)
    {
        if (rt.TurboTimer > 0f)
        {
            rt.TurboTimer = MathF.Max(0f, rt.TurboTimer - dt);
            if (MathF.Abs(car.SpeedKmh) < 285f)
            {
                Vec3 fwd = GetCarMoveForward(car, rt);
                car.AddVelocity(fwd * (15.5f * dt));
            }
        }

        if (rt.EmpTimer > 0f)
        {
            rt.EmpTimer = MathF.Max(0f, rt.EmpTimer - dt);
            if (car.SpeedMps > 10f)
            {
                float drag = MathF.Pow(0.62f, dt);
                car.ScaleVelocity(drag);
                car.Spin(new Vec3(0f, rt.EmpWobbleSign * 0.9f * dt, 0f));
            }
        }

        if (rt.ShieldTimer > 0f)
        {
            rt.ShieldTimer = MathF.Max(0f, rt.ShieldTimer - dt);
            if (rt.ShieldTimer <= 0f && rt.MassBoosted && rt.BaseMass > 10f)
            {
                car.Mass = rt.BaseMass;
                rt.MassBoosted = false;
            }
        }
    }

    private void UpdateMissiles(List<CarHandle> cars, float dt)
    {
        for (int i = _missiles.Count - 1; i >= 0; i--)
        {
            var m = _missiles[i];
            m.Life -= dt;
            if (m.Life <= 0f)
            {
                _missiles.RemoveAt(i);
                continue;
            }

            CarHandle? target = m.TargetIdx >= 0 ? cars.FirstOrDefault(c => c.Index == m.TargetIdx) : null;
            if (target != null && m.WarnTimer <= 0f)
            {
                Vec3 toTarget = (target.Pos + Vec3.Up * 0.8f - m.Pos).Normalized();
                float spd = MathF.Max(82f, m.Vel.Length);
                Vec3 curDir = m.Vel.Normalized();
                Vec3 newDir = curDir.Lerp(toTarget, Math.Clamp(dt * 5.2f, 0f, 1f)).Normalized();
                m.Vel = newDir * spd;
            }
            if (m.WarnTimer > 0f)
                m.WarnTimer = MathF.Max(0f, m.WarnTimer - dt);

            m.Pos += m.Vel * dt;

            if (target != null && target.IsPlayer)
                _incomingWarnTimer = MathF.Max(_incomingWarnTimer, 0.25f);

            bool impacted = false;
            foreach (var c in cars)
            {
                if (c.Index == m.OwnerIdx) continue;
                if (c.Pos.DistanceTo(m.Pos) <= 4.5f)
                {
                    DetonateMissile(c, m.Pos);
                    impacted = true;
                    break;
                }
            }
            if (impacted)
                _missiles.RemoveAt(i);
        }
    }

    private void DetonateMissile(CarHandle victim, Vec3 pos)
    {
        _rings.Add(new ShockRing
        {
            Center = pos,
            Radius = 1.5f,
            MaxRadius = 12f,
            Duration = 0.45f,
            Color = Color.Red,
        });

        var ort = GetOrCreateRuntime(victim.Index);
        if (ort.ShieldTimer > 0f)
        {
            ort.ShieldTimer = 0f;
            if (victim.IsPlayer)
            {
                TriggerFlash(Color.Green, 0.4f);
                AddToast("SHIELD BLOCKED MISSILE!", Color.Green);
            }
            return;
        }

        victim.Jump(6.5f, 0.1f);
        victim.ScaleVelocity(0.45f);
        victim.Spin(new Vec3(0f, ((_rng.Next(2) == 0) ? 1f : -1f) * 4.5f, 0f));
        if (victim.IsPlayer)
        {
            TriggerFlash(Color.Red, 0.65f);
            AddToast("HIT BY MISSILE!", Color.Red);
        }
        else
        {
            AddToast($"MISSILE HIT {ShortName(victim)}!", Color.Red);
        }
    }

    private void UpdateMines(List<CarHandle> cars, float dt)
    {
        for (int i = _mines.Count - 1; i >= 0; i--)
        {
            var mine = _mines[i];
            mine.Life -= dt;
            mine.Phase += dt * 6f;
            if (mine.ArmTimer > 0f)
            {
                mine.ArmTimer = MathF.Max(0f, mine.ArmTimer - dt);
                continue;
            }
            if (mine.Life <= 0f)
            {
                _mines.RemoveAt(i);
                continue;
            }

            foreach (var c in cars)
            {
                if (c.Index == mine.OwnerIdx) continue;
                if (c.Pos.DistanceTo(mine.Pos) <= 4.2f)
                {
                    _rings.Add(new ShockRing
                    {
                        Center = mine.Pos,
                        Radius = 1.5f,
                        MaxRadius = 14f,
                        Duration = 0.5f,
                        Color = Color.Orange,
                    });

                    var ort = GetOrCreateRuntime(c.Index);
                    if (ort.ShieldTimer > 0f)
                    {
                        ort.ShieldTimer = 0f;
                        if (c.IsPlayer) AddToast("SHIELD DEFUSED MINE!", Color.Green);
                    }
                    else
                    {
                        c.Jump(8.5f, 0.12f);
                        c.ScaleVelocity(0.40f);
                        c.Spin(new Vec3(0.4f, 5.2f, 0.3f));
                        if (c.IsPlayer)
                        {
                            TriggerFlash(Color.Orange, 0.65f);
                            AddToast("MINE DETONATED!", Color.Orange);
                        }
                        else
                        {
                            AddToast($"{ShortName(c)} HIT A MINE!", Color.Orange);
                        }
                    }
                    _mines.RemoveAt(i);
                    break;
                }
            }
        }
    }

    private void UpdateVisualEffects(float dt)
    {
        for (int i = _rings.Count - 1; i >= 0; i--)
        {
            _rings[i].Age += dt;
            float t = _rings[i].Age / _rings[i].Duration;
            _rings[i].Radius = 1.5f + (_rings[i].MaxRadius - 1.5f) * Math.Clamp(t, 0f, 1f);
            if (_rings[i].Age >= _rings[i].Duration)
                _rings.RemoveAt(i);
        }

        for (int i = _arcs.Count - 1; i >= 0; i--)
        {
            _arcs[i].Age += dt;
            if (_arcs[i].Age >= _arcs[i].Duration)
                _arcs.RemoveAt(i);
        }

        for (int i = _toasts.Count - 1; i >= 0; i--)
        {
            _toasts[i].Timer -= dt;
            if (_toasts[i].Timer <= 0f)
                _toasts.RemoveAt(i);
        }

        _flashAlpha = MathF.Max(0f, _flashAlpha - dt * 1.4f);
        _incomingWarnTimer = MathF.Max(0f, _incomingWarnTimer - dt);
    }

    private CarHandle? FindTargetAhead(CarHandle shooter, CarRuntime rt, List<CarHandle> cars, float maxRange)
    {
        Vec3 fwd = GetCarMoveForward(shooter, rt);
        CarHandle? best = null;
        float bestScore = float.MaxValue;
        foreach (var c in cars)
        {
            if (c.Index == shooter.Index) continue;
            Vec3 delta = c.Pos - shooter.Pos;
            float dist = delta.Length;
            if (dist < 6f || dist > maxRange) continue;
            float align = delta.Normalized().Dot(fwd);
            if (align < 0.45f) continue;
            float score = dist * (1.4f - align);
            if (score < bestScore)
            {
                bestScore = score;
                best = c;
            }
        }
        return best;
    }

    // =========================================================================
    // Native DX11 3D World Entity Submission
    // =========================================================================
    private void DrawWorldEntities(CarHandle player, List<CarHandle> cars)
    {
        // 1. Road Powerup Pads (nearest ready <= 48 within 220m)
        var nearPads = new List<(PowerupPad Pad, float DistSq)>(48);
        foreach (var pad in _pads)
        {
            if (pad.RespawnTimer > 0f) continue;
            float distSq = (pad.Pos - player.Pos).LengthSquared;
            if (distSq > 220f * 220f) continue;
            nearPads.Add((pad, distSq));
        }
        nearPads.Sort((a, b) => a.DistSq.CompareTo(b.DistSq));
        int padLim = Math.Min(nearPads.Count, 48);
        for (int i = 0; i < padLim; i++)
        {
            var pad = nearPads[i].Pad;
            uint col = GetPowerupColor(pad.Type);
            // pad.Pos was generated 0.85m above spline track; mesh base ring sits at y=0.02 and crystal floats above
            World3D.Pad(pad.Pos - Vec3.Up * 0.85f, 1.05f, col, _animTime * 2.2f + pad.Phase);
        }

        // 2. Lock-On 3D Reticle if Player holds Missile
        if (_primarySlot == PowerupType.Missile)
        {
            var locked = FindTargetAhead(player, GetOrCreateRuntime(player.Index), cars, 145f);
            if (locked != null)
            {
                Vec3 lockCenter = locked.Pos + Vec3.Up * 1.15f;
                Vec3 toCam = Camera.Valid ? (Camera.Pos - lockCenter).Normalized(Vec3.Forward) : -player.Forward;
                World3D.Lock(lockCenter, toCam, 1.45f, Color.Red, _animTime * 3.5f);

                if (Camera.WorldToScreen(locked.Pos + Vec3.Up * 2.35f, out float lx, out float ly, out float ld) && ld > 2f)
                {
                    Overlay.Text(lx - 34f, ly - 10f, $"LOCK {ld:0}M", Color.Red, 1.7f);
                }
            }
        }

        // 3. Proximity Mines (flush on road surface)
        foreach (var mine in _mines)
        {
            if (mine.Pos.DistanceTo(player.Pos) > 200f) continue;
            bool pulseOn = MathF.Sin(mine.Phase) > 0f;
            uint col = pulseOn ? Color.Orange : Color.Red;
            World3D.Mine(mine.Pos - Vec3.Up * 0.40f, 0.95f, col, _animTime * 1.6f + mine.Phase);
        }

        // 4. Flying Missiles
        foreach (var m in _missiles)
        {
            World3D.Missile(m.Pos, m.Vel.Normalized(Vec3.Forward), 1.45f, Color.Red, _animTime * 3.0f);
        }

        // 5. Shockwave & Explosion Rings
        foreach (var ring in _rings)
        {
            float alpha = 1f - Math.Clamp(ring.Age / ring.Duration, 0f, 1f);
            uint c = WithAlpha(ring.Color, (int)(alpha * 225f));
            World3D.Shockwave(ring.Center, Math.Max(0.8f, ring.Radius), c, _animTime * 2.4f);
        }

        // 6. Active Energy Shield Domes on Cars
        foreach (var c in cars)
        {
            var crt = GetOrCreateRuntime(c.Index);
            if (crt.ShieldTimer > 0f)
            {
                World3D.Shield(c.Pos + Vec3.Up * 0.35f, 2.10f, WithAlpha(Color.Green, 165), _animTime * 1.4f);
            }
        }

        // 7. EMP Lightning Bolts
        foreach (var arc in _arcs)
        {
            float alpha = 1f - Math.Clamp(arc.Age / arc.Duration, 0f, 1f);
            uint c = WithAlpha(arc.Color, (int)(alpha * 245f));
            for (int k = 0; k < 3; k++)
            {
                float t = (k + 0.5f) / 3f;
                Vec3 pt = arc.Start.Lerp(arc.End, t)
                        + new Vec3(MathF.Sin(_animTime * 42f + k * 2.1f) * 0.9f,
                                   0.45f + MathF.Cos(_animTime * 34f + k) * 0.35f,
                                   MathF.Cos(_animTime * 39f + k * 1.7f) * 0.9f);
                World3D.Lightning(pt, 1.15f, c, _animTime * 10f + k);
            }
        }
    }

    // =========================================================================
    // Native DiRT 3-Style Straight Rectangular HUD
    // =========================================================================
    private static void DrawStatusBar(float x, float y, float w, float h, float progress, uint fillCol, string label)
    {
        float p = Math.Clamp(progress, 0f, 1f);
        Overlay.Rect(x, y, w, h, Color.Rgba(10, 12, 16, 205));
        Overlay.Rect(x, y, 4f, h, fillCol);
        if (p > 0.01f)
            Overlay.RectV(x + 4f, y + 2f, MathF.Max(2f, (w - 6f) * p), h - 4f, WithAlpha(fillCol, 225), WithAlpha(fillCol, 150));
        Overlay.Frame(x, y, w, h, Color.Rgba(255, 255, 255, 55), 1f);
        Overlay.Text(x + 10f, y + 2f, label, Color.White, 1.35f, shadow: false);
    }

    private void DrawHud(CarHandle player, List<CarHandle> cars)
    {
        var (sw, sh) = Game.ScreenSize;
        var playerRt = GetOrCreateRuntime(player.Index);

        // Screen edge flash / shield / incoming missile aura
        if (_flashAlpha > 0.01f)
        {
            int a = (int)Math.Clamp(_flashAlpha * 105f, 0f, 255f);
            uint edge = WithAlpha(_flashColor, a);
            uint zero = WithAlpha(_flashColor, 0);
            Overlay.RectH(0f, 0f, sw * 0.13f, sh, edge, zero);
            Overlay.RectH(sw * 0.87f, 0f, sw * 0.13f, sh, zero, edge);
        }
        if (playerRt.ShieldTimer > 0f)
        {
            Overlay.Frame(4f, 4f, sw - 8f, sh - 8f, WithAlpha(Color.Green, 145), 3f);
        }
        if (_incomingWarnTimer > 0f && MathF.Sin(_animTime * 22f) > 0f)
        {
            float wx = sw * 0.5f - 155f, wy = 78f, ww = 310f, wh = 30f;
            Overlay.RectV(wx, wy, ww, wh, Color.Rgba(165, 14, 18, 225), Color.Rgba(105, 8, 12, 225));
            Overlay.Rect(wx, wy, 4f, wh, Color.Yellow);
            Overlay.Frame(wx, wy, ww, wh, Color.Red, 1.5f);
            Overlay.Text(wx + 34f, wy + 7f, "!! INCOMING MISSILE !!", Color.White, 2.0f, shadow: false);
        }

        // Compact Combat Toasts (top-center, clear of DiRT 3 native HUD)
        for (int i = 0; i < Math.Min(_toasts.Count, 3); i++)
        {
            var t = _toasts[_toasts.Count - 1 - i];
            float ty = 26f + i * 26f;
            float tw = 300f, th = 24f, tx = sw * 0.5f - tw * 0.5f;
            Overlay.Rect(tx, ty, tw, th, Color.Rgba(12, 14, 18, 210));
            Overlay.Rect(tx, ty, 4f, th, t.Color);
            Overlay.Frame(tx, ty, tw, th, Color.Rgba(255, 255, 255, 40), 1f);
            Overlay.Text(tx + 12f, ty + 5f, t.Text, t.Color, 1.5f, shadow: false);
        }

        // Bottom-Center Straight 2-Slot Powerup Inventory
        float cardW = 200f, cardH = 58f, gap = 12f;
        float totalW = cardW * 2f + gap;
        float baseX = sw * 0.5f - totalW * 0.5f;
        float baseY = sh - cardH - 22f;

        DrawSlotCard(baseX, baseY, cardW, cardH, "E / RB", _primarySlot, isPrimary: true);
        DrawSlotCard(baseX + cardW + gap, baseY, cardW, cardH, "Q / LB", _backupSlot, isPrimary: false);

        // Active status bars above inventory
        float barY = baseY - 22f;
        if (playerRt.TurboTimer > 0f)
        {
            DrawStatusBar(baseX, barY, totalW, 16f, playerRt.TurboTimer / 2.6f, Color.Cyan, "TURBO BOOST");
            barY -= 20f;
        }
        if (playerRt.ShieldTimer > 0f)
        {
            DrawStatusBar(baseX, barY, totalW, 16f, playerRt.ShieldTimer / 5.5f, Color.Green, "ENERGY SHIELD");
            barY -= 20f;
        }
        if (playerRt.EmpTimer > 0f)
        {
            DrawStatusBar(baseX, barY, totalW, 16f, playerRt.EmpTimer / 3.0f, Color.Magenta, "EMP DISRUPTED");
        }
    }

    private static void DrawSlotCard(float x, float y, float w, float h, string bindLabel, PowerupType type, bool isPrimary)
    {
        uint accent = type == PowerupType.None ? Color.Rgba(120, 128, 140) : GetPowerupColor(type);
        uint bgTop = isPrimary ? Color.Rgba(18, 22, 28, 225) : Color.Rgba(12, 14, 18, 200);
        uint bgBot = isPrimary ? Color.Rgba(10, 12, 16, 235) : Color.Rgba(10, 12, 16, 210);

        Overlay.RectV(x, y, w, h, bgTop, bgBot);
        Overlay.Rect(x, y, 4f, h, accent);
        uint borderCol = (isPrimary && type != PowerupType.None) ? accent : Color.Rgba(255, 255, 255, 45);
        Overlay.Frame(x, y, w, h, borderCol, 1f);

        // Square Icon Bay
        float boxX = x + 12f, boxY = y + 10f, boxS = 38f;
        Overlay.Rect(boxX, boxY, boxS, boxS, Color.Rgba(255, 255, 255, 14));
        Overlay.Frame(boxX, boxY, boxS, boxS, WithAlpha(accent, 90), 1f);
        DrawPowerupIcon(boxX + boxS * 0.5f, boxY + boxS * 0.5f, 14f, type, accent);

        // Role + key prompt & powerup name
        string roleTag = isPrimary ? $"PRIMARY [{bindLabel}]" : $"BACKUP [{bindLabel}]";
        Overlay.Text(x + 58f, y + 10f, roleTag, Color.Rgba(175, 185, 200), 1.25f, shadow: false);

        string title = type == PowerupType.None ? "EMPTY" : GetPowerupName(type);
        Overlay.Text(x + 58f, y + 30f, title, type == PowerupType.None ? Color.Gray : Color.White, 2.0f, shadow: false);
    }

    private static void DrawPowerupIcon(float cx, float cy, float r, PowerupType type, uint accent)
    {
        switch (type)
        {
            case PowerupType.Turbo:
                // Double speed chevrons
                for (int i = -1; i <= 0; i++)
                {
                    float ox = cx + i * r * 0.65f + 2f;
                    Overlay.Tri(ox - r * 0.25f, cy - r * 0.72f, ox + r * 0.55f, cy, ox - r * 0.25f, cy + r * 0.72f, accent);
                    Overlay.Tri(ox - r * 0.25f, cy - r * 0.38f, ox + r * 0.18f, cy, ox - r * 0.25f, cy + r * 0.38f, Color.Rgba(18, 22, 28, 240));
                }
                break;

            case PowerupType.Missile:
                // Straight rocket body + sharp tip + tail fins
                Overlay.Quad(cx - r * 0.55f, cy - r * 0.20f, cx + r * 0.35f, cy - r * 0.20f,
                             cx + r * 0.35f, cy + r * 0.20f, cx - r * 0.55f, cy + r * 0.20f, Color.White);
                Overlay.Tri(cx + r * 0.35f, cy - r * 0.26f, cx + r * 0.92f, cy, cx + r * 0.35f, cy + r * 0.26f, accent);
                Overlay.Tri(cx - r * 0.68f, cy - r * 0.58f, cx - r * 0.25f, cy - r * 0.18f, cx - r * 0.55f, cy - r * 0.18f, accent);
                Overlay.Tri(cx - r * 0.68f, cy + r * 0.58f, cx - r * 0.55f, cy + r * 0.18f, cx - r * 0.25f, cy + r * 0.18f, accent);
                Overlay.Tri(cx - r * 0.95f, cy, cx - r * 0.55f, cy - r * 0.16f, cx - r * 0.55f, cy + r * 0.16f, Color.Yellow);
                break;

            case PowerupType.Shockwave:
                // Concentric shockwave diamond rings
                Overlay.Line(cx, cy - r * 0.85f, cx + r * 0.85f, cy, 2.2f, accent);
                Overlay.Line(cx + r * 0.85f, cy, cx, cy + r * 0.85f, 2.2f, accent);
                Overlay.Line(cx, cy + r * 0.85f, cx - r * 0.85f, cy, 2.2f, accent);
                Overlay.Line(cx - r * 0.85f, cy, cx, cy - r * 0.85f, 2.2f, accent);
                Overlay.Quad(cx, cy - r * 0.42f, cx + r * 0.42f, cy, cx, cy + r * 0.42f, cx - r * 0.42f, cy, Color.White);
                break;

            case PowerupType.Emp:
                // Jagged lightning bolt
                Overlay.Tri(cx + r * 0.28f, cy - r * 0.92f, cx - r * 0.42f, cy + r * 0.08f, cx + r * 0.10f, cy + r * 0.08f, accent);
                Overlay.Tri(cx - r * 0.10f, cy - r * 0.06f, cx + r * 0.44f, cy - r * 0.06f, cx - r * 0.28f, cy + r * 0.92f, Color.White);
                break;

            case PowerupType.Shield:
                // Hexagonal defense emblem
                Overlay.Quad(cx - r * 0.68f, cy - r * 0.68f, cx + r * 0.68f, cy - r * 0.68f,
                             cx + r * 0.62f, cy + r * 0.18f, cx - r * 0.62f, cy + r * 0.18f, accent);
                Overlay.Tri(cx - r * 0.62f, cy + r * 0.18f, cx + r * 0.62f, cy + r * 0.18f, cx, cy + r * 0.86f, accent);
                Overlay.Quad(cx - r * 0.38f, cy - r * 0.42f, cx + r * 0.38f, cy - r * 0.42f,
                             cx + r * 0.32f, cy + r * 0.10f, cx - r * 0.32f, cy + r * 0.10f, Color.Rgba(255, 255, 255, 190));
                break;

            case PowerupType.Mine:
                // Spiked hazard mine
                Overlay.Quad(cx, cy - r * 0.62f, cx + r * 0.62f, cy, cx, cy + r * 0.62f, cx - r * 0.62f, cy, Color.Rgba(60, 66, 80));
                Overlay.Quad(cx - r * 0.44f, cy - r * 0.44f, cx + r * 0.44f, cy - r * 0.44f,
                             cx + r * 0.44f, cy + r * 0.44f, cx - r * 0.44f, cy + r * 0.44f, accent);
                Overlay.Quad(cx, cy - r * 0.24f, cx + r * 0.24f, cy, cx, cy + r * 0.24f, cx - r * 0.24f, cy, Color.Yellow);
                break;

            case PowerupType.JumpJet:
                // Double upward boost chevrons
                Overlay.Tri(cx, cy - r * 0.85f, cx + r * 0.68f, cy - r * 0.15f, cx - r * 0.68f, cy - r * 0.15f, accent);
                Overlay.Tri(cx, cy - r * 0.22f, cx + r * 0.56f, cy + r * 0.42f, cx - r * 0.56f, cy + r * 0.42f, Color.White);
                Overlay.Rect(cx - r * 0.55f, cy + r * 0.58f, r * 1.10f, 3.0f, accent);
                break;

            default:
                Overlay.Frame(cx - r * 0.45f, cy - r * 0.45f, r * 0.90f, r * 0.90f, accent, 1.5f);
                break;
        }
    }

    private void DrawModeToast()
    {
        var (sw, _) = Game.ScreenSize;
        float tx = sw * 0.5f - 195f, ty = 52f, tw = 390f, th = 30f;
        Overlay.Rect(tx, ty, tw, th, Color.Rgba(12, 14, 18, 225));
        Overlay.Rect(tx, ty, 4f, th, Color.Yellow);
        Overlay.Frame(tx, ty, tw, th, Color.Yellow, 1.5f);
        Overlay.Text(tx + 14f, ty + 7f, _modeToastText, Color.Yellow, 1.8f, shadow: false);
    }

    private void TriggerFlash(uint color, float alpha)
    {
        _flashColor = color;
        _flashAlpha = MathF.Max(_flashAlpha, alpha);
    }

    private void AddToast(string text, uint color)
    {
        _toasts.Add(new ToastMessage { Text = text, Color = color, Timer = 2.6f });
        if (_toasts.Count > 6)
            _toasts.RemoveAt(0);
    }

    private static string ShortName(CarHandle c)
    {
        string n = string.IsNullOrWhiteSpace(c.Name) ? $"CAR {c.Index}" : c.Name.Trim();
        return n.Length > 12 ? n[..12].ToUpperInvariant() : n.ToUpperInvariant();
    }

    private static uint WithAlpha(uint col, int a) =>
        (col & 0x00FFFFFFu) | ((uint)Math.Clamp(a, 0, 255) << 24);

    private static string GetPowerupName(PowerupType t) => t switch
    {
        PowerupType.Turbo => "TURBO",
        PowerupType.Missile => "MISSILE",
        PowerupType.Shockwave => "SHOCKWAVE",
        PowerupType.Emp => "EMP",
        PowerupType.Shield => "SHIELD",
        PowerupType.Mine => "MINE",
        PowerupType.JumpJet => "JUMP JET",
        _ => "EMPTY",
    };

    private static string GetPowerupShortCode(PowerupType t) => t switch
    {
        PowerupType.Turbo => "TRB",
        PowerupType.Missile => "MSL",
        PowerupType.Shockwave => "SHK",
        PowerupType.Emp => "EMP",
        PowerupType.Shield => "SHD",
        PowerupType.Mine => "MNE",
        PowerupType.JumpJet => "JMP",
        _ => "---",
    };

    private static uint GetPowerupColor(PowerupType t) => t switch
    {
        PowerupType.Turbo => Color.Cyan,
        PowerupType.Missile => Color.Red,
        PowerupType.Shockwave => Color.Yellow,
        PowerupType.Emp => Color.Magenta,
        PowerupType.Shield => Color.Green,
        PowerupType.Mine => Color.Orange,
        PowerupType.JumpJet => Color.Rgba(130, 220, 255),
        _ => Color.Gray,
    };

    // =========================================================================
    // EGO BXML progress_track.xml Parser
    // =========================================================================
    public static bool ParseProgressTrackBxml(byte[] data, List<SplinePoint> outSpline,
                                              out float totalDistance, out float startDist, out float finishDist)
    {
        outSpline.Clear();
        totalDistance = 0f;
        startDist = 0f;
        finishDist = 0f;
        if (data.Length < 32 || ReadU32(data, 0) != 0x7252221Au)
            return false;

        int strLen = (int)ReadU32(data, 20);
        int offPos = 24 + strLen;
        if (offPos + 8 > data.Length) return false;
        int offSz = (int)ReadU32(data, offPos + 4);
        int strCount = offSz / 4;
        var strings = new string[strCount];
        for (int i = 0; i < strCount; i++)
        {
            int so = (int)ReadU32(data, offPos + 8 + i * 4);
            int abs = 24 + so;
            int end = abs;
            while (end < offPos && data[end] != 0) end++;
            strings[i] = Encoding.Latin1.GetString(data, abs, Math.Max(0, end - abs));
        }

        int pos = offPos + 8 + offSz;
        byte[]? nb = null, ab = null;
        while (pos + 8 <= data.Length)
        {
            uint m = ReadU32(data, pos);
            int sz = (int)ReadU32(data, pos + 4);
            if (m == 0x7252221Bu) nb = data.AsSpan(pos + 8, sz).ToArray();
            else if (m == 0x7252221Cu) ab = data.AsSpan(pos + 8, sz).ToArray();
            pos += 8 + sz;
        }
        if (nb == null || ab == null) return false;

        int nodeCount = nb.Length / 24;
        var gateDistances = new Dictionary<int, float>();
        int startGateId = -1, finishGateId = -1;
        var rawPts = new List<Vec3>();

        for (int i = 0; i < nodeCount; i++)
        {
            int b = i * 24;
            int nameIdx = (int)ReadU32(nb, b);
            int valIdx = (int)ReadU32(nb, b + 4);
            int attrCnt = (int)ReadU32(nb, b + 8);
            int attrStart = (int)ReadU32(nb, b + 12);
            string name = nameIdx < strings.Length ? strings[nameIdx] : "";

            if (name == "track")
            {
                for (int a = 0; a < attrCnt; a++)
                {
                    int ak = (int)ReadU32(ab, (attrStart + a) * 8);
                    int av = (int)ReadU32(ab, (attrStart + a) * 8 + 4);
                    if (strings[ak] == "total_distance")
                        float.TryParse(strings[av], NumberStyles.Float, CultureInfo.InvariantCulture, out totalDistance);
                }
            }
            else if (name == "split")
            {
                string stype = "";
                int gateId = -1;
                for (int a = 0; a < attrCnt; a++)
                {
                    string k = strings[(int)ReadU32(ab, (attrStart + a) * 8)];
                    string v = strings[(int)ReadU32(ab, (attrStart + a) * 8 + 4)];
                    if (k == "type") stype = v;
                    else if (k == "gate") int.TryParse(v, out gateId);
                }
                if (stype == "start") startGateId = gateId;
                else if (stype.StartsWith("finish", StringComparison.Ordinal)) finishGateId = gateId;
            }
            else if (name == "gate")
            {
                int gid = -1;
                float gd = 0f;
                for (int a = 0; a < attrCnt; a++)
                {
                    string k = strings[(int)ReadU32(ab, (attrStart + a) * 8)];
                    string v = strings[(int)ReadU32(ab, (attrStart + a) * 8 + 4)];
                    if (k == "id") int.TryParse(v, out gid);
                    else if (k == "distance") float.TryParse(v, NumberStyles.Float, CultureInfo.InvariantCulture, out gd);
                }
                if (gid >= 0) gateDistances[gid] = gd;
            }
            else if (name == "position" && valIdx > 0 && valIdx < strings.Length)
            {
                string[] parts = strings[valIdx].Split(' ', StringSplitOptions.RemoveEmptyEntries);
                if (parts.Length >= 3 &&
                    float.TryParse(parts[0], NumberStyles.Float, CultureInfo.InvariantCulture, out float px) &&
                    float.TryParse(parts[1], NumberStyles.Float, CultureInfo.InvariantCulture, out float py) &&
                    float.TryParse(parts[2], NumberStyles.Float, CultureInfo.InvariantCulture, out float pz))
                {
                    rawPts.Add(new Vec3(px, py, pz));
                }
            }
        }

        if (rawPts.Count < 4) return false;
        if (startGateId >= 0 && gateDistances.TryGetValue(startGateId, out float sd)) startDist = sd;
        if (finishGateId >= 0 && gateDistances.TryGetValue(finishGateId, out float fd)) finishDist = fd;

        float acc = 0f;
        for (int i = 0; i < rawPts.Count; i++)
        {
            if (i > 0) acc += (rawPts[i] - rawPts[i - 1]).Length;
            Vec3 fwd = i + 1 < rawPts.Count
                ? (rawPts[i + 1] - rawPts[i]).Normalized(Vec3.Forward)
                : (rawPts[i] - rawPts[i - 1]).Normalized(Vec3.Forward);
            Vec3 right = new Vec3(fwd.Z, 0f, -fwd.X).Normalized(Vec3.Right);
            outSpline.Add(new SplinePoint
            {
                Pos = rawPts[i],
                Forward = fwd,
                Right = right,
                Dist = acc,
            });
        }
        if (totalDistance <= 1f) totalDistance = acc;
        return true;
    }

    private static uint ReadU32(byte[] buf, int offset) =>
        (uint)(buf[offset] | (buf[offset + 1] << 8) | (buf[offset + 2] << 16) | (buf[offset + 3] << 24));
}
