using System.Globalization;

namespace D3ML;

/// <summary>Lightweight 3D vector (+Y is UP in DiRT 3 world space).</summary>
public readonly record struct Vec3(float X, float Y, float Z)
{
    public static readonly Vec3 Zero = new(0f, 0f, 0f);
    public static readonly Vec3 Up = new(0f, 1f, 0f);
    public static readonly Vec3 Down = new(0f, -1f, 0f);
    public static readonly Vec3 Forward = new(0f, 0f, 1f);
    public static readonly Vec3 Right = new(1f, 0f, 0f);

    public float Length => MathF.Sqrt(X * X + Y * Y + Z * Z);
    public float LengthSquared => X * X + Y * Y + Z * Z;

    public Vec3 Normalized(Vec3? fallback = null)
    {
        float len = Length;
        if (len < 1e-6f || !float.IsFinite(len))
            return fallback ?? Forward;
        return new Vec3(X / len, Y / len, Z / len);
    }

    public float Dot(Vec3 other) => X * other.X + Y * other.Y + Z * other.Z;

    public Vec3 Cross(Vec3 other) => new(
        Y * other.Z - Z * other.Y,
        Z * other.X - X * other.Z,
        X * other.Y - Y * other.X
    );

    public float Dist(Vec3 other) => (this - other).Length;
    public float DistanceTo(Vec3 other) => (this - other).Length;

    public Vec3 Lerp(Vec3 other, float t) => new(
        X + (other.X - X) * t,
        Y + (other.Y - Y) * t,
        Z + (other.Z - Z) * t
    );

    public Vec3 Flat() => new(X, 0f, Z);
    public Vec3 WithX(float x) => new(x, Y, Z);
    public Vec3 WithY(float y) => new(X, y, Z);
    public Vec3 WithZ(float z) => new(X, Y, z);

    public static Vec3 operator +(Vec3 a, Vec3 b) => new(a.X + b.X, a.Y + b.Y, a.Z + b.Z);
    public static Vec3 operator -(Vec3 a, Vec3 b) => new(a.X - b.X, a.Y - b.Y, a.Z - b.Z);
    public static Vec3 operator -(Vec3 v) => new(-v.X, -v.Y, -v.Z);
    public static Vec3 operator *(Vec3 v, float s) => new(v.X * s, v.Y * s, v.Z * s);
    public static Vec3 operator *(float s, Vec3 v) => new(v.X * s, v.Y * s, v.Z * s);
    public static Vec3 operator *(Vec3 a, Vec3 b) => new(a.X * b.X, a.Y * b.Y, a.Z * b.Z);
    public static Vec3 operator /(Vec3 v, float s) => new(v.X / s, v.Y / s, v.Z / s);
    public static Vec3 operator /(Vec3 a, Vec3 b) => new(a.X / b.X, a.Y / b.Y, a.Z / b.Z);

    public override string ToString() => $"Vec3({X:F3}, {Y:F3}, {Z:F3})";
}

/// <summary>0xAARRGGBB color constants and constructors for Overlay drawing.</summary>
public static class Color
{
    public const uint White = 0xFFFFFFFF;
    public const uint Black = 0xFF000000;
    public const uint Red = 0xFFFF3838;
    public const uint Green = 0xFF32E875;
    public const uint Blue = 0xFF3A8DFF;
    public const uint Cyan = 0xFF00D4FF;
    public const uint Yellow = 0xFFFFD83A;
    public const uint Orange = 0xFFFF8C2B;
    public const uint Magenta = 0xFFE84DFF;
    public const uint Gray = 0xFF8C9BAE;
    public const uint DarkBg = 0xBE0A0E14;
    public const uint Transparent = 0x00000000;

    public static uint Rgba(int r, int g, int b, int a = 255) =>
        ((uint)(a & 0xFF) << 24)
        | ((uint)(r & 0xFF) << 16)
        | ((uint)(g & 0xFF) << 8)
        | (uint)(b & 0xFF);

    public static uint Rgb(int r, int g, int b, int a = 255) => Rgba(r, g, b, a);

    public static uint Hex(string code, byte a = 255)
    {
        var span = code.AsSpan().TrimStart('#');
        if (span.Length == 6 && uint.TryParse(span, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out uint rgb))
            return ((uint)a << 24) | rgb;
        if (span.Length == 8 && uint.TryParse(span, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out uint argb))
            return argb;
        throw new ArgumentException($"Invalid hex color: {code}", nameof(code));
    }
}
