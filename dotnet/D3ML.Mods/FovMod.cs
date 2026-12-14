using D3ML;

namespace D3ML.Mods;

public class FovMod : ModSystem
{
    private const float MinFov = 35.0f;
    private const float MaxFov = 135.0f;
    private const float DefaultFov = 65.0f;
    private const float AdjustSpeed = 35.0f;
    private const float SmoothSpeed = 10.0f;

    private float _targetFov = DefaultFov;
    private float _currentFov = DefaultFov;
    private float _toastTimer;

    public override void OnLoad()
    {
        Game.Log($"FovMod ready! Keys: '[' / ']', Reset: Backspace ({MinFov:0}-{MaxFov:0} deg)");
    }

    public override void Update(float deltaTime)
    {
        if (Key.Held(Key.RBracket)) { _targetFov += AdjustSpeed * deltaTime; _toastTimer = 1.5f; }
        if (Key.Held(Key.LBracket)) { _targetFov -= AdjustSpeed * deltaTime; _toastTimer = 1.5f; }
        if (Key.Pressed(Key.Backspace)) { _targetFov = DefaultFov; _toastTimer = 1.5f; }

        _targetFov = Math.Clamp(_targetFov, MinFov, MaxFov);
        float blend = 1f - MathF.Exp(-SmoothSpeed * deltaTime);
        _currentFov += (_targetFov - _currentFov) * blend;
        Game.Fov = _currentFov;

        if (_toastTimer > 0f)
        {
            _toastTimer = MathF.Max(0f, _toastTimer - deltaTime);
            DrawToast();
        }
    }

    public override void OnUnload()
    {
        Game.Fov = null;
    }

    private void DrawToast()
    {
        var (sw, _) = Game.ScreenSize;
        Overlay.Rect(sw * 0.5f - 85f, 50f, 170f, 26f, Color.DarkBg);
        Overlay.Frame(sw * 0.5f - 85f, 50f, 170f, 26f, Color.Yellow, 1f);
        Overlay.Text(sw * 0.5f - 70f, 56f, $"FOV: {_currentFov:F1} DEG", Color.Yellow, 2f);
    }
}
