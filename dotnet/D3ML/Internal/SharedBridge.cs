using System.Diagnostics;
using System.Runtime.InteropServices;
using System.Text;

namespace D3ML.Internal;

public sealed unsafe class SharedBridge
{
    public static readonly SharedBridge Instance = new();

    private const uint FileMapAllAccess = 0x000F001F;
    private const uint Synchronize = 0x00100000;
    private const uint ProcessQueryLimitedInformation = 0x1000;
    private const uint StillActive = 259;
    private const uint WaitObject0 = 0;
    private const uint WaitAbandoned = 0x80;

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr OpenFileMappingW(uint dwDesiredAccess, bool bInheritHandle, string lpName);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern void* MapViewOfFile(IntPtr hFileMappingObject, uint dwDesiredAccess, uint dwFileOffsetHigh, uint dwFileOffsetLow, nuint dwNumberOfBytesToMap);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool UnmapViewOfFile(void* lpBaseAddress);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr OpenEventW(uint dwDesiredAccess, bool bInheritHandle, string lpName);

    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)]
    private static extern IntPtr OpenMutexW(uint dwDesiredAccess, bool bInheritHandle, string lpName);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool ReleaseMutex(IntPtr hMutex);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern uint WaitForSingleObject(IntPtr hHandle, uint dwMilliseconds);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern IntPtr OpenProcess(uint dwDesiredAccess, bool bInheritHandle, uint dwProcessId);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool GetExitCodeProcess(IntPtr hProcess, out uint lpExitCode);

    [DllImport("kernel32.dll", SetLastError = true)]
    private static extern bool CloseHandle(IntPtr hObject);

    private IntPtr _hMap;
    private void* _view;
    private IntPtr _hEvt0;
    private IntPtr _hEvt1;
    private IntPtr _hPhysEvt;
    private IntPtr _hMutex;
    private int _slotIdx = -1;
    private readonly uint _pid = (uint)Environment.ProcessId;
    private long _lastPidCheckTick;
    private ulong _lastWaitSeq;
    private ulong _lastTelFrame = ulong.MaxValue;
    private readonly D3MLCarState[] _cachedCars = new D3MLCarState[BridgeConstants.MaxCars];
    private int _cachedCarCount;
    private readonly object _lock = new();

    private SharedBridge()
    {
        AppDomain.CurrentDomain.ProcessExit += (_, _) => Disconnect();
    }

    public int SlotIndex => _slotIdx;

    private static bool IsPidAlive(uint pid)
    {
        if (pid == 0) return false;
        IntPtr h = OpenProcess(ProcessQueryLimitedInformation, false, pid);
        if (h == IntPtr.Zero)
            return Marshal.GetLastWin32Error() == 5;
        try
        {
            return GetExitCodeProcess(h, out uint code) && code == StillActive;
        }
        finally
        {
            CloseHandle(h);
        }
    }

    public bool EnsureConnected()
    {
        lock (_lock)
        {
            if (_view != null)
            {
                long nowTicks = Stopwatch.GetTimestamp();
                if ((nowTicks - _lastPidCheckTick) >= Stopwatch.Frequency / 4)
                {
                    _lastPidCheckTick = nowTicks;
                    var hdr = (D3MLSharedHeader*)_view;
                    if (!IsPidAlive(Volatile.Read(ref hdr->GamePid)))
                    {
                        DisconnectLocked();
                        return false;
                    }
                }
                return true;
            }

            IntPtr hMap = OpenFileMappingW(FileMapAllAccess, false, BridgeConstants.ShmName);
            if (hMap == IntPtr.Zero) return false;

            void* view = MapViewOfFile(hMap, FileMapAllAccess, 0, 0, (nuint)BridgeConstants.TotalShmSize);
            if (view == null)
            {
                CloseHandle(hMap);
                return false;
            }

            var header = (D3MLSharedHeader*)view;
            if (header->Magic != BridgeConstants.Magic
                || header->Version != BridgeConstants.Version
                || header->StructSize != BridgeConstants.TotalShmSize
                || !IsPidAlive(header->GamePid))
            {
                UnmapViewOfFile(view);
                CloseHandle(hMap);
                return false;
            }

            IntPtr hEvt0 = OpenEventW(Synchronize, false, BridgeConstants.FrameEvent0Name);
            IntPtr hEvt1 = OpenEventW(Synchronize, false, BridgeConstants.FrameEvent1Name);
            IntPtr hPhys = OpenEventW(Synchronize, false, BridgeConstants.PhysicsEventName);
            IntPtr hMtx = OpenMutexW(Synchronize, false, BridgeConstants.SlotMutexName);

            int slotIdx = ClaimSlot(view, hMtx);
            if (slotIdx < 0)
            {
                if (hEvt0 != IntPtr.Zero) CloseHandle(hEvt0);
                if (hEvt1 != IntPtr.Zero) CloseHandle(hEvt1);
                if (hPhys != IntPtr.Zero) CloseHandle(hPhys);
                if (hMtx != IntPtr.Zero) CloseHandle(hMtx);
                UnmapViewOfFile(view);
                CloseHandle(hMap);
                return false;
            }

            _hMap = hMap;
            _view = view;
            _hEvt0 = hEvt0;
            _hEvt1 = hEvt1;
            _hPhysEvt = hPhys;
            _hMutex = hMtx;
            _slotIdx = slotIdx;
            _lastPidCheckTick = Stopwatch.GetTimestamp();
            _lastWaitSeq = Volatile.Read(ref header->FrameSeq);
            _lastTelFrame = ulong.MaxValue;
            return true;
        }
    }

    private int ClaimSlot(void* view, IntPtr hMtx)
    {
        if (hMtx != IntPtr.Zero)
        {
            uint w = WaitForSingleObject(hMtx, 50);
            if (w != WaitObject0 && w != WaitAbandoned) return -1;
        }
        try
        {
            byte* basePtr = (byte*)view + BridgeConstants.ClientsOffset;
            for (int i = 0; i < BridgeConstants.MaxClients; i++)
            {
                var cl = (D3MLClientSlot*)(basePtr + i * sizeof(D3MLClientSlot));
                if (Volatile.Read(ref cl->Active) == 0 || !IsPidAlive(Volatile.Read(ref cl->Pid)))
                {
                    NativeMemory.Clear(cl, (nuint)sizeof(D3MLClientSlot));
                    cl->Pid = _pid;
                    cl->HeartbeatMs = (ulong)Environment.TickCount64;
                    Thread.MemoryBarrier();
                    Volatile.Write(ref cl->Active, 1u);
                    return i;
                }
            }
            return -1;
        }
        finally
        {
            if (hMtx != IntPtr.Zero) ReleaseMutex(hMtx);
        }
    }

    public void Disconnect()
    {
        lock (_lock)
        {
            DisconnectLocked();
        }
    }

    private void DisconnectLocked()
    {
        if (_view != null && _slotIdx >= 0 && _slotIdx < BridgeConstants.MaxClients)
        {
            var cl = (D3MLClientSlot*)((byte*)_view + BridgeConstants.ClientsOffset + _slotIdx * sizeof(D3MLClientSlot));
            if (cl->Pid == _pid)
            {
                cl->HasGravity = 0;
                cl->HasNoclip = 0;
                cl->HasFreeze = 0;
                cl->HasFov = 0;
                cl->HasLockCamera = 0;
                cl->HasThrottle = 0;
                cl->HasBrake = 0;
                cl->HasSteer = 0;
                cl->HasClutch = 0;
                cl->HasAccel = 0;
                cl->HasVelOverride = 0;
                cl->HasAngVelOverride = 0;
                cl->VelNoclipStep = 0;
                cl->GravityAll = 0;
                cl->OverlayCount = 0;
                cl->OverlaySeq += 2;
                cl->WorldCount = 0;
                cl->WorldSeq += 2;
                Thread.MemoryBarrier();
                Volatile.Write(ref cl->Active, 0u);
            }
        }

        _slotIdx = -1;
        if (_view != null) { UnmapViewOfFile(_view); _view = null; }
        if (_hMap != IntPtr.Zero) { CloseHandle(_hMap); _hMap = IntPtr.Zero; }
        if (_hEvt0 != IntPtr.Zero) { CloseHandle(_hEvt0); _hEvt0 = IntPtr.Zero; }
        if (_hEvt1 != IntPtr.Zero) { CloseHandle(_hEvt1); _hEvt1 = IntPtr.Zero; }
        if (_hPhysEvt != IntPtr.Zero) { CloseHandle(_hPhysEvt); _hPhysEvt = IntPtr.Zero; }
        if (_hMutex != IntPtr.Zero) { CloseHandle(_hMutex); _hMutex = IntPtr.Zero; }
    }

    public D3MLSharedHeader* GetHeader() => EnsureConnected() ? (D3MLSharedHeader*)_view : null;

    public D3MLClientSlot* GetSlot()
    {
        if (!EnsureConnected() || _slotIdx < 0) return null;
        return (D3MLClientSlot*)((byte*)_view + BridgeConstants.ClientsOffset + _slotIdx * sizeof(D3MLClientSlot));
    }

    public void TouchHeartbeat()
    {
        var cl = GetSlot();
        if (cl != null) cl->HeartbeatMs = (ulong)Environment.TickCount64;
    }

    public bool SendCommand(CommandType type, int carIdx = -1, uint flags = 0, float f0 = 0, float f1 = 0, float f2 = 0, float f3 = 0, string? text = null)
    {
        var cl = GetSlot();
        if (cl == null) return false;

        uint w = Volatile.Read(ref cl->CmdWrite);
        uint r = Volatile.Read(ref cl->CmdRead);
        if ((w - r) >= BridgeConstants.MaxCommands) return false;

        var cmdPtr = (D3MLCommand*)((byte*)cl + BridgeConstants.ClientCmdsOffset + (w % BridgeConstants.MaxCommands) * sizeof(D3MLCommand));
        cmdPtr->Type = (uint)type;
        cmdPtr->CarIdx = carIdx;
        cmdPtr->Flags = flags;
        cmdPtr->F[0] = f0;
        cmdPtr->F[1] = f1;
        cmdPtr->F[2] = f2;
        cmdPtr->F[3] = f3;

        NativeMemory.Clear(cmdPtr->Text, 52);
        if (!string.IsNullOrEmpty(text))
        {
            var bytes = Encoding.UTF8.GetBytes(text);
            int len = Math.Min(bytes.Length, 51);
            Marshal.Copy(bytes, 0, (IntPtr)cmdPtr->Text, len);
        }

        Thread.MemoryBarrier();
        Volatile.Write(ref cl->CmdWrite, w + 1);
        return true;
    }

    public void FlushOverlay(IReadOnlyList<D3MLOverlayCmd> cmds)
    {
        var cl = GetSlot();
        if (cl == null) return;

        int cnt = Math.Min(cmds.Count, BridgeConstants.MaxOverlayCmds);
        uint seq = Volatile.Read(ref cl->OverlaySeq);
        if ((seq & 1) == 0) seq++;
        Volatile.Write(ref cl->OverlaySeq, seq);
        Thread.MemoryBarrier();

        cl->OverlayCount = (uint)cnt;
        var dst = (D3MLOverlayCmd*)((byte*)cl + BridgeConstants.ClientOverlayCmdsOffset);
        for (int i = 0; i < cnt; i++)
            dst[i] = cmds[i];

        Thread.MemoryBarrier();
        Volatile.Write(ref cl->OverlaySeq, seq + 1);
    }

    public void FlushWorld3D(IReadOnlyList<D3MLWorldObj> objs)
    {
        var cl = GetSlot();
        if (cl == null) return;

        int cnt = Math.Min(objs.Count, BridgeConstants.MaxWorldObjs);
        uint seq = Volatile.Read(ref cl->WorldSeq);
        if ((seq & 1) == 0) seq++;
        Volatile.Write(ref cl->WorldSeq, seq);
        Thread.MemoryBarrier();

        cl->WorldCount = (uint)cnt;
        var dst = (D3MLWorldObj*)((byte*)cl + BridgeConstants.ClientWorldObjsOffset);
        for (int i = 0; i < cnt; i++)
            dst[i] = objs[i];

        Thread.MemoryBarrier();
        Volatile.Write(ref cl->WorldSeq, seq + 1);
    }

    public int ReadCars(out D3MLCarState[] cars)
    {
        cars = _cachedCars;
        var hdr = GetHeader();
        if (hdr == null) return 0;

        ulong curFrame = Volatile.Read(ref hdr->FrameSeq);
        if (curFrame == _lastTelFrame) return _cachedCarCount;

        var srcCars = (D3MLCarState*)((byte*)_view + BridgeConstants.CarsOffset);
        for (int attempt = 0; attempt < 4; attempt++)
        {
            uint s1 = Volatile.Read(ref hdr->TelemetrySeq);
            if ((s1 & 1) != 0) continue;
            Thread.MemoryBarrier();

            int count = (int)Math.Min(hdr->CarCount, (uint)BridgeConstants.MaxCars);
            for (int i = 0; i < count; i++)
                _cachedCars[i] = srcCars[i];
            for (int i = count; i < BridgeConstants.MaxCars; i++)
                _cachedCars[i] = default;

            Thread.MemoryBarrier();
            uint s2 = Volatile.Read(ref hdr->TelemetrySeq);
            if (s1 == s2)
            {
                _cachedCarCount = count;
                _lastTelFrame = curFrame;
                return count;
            }
        }
        return _cachedCarCount;
    }

    public bool TryGetCar(int carIdx, out D3MLCarState state)
    {
        int count = ReadCars(out var cars);
        int idx = carIdx < 0 ? 0 : carIdx;
        if (idx < count && idx < BridgeConstants.MaxCars && cars[idx].Valid != 0)
        {
            state = cars[idx];
            return true;
        }
        state = default;
        return false;
    }

    public bool WaitTick(bool waitPhysics = false, uint timeoutMs = 20)
    {
        if (!EnsureConnected())
        {
            Thread.Sleep(16);
            return false;
        }
        TouchHeartbeat();
        var hdr = (D3MLSharedHeader*)_view;
        if (hdr == null) return false;

        if (waitPhysics && _hPhysEvt != IntPtr.Zero)
        {
            WaitForSingleObject(_hPhysEvt, timeoutMs);
            _lastWaitSeq = Volatile.Read(ref hdr->FrameSeq);
            return true;
        }

        ulong cur = Volatile.Read(ref hdr->FrameSeq);
        if (cur == _lastWaitSeq)
        {
            IntPtr evt = ((cur + 1) & 1) == 0 ? _hEvt0 : _hEvt1;
            if (evt != IntPtr.Zero)
                WaitForSingleObject(evt, timeoutMs);
            else
                Thread.Sleep(16);
        }
        _lastWaitSeq = Volatile.Read(ref hdr->FrameSeq);
        return true;
    }

    public static string ReadFixedAscii(byte* ptr, int maxLen)
    {
        int len = 0;
        while (len < maxLen && ptr[len] != 0) len++;
        return len == 0 ? string.Empty : Encoding.UTF8.GetString(ptr, len);
    }
}
