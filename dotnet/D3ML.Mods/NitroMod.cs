using D3ML;

namespace D3ML.Mods;

public class NitroMod : ModSystem
{
    private const float Acceleration = 14.0f;
    private const float MaxSpeedKmh = 300.0f;
    private const float Capacity = 100.0f;
    private const float BurnRate = 25.0f;
    private const float RegenRate = 10.0f;
    private const float RegenDelay = 1.5f;
    private const float MinToActivate = 10.0f;
    private const bool Infinite = false;
    private const float HudScale = 1.0f;

    private float _tank = Capacity;
    private float _regenCooldown;
    private bool _latched;
    private float _visualBoost;
    private float _animTime;

    private float _calibSum;
    private float _calibTime;
    private float _dirSign = 1.0f;
    private bool _calibrated;

    public override void OnLoad()
    {
        Game.Log("NitroMod ready! Hold [LShift] or [L3] to boost.");
    }

    public override void OnRaceEnd()
    {
        _tank = Capacity;
        _regenCooldown = 0f;
        _latched = false;
        Car.AccelForce = null;
    }

    public override void OnUnload()
    {
        Car.AccelForce = null;
    }

    public override void Update(float deltaTime)
    {
        _animTime += deltaTime;

        if (!Game.InRace())
        {
            _visualBoost = MathF.Max(0f, _visualBoost - deltaTime * 5f);
            Car.AccelForce = null;
            return;
        }

        CalibrateForwardSign(deltaTime);

        bool held = (Key.Held(Key.LShift) || Pad.Held(Pad.L3)) && !Car.Noclip;
        if (!held) _latched = false;
        else if (!_latched && (_tank >= MinToActivate || Infinite)) _latched = true;
        if (!Infinite && _tank <= 0f) _latched = false;

        bool boosting = _latched;
        float speedKmh = MathF.Abs(Car.SpeedKmh);

        if (boosting)
        {
            if (!Infinite) _tank = MathF.Max(0f, _tank - BurnRate * deltaTime);
            _regenCooldown = RegenDelay;

            float scale = 1f;
            if (MaxSpeedKmh > 0f)
            {
                float fadeStart = MaxSpeedKmh * 0.85f;
                if (speedKmh >= MaxSpeedKmh) scale = 0f;
                else if (speedKmh > fadeStart) scale = (MaxSpeedKmh - speedKmh) / (MaxSpeedKmh - fadeStart);
            }

            Car.AccelForce = Car.Forward * (Acceleration * scale * _dirSign);
            _visualBoost = MathF.Min(1f, _visualBoost + deltaTime * 8f);
        }
        else
        {
            Car.AccelForce = null;
            if (_regenCooldown > 0f) _regenCooldown = MathF.Max(0f, _regenCooldown - deltaTime);
            else _tank = MathF.Min(Capacity, _tank + RegenRate * deltaTime);
            _visualBoost = MathF.Max(0f, _visualBoost - deltaTime * 3.5f);
        }

        var (sw, sh) = Game.ScreenSize;
        if (_visualBoost > 0.01f)
            DrawVignetteAndStreaks(sw, sh, speedKmh);
        DrawGauge(sw, sh, boosting);
    }

    private void CalibrateForwardSign(float dt)
    {
        if (_calibrated || Car.Throttle <= 0.5f || MathF.Abs(Car.SpeedMps) <= 8f)
            return;

        Vec3 vel = Car.Vel;
        float vlen = vel.Length;
        if (vlen <= 8f) return;

        _calibSum += (vel.Dot(Car.Forward) / vlen) * dt;
        _calibTime += dt;
        if (_calibTime >= 1.5f)
        {
            _dirSign = (_calibSum / _calibTime) < -0.3f ? -1f : 1f;
            _calibrated = true;
        }
    }

    private void DrawVignetteAndStreaks(float sw, float sh, float speedKmh)
    {
        float edgeW = sw * 0.16f;
        float edgeH = sh * 0.16f;
        int aEdge = (int)Math.Clamp(_visualBoost * 120f, 0f, 255f);
        int aDark = (int)Math.Clamp(_visualBoost * 150f, 0f, 255f);
        uint colEdge = Color.Rgba(0, 160, 240, aEdge);
        uint colDark = Color.Rgba(0, 15, 35, aDark);
        uint colZero = Color.Rgba(0, 160, 240, 0);
        uint colDZero = Color.Rgba(0, 15, 35, 0);

        Overlay.RectH(0f, 0f, edgeW, sh, colEdge, colZero);
        Overlay.RectH(0f, 0f, edgeW * 0.45f, sh, colDark, colDZero);
        Overlay.RectH(sw - edgeW, 0f, edgeW, sh, colZero, colEdge);
        Overlay.RectH(sw - edgeW * 0.45f, 0f, edgeW * 0.45f, sh, colDZero, colDark);
        Overlay.RectV(0f, 0f, sw, edgeH, Color.Rgba(0, 140, 220, (int)(aEdge * 0.7f)), Color.Rgba(0, 140, 220, 0));
        Overlay.RectV(0f, sh - edgeH, sw, edgeH, Color.Rgba(0, 140, 220, 0), Color.Rgba(0, 140, 220, (int)(aEdge * 0.7f)));

        float speedRatio = Math.Clamp(speedKmh / 100f, 0.6f, 2.5f);
        for (int i = 0; i < 14; i++)
        {
            float sy = ((i * 0.0714f + _animTime * 0.3f * speedRatio) % 1.0f) * sh;
            float slen = 50f + 140f * (0.5f + 0.5f * MathF.Sin(i * 3.7f + _animTime * 10f));
            float astr = _visualBoost * (0.35f + 0.45f * (0.5f + 0.5f * MathF.Cos(i * 5.3f + _animTime * 14f)));
            int a = (int)Math.Clamp(astr * 255f, 0f, 255f);
            if (a > 10)
            {
                uint cIn = Color.Rgba(200, 245, 255, a);
                uint cOut = Color.Rgba(0, 180, 255, 0);
                Overlay.RectH(0f, sy, slen, 2f, cIn, cOut);
                Overlay.RectH(sw - slen, sy, slen, 2f, cOut, cIn);
            }
        }
    }

    private void DrawGauge(float sw, float sh, bool boosting)
    {
        const float s = HudScale;
        float barW = 200f * s;
        float barH = 14f * s;
        float pad = 40f * s;
        float x = sw - barW - pad;
        float y = sh - barH - pad;
        float bgX = x - 6f * s, bgY = y - 20f * s;
        float bgW = barW + 12f * s, bgH = barH + 26f * s;

        Overlay.Rect(bgX, bgY, bgW, bgH, Color.Rgba(10, 14, 20, 190));
        Overlay.Frame(bgX, bgY, bgW, bgH, Color.Rgba(55, 70, 90, 210), 1f * s);

        if (_visualBoost > 0.05f)
        {
            int aGlow = (int)Math.Clamp(_visualBoost * 140f, 0f, 255f);
            Overlay.Frame(bgX - 2f, bgY - 2f, bgW + 4f, bgH + 4f, Color.Rgba(0, 210, 255, aGlow), 1.5f * s);
        }

        if (boosting)
        {
            float pulse = 0.5f + 0.5f * MathF.Sin(_animTime * 15f);
            Overlay.Text(bgX + 6f * s, bgY + 4f * s, ">> BOOST <<", Color.Rgba(255, (int)(180 + pulse * 75), 60, 255), 1.8f * s, shadow: false);
        }
        else
        {
            Overlay.Text(bgX + 6f * s, bgY + 4f * s, "NITRO", Color.Rgba(0, 210, 255, 240), 1.8f * s, shadow: false);
        }

        float ratio = Capacity > 0f ? Math.Clamp(_tank / Capacity, 0f, 1f) : 0f;
        Overlay.Text(bgX + bgW - 44f * s, bgY + 4f * s, $"{(int)MathF.Round(ratio * 100f),3}%", Color.Rgba(220, 230, 240, 240), 1.8f * s, shadow: false);

        Overlay.Rect(x, y, barW, barH, Color.Rgba(16, 20, 26, 230));
        Overlay.Frame(x, y, barW, barH, Color.Rgba(35, 45, 58, 180), 1f);

        float fillW = barW * ratio;
        if (fillW > 1.5f)
        {
            float iw = fillW - 2f, ih = barH - 2f;
            if (boosting)
            {
                float pulse = 0.5f + 0.5f * MathF.Sin(_animTime * 20f);
                Overlay.RectH(x + 1f, y + 1f, iw, ih, Color.Rgba(0, 200, 255, 255), Color.Rgba((int)(100 + pulse * 155), 240, 255, 255));
                Overlay.Rect(x + 1f, y + 1f, iw, 2f * s, Color.Rgba(220, 250, 255, 200));
            }
            else if (_tank < MinToActivate)
            {
                Overlay.RectH(x + 1f, y + 1f, iw, ih, Color.Rgba(210, 60, 40, 240), Color.Rgba(160, 30, 20, 240));
            }
            else
            {
                Overlay.RectH(x + 1f, y + 1f, iw, ih, Color.Rgba(0, 190, 255, 240), Color.Rgba(0, 110, 210, 240));
                Overlay.Rect(x + 1f, y + 1f, iw, 2f * s, Color.Rgba(180, 235, 255, 150));
            }
        }

        for (int seg = 1; seg <= 4; seg++)
            Overlay.Rect(x + (barW * seg / 5f), y, 1f, barH, Color.Rgba(12, 16, 22, 210));
    }
}
