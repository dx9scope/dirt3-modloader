using D3ML;

namespace D3ML.Mods;

public class GravityMod : ModSystem
{
    private static readonly (string Name, float Scale)[] Presets =
    [
        ("Earth 1.0G", 1.0f),
        ("Moon 0.2G", 0.2f),
        ("Mars 0.5G", 0.5f),
        ("Zero-G", 0.0f),
        ("Heavy 2.0G", 2.0f),
        ("Inverted -1.0G", -1.0f),
    ];

    private const float StepSize = 0.1f;

    private int _presetIdx;
    private float _scale = 1.0f;
    private string _label = Presets[0].Name;
    private float _toastTimer;

    public override void OnLoad()
    {
        Game.Log("GravityMod ready! [F6] Presets | [PgUp/PgDn] +/-0.1G | [Home] Reset 1.0G");
    }

    public override void Update(float deltaTime)
    {
        if (Key.Pressed(Key.F6))
        {
            _presetIdx = (_presetIdx + 1) % Presets.Length;
            SetGravity(Presets[_presetIdx].Scale, Presets[_presetIdx].Name);
        }
        if (Key.Pressed(Key.PageUp))
            SetGravity(MathF.Round((_scale + StepSize) * 10f) / 10f, "Custom");
        if (Key.Pressed(Key.PageDown))
            SetGravity(MathF.Round((_scale - StepSize) * 10f) / 10f, "Custom");
        if (Key.Pressed(Key.Home))
        {
            _presetIdx = 0;
            SetGravity(1.0f, Presets[0].Name);
        }

        if (_toastTimer > 0f)
        {
            _toastTimer = MathF.Max(0f, _toastTimer - deltaTime);
            DrawToast();
        }
    }

    public override void OnUnload()
    {
        Cars.Gravity = null;
    }

    private void SetGravity(float newScale, string newLabel)
    {
        _scale = Math.Clamp(newScale, -5.0f, 10.0f);
        _label = newLabel;
        Cars.Gravity = MathF.Abs(_scale - 1.0f) < 0.001f ? null : _scale;
        _toastTimer = 2.0f;
        Game.Log($"Gravity -> {_scale:F2}G ({_scale * 9.81f:F2} m/s^2) [{_label}]");
    }

    private void DrawToast()
    {
        var (sw, _) = Game.ScreenSize;
        string msg = $"GRAVITY: {_scale:F1}G ({_label.ToUpperInvariant()})";
        float w = MathF.Max(220f, msg.Length * 12f + 24f);
        Overlay.Rect(sw * 0.5f - w * 0.5f, 84f, w, 26f, Color.DarkBg);
        Overlay.Frame(sw * 0.5f - w * 0.5f, 84f, w, 26f, Color.Green, 1f);
        Overlay.Text(sw * 0.5f - w * 0.5f + 12f, 90f, msg, Color.Green, 2f);
    }
}
