using D3ML.Internal;

namespace D3ML;

/// <summary>Keyboard input helper (edge-triggered Pressed/Released and level-triggered Held).</summary>
public static unsafe class Key
{
    public static bool RequireFocus { get; set; } = true;

    public const int MouseLeft = 0x01;
    public const int MouseRight = 0x02;
    public const int MouseMiddle = 0x04;
    public const int Mouse4 = 0x05;
    public const int Mouse5 = 0x06;

    public const int Backspace = 0x08;
    public const int Tab = 0x09;
    public const int Enter = 0x0D;
    public const int Shift = 0x10;
    public const int Ctrl = 0x11;
    public const int Alt = 0x12;
    public const int Caps = 0x14;
    public const int Esc = 0x1B;
    public const int Space = 0x20;
    public const int PageUp = 0x21;
    public const int PageDown = 0x22;
    public const int End = 0x23;
    public const int Home = 0x24;
    public const int Left = 0x25;
    public const int Up = 0x26;
    public const int Right = 0x27;
    public const int Down = 0x28;
    public const int Insert = 0x2D;
    public const int Delete = 0x2E;

    public const int D0 = 0x30, D1 = 0x31, D2 = 0x32, D3 = 0x33, D4 = 0x34,
                     D5 = 0x35, D6 = 0x36, D7 = 0x37, D8 = 0x38, D9 = 0x39;

    public const int A = 0x41, B = 0x42, C = 0x43, D = 0x44, E = 0x45, F = 0x46, G = 0x47,
                     H = 0x48, I = 0x49, J = 0x4A, K = 0x4B, L = 0x4C, M = 0x4D, N = 0x4E,
                     O = 0x4F, P = 0x50, Q = 0x51, R = 0x52, S = 0x53, T = 0x54, U = 0x55,
                     V = 0x56, W = 0x57, X = 0x58, Y = 0x59, Z = 0x5A;

    public const int Num0 = 0x60, Num1 = 0x61, Num2 = 0x62, Num3 = 0x63, Num4 = 0x64,
                     Num5 = 0x65, Num6 = 0x66, Num7 = 0x67, Num8 = 0x68, Num9 = 0x69;

    public const int F1 = 0x70, F2 = 0x71, F3 = 0x72, F4 = 0x73, F5 = 0x74, F6 = 0x75,
                     F7 = 0x76, F8 = 0x77, F9 = 0x78, F10 = 0x79, F11 = 0x7A, F12 = 0x7B;

    public const int LShift = 0xA0;
    public const int RShift = 0xA1;
    public const int LCtrl = 0xA2;
    public const int RCtrl = 0xA3;
    public const int LAlt = 0xA4;
    public const int RAlt = 0xA5;

    public const int Plus = 0xBB;
    public const int Minus = 0xBD;
    public const int Tilde = 0xC0;
    public const int LBracket = 0xDB;
    public const int RBracket = 0xDD;

    private static byte[] _curr = new byte[256];
    private static byte[] _prev = new byte[256];
    private static bool _initialized;

    private static void SyncIfNeeded()
    {
        if (!_initialized)
        {
            AdvanceTick();
            Array.Copy(_curr, _prev, 256);
        }
    }

    internal static void AdvanceTick()
    {
        (_prev, _curr) = (_curr, _prev);
        var hdr = SharedBridge.Instance.GetHeader();
        if (hdr == null || (RequireFocus && hdr->WindowFocused == 0))
        {
            Array.Clear(_curr);
        }
        else
        {
            for (int i = 0; i < 256; i++)
                _curr[i] = hdr->KeysDown[i];
        }
        _initialized = true;
    }

    public static bool Held(int vk)
    {
        SyncIfNeeded();
        return (uint)vk < 256 && _curr[vk] != 0;
    }

    public static bool IsDown(int vk) => Held(vk);

    public static bool Pressed(int vk)
    {
        SyncIfNeeded();
        return (uint)vk < 256 && _curr[vk] != 0 && _prev[vk] == 0;
    }

    public static bool Released(int vk)
    {
        SyncIfNeeded();
        return (uint)vk < 256 && _curr[vk] == 0 && _prev[vk] != 0;
    }

    public static bool Held(string name) => Held(Resolve(name));
    public static bool Pressed(string name) => Pressed(Resolve(name));
    public static bool Released(string name) => Released(Resolve(name));

    public static int Resolve(string name)
    {
        string n = name.Trim().ToUpperInvariant();
        if (n.Length == 1 && char.IsLetterOrDigit(n[0]))
            return n[0];
        if (n.StartsWith('F') && int.TryParse(n[1..], out int fn) && fn is >= 1 and <= 24)
            return F1 + fn - 1;
        return n switch
        {
            "SPACE" => Space,
            "LSHIFT" => LShift,
            "RSHIFT" => RShift,
            "SHIFT" => Shift,
            "LCTRL" => LCtrl,
            "RCTRL" => RCtrl,
            "CTRL" => Ctrl,
            "LALT" => LAlt,
            "RALT" => RAlt,
            "ALT" => Alt,
            "TAB" => Tab,
            "ENTER" or "RETURN" => Enter,
            "BACKSPACE" or "BACK" => Backspace,
            "ESC" or "ESCAPE" => Esc,
            "LEFT" => Left,
            "RIGHT" => Right,
            "UP" => Up,
            "DOWN" => DownKey,
            "PAGEUP" or "PAGE_UP" or "PGUP" => PageUp,
            "PAGEDOWN" or "PAGE_DOWN" or "PGDN" => PageDown,
            "HOME" => Home,
            "END" => End,
            "INSERT" => Insert,
            "DELETE" or "DEL" => Delete,
            "[" or "LBRACKET" => LBracket,
            "]" or "RBRACKET" => RBracket,
            "-" or "MINUS" => Minus,
            "=" or "PLUS" => Plus,
            "`" or "TILDE" => Tilde,
            _ => throw new ArgumentException($"Unknown key: {name}", nameof(name)),
        };
    }

    private const int DownKey = Up + 2;
}

/// <summary>Xbox / XInput gamepad helper.</summary>
public static unsafe class Pad
{
    public static bool RequireFocus { get; set; } = true;

    public const ushort DPadUp = 0x0001;
    public const ushort DPadDown = 0x0002;
    public const ushort DPadLeft = 0x0004;
    public const ushort DPadRight = 0x0008;
    public const ushort Start = 0x0010;
    public const ushort Back = 0x0020;
    public const ushort L3 = 0x0040;
    public const ushort R3 = 0x0080;
    public const ushort LB = 0x0100;
    public const ushort RB = 0x0200;
    public const ushort A = 0x1000;
    public const ushort B = 0x2000;
    public const ushort X = 0x4000;
    public const ushort Y = 0x8000;

    private static ushort _currButtons;
    private static ushort _prevButtons;
    private static bool _initialized;

    private static void SyncIfNeeded()
    {
        if (!_initialized)
        {
            AdvanceTick();
            _prevButtons = _currButtons;
        }
    }

    internal static void AdvanceTick()
    {
        _prevButtons = _currButtons;
        var hdr = SharedBridge.Instance.GetHeader();
        if (hdr == null || hdr->PadConnected == 0 || (RequireFocus && hdr->WindowFocused == 0))
            _currButtons = 0;
        else
            _currButtons = hdr->PadButtons;
        _initialized = true;
    }

    public static bool Connected
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return hdr != null && hdr->PadConnected != 0;
        }
    }

    public static bool Held(ushort buttonMask)
    {
        SyncIfNeeded();
        return (_currButtons & buttonMask) != 0;
    }

    public static bool Pressed(ushort buttonMask)
    {
        SyncIfNeeded();
        return (_currButtons & buttonMask) != 0 && (_prevButtons & buttonMask) == 0;
    }

    public static bool Released(ushort buttonMask)
    {
        SyncIfNeeded();
        return (_currButtons & buttonMask) == 0 && (_prevButtons & buttonMask) != 0;
    }

    public static float LT
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->PadConnected != 0) ? hdr->PadLt / 255f : 0f;
        }
    }

    public static float RT
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->PadConnected != 0) ? hdr->PadRt / 255f : 0f;
        }
    }

    private static float ApplyDeadzone(short raw, int deadzone = 7000) =>
        Math.Abs((int)raw) < deadzone ? 0f : Math.Clamp(raw / 32767f, -1f, 1f);

    public static (float X, float Y) LeftStick
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->PadConnected != 0)
                ? (ApplyDeadzone(hdr->PadLx), ApplyDeadzone(hdr->PadLy))
                : (0f, 0f);
        }
    }

    public static (float X, float Y) RightStick
    {
        get
        {
            var hdr = SharedBridge.Instance.GetHeader();
            return (hdr != null && hdr->PadConnected != 0)
                ? (ApplyDeadzone(hdr->PadRx), ApplyDeadzone(hdr->PadRy))
                : (0f, 0f);
        }
    }
}
