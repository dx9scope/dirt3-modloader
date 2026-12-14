using D3ML;

namespace D3ML.Mods;

public class TelemetryMod : ModSystem
{
    private bool _visible = true;

    public override void OnLoad()
    {
        Game.Log("TelemetryMod ready! Press [F9] to toggle HUD.");
    }

    public override void Update(float deltaTime)
    {
        if (Key.Pressed(Key.F9))
        {
            _visible = !_visible;
            Game.Log($"Telemetry HUD {(_visible ? "ON" : "OFF")}");
        }

        if (_visible && Game.InRace())
            DrawHud();
    }

    private static void DrawHud()
    {
        const float x = 20f, y = 20f, w = 300f, h = 204f;
        uint slotBg = Color.Rgba(20, 26, 34, 230);
        uint slotBorder = Color.Rgba(45, 58, 74, 200);

        Overlay.Rect(x, y, w, h, Color.Rgba(10, 14, 20, 200));
        Overlay.Frame(x, y, w, h, Color.Rgba(65, 85, 110, 220), 1f);

        string carLabel = (string.IsNullOrEmpty(Car.Name) ? (string.IsNullOrEmpty(Car.Model) ? "VEHICLE" : Car.Model) : Car.Name).ToUpperInvariant();
        if (carLabel.Length > 24) carLabel = carLabel[..24];
        Overlay.Text(x + 10f, y + 8f, carLabel, Color.Cyan, 1.6f, shadow: false);
        Overlay.Text(x + 10f, y + 24f, $"{Car.SpeedKmh:0} KM/H ({Car.SpeedMph:0} MPH)  G:[{Car.GearName}]", Color.White, 1.8f, shadow: false);

        float rpmRatio = Math.Clamp(Car.Rpm / MathF.Max(1f, Car.MaxRpm), 0f, 1f);
        uint rpmCol = rpmRatio > 0.88f ? Color.Red : (rpmRatio > 0.7f ? Color.Yellow : Color.Green);
        Overlay.Text(x + 10f, y + 46f, $"RPM {Car.Rpm:0}/{Car.MaxRpm:0}", Color.Gray, 1.5f, shadow: false);
        Overlay.Bar(x + 10f, y + 60f, w - 20f, 10f, rpmRatio, rpmCol, slotBg, slotBorder);

        (string Label, float Val, uint Col)[] rows =
        [
            ("THR", Car.Throttle, Color.Green),
            ("BRK", Car.Brake, Color.Red),
            ("CLT", Car.Clutch, Color.Yellow),
        ];

        float ry = y + 80f;
        foreach (var (lbl, val, col) in rows)
        {
            Overlay.Text(x + 10f, ry, $"{lbl} {val * 100f,3:0}%", Color.White, 1.4f, shadow: false);
            Overlay.Bar(x + 92f, ry + 1f, w - 104f, 9f, val, col, slotBg, slotBorder);
            ry += 18f;
        }

        float steer = Math.Clamp(Car.Steer, -1f, 1f);
        float sx = x + 92f, swBar = w - 104f, mid = sx + swBar * 0.5f;
        Overlay.Text(x + 10f, ry, $"STR {steer * 100f,+4:0}%", Color.White, 1.4f, shadow: false);
        Overlay.Rect(sx, ry + 1f, swBar, 9f, slotBg);
        Overlay.Frame(sx, ry + 1f, swBar, 9f, slotBorder, 1f);
        if (steer >= 0f)
            Overlay.Rect(mid, ry + 2f, (swBar * 0.5f - 1f) * steer, 7f, Color.Cyan);
        else
        {
            float bw = (swBar * 0.5f - 1f) * (-steer);
            Overlay.Rect(mid - bw, ry + 2f, bw, 7f, Color.Cyan);
        }
        Overlay.Rect(mid, ry + 1f, 1f, 9f, Color.White);

        Vec3 gf = Car.GForce;
        Vec3 pos = Car.Pos;
        Overlay.Text(x + 10f, y + 158f, $"G-LAT: {gf.X,+5:F2}  G-LON: {gf.Z,+5:F2}", Color.Gray, 1.5f, shadow: false);
        Overlay.Text(x + 10f, y + 178f, $"XYZ: {pos.X,6:F1} {pos.Y,5:F1} {pos.Z,6:F1}", Color.Gray, 1.5f, shadow: false);
    }
}
