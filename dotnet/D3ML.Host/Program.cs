using System.Reflection;
using System.Runtime.Loader;
using System.Text;

namespace D3ML.Host;

internal static class Program
{
    private static string? _roslynDir;

    private static int Main(string[] args)
    {
        AssemblyLoadContext.Default.Resolving += ResolveRoslynAssembly;

        string modsDir = AppContext.BaseDirectory;
        string? looseDir = null;
        bool watch = true;

        for (int i = 0; i < args.Length; i++)
        {
            if (args[i] == "--mods-dir" && i + 1 < args.Length)
                modsDir = Path.GetFullPath(args[++i]);
            else if (args[i] == "--loose-dir" && i + 1 < args.Length)
                looseDir = Path.GetFullPath(args[++i]);
            else if (args[i] == "--no-watch")
                watch = false;
        }

        if (looseDir == null)
        {
            string candidate = Path.Combine(modsDir, "src");
            if (Directory.Exists(candidate))
                looseDir = candidate;
        }

        return RunHostLoop(modsDir, looseDir, watch);
    }

    private static int RunHostLoop(string modsDir, string? looseDir, bool watch)
    {
        if (!Game.WaitUntilRunning(timeoutSeconds: 20.0))
        {
            Console.Error.WriteLine("DiRT 3 (script_bridge.dll) is not running.");
            return 1;
        }

        InstallConsoleForwarder();

        LoadedModSet activeSet = LoadAndInit(modsDir, looseDir);
        bool wasInRace = false;
        float dt = 1f / 60f;
        long reloadCheckTimerMs = 0;

        try
        {
            while (Game.IsRunning())
            {
                if (watch)
                {
                    long nowMs = Environment.TickCount64;
                    if (nowMs - reloadCheckTimerMs >= 500)
                    {
                        reloadCheckTimerMs = nowMs;
                        if (ModDiscovery.HasChanges(activeSet, modsDir, looseDir))
                        {
                            Thread.Sleep(150); // allow compiler/IDE to finish flushing DLL/PDB
                            Game.Log("Detected mod changes, reloading ModSystems...");
                            UnloadMods(activeSet);
                            wasInRace = false;
                            activeSet = LoadAndInit(modsDir, looseDir);
                        }
                    }
                }

                bool inRace = Game.InRace();
                if (inRace && !wasInRace)
                {
                    foreach (var mod in activeSet.Mods)
                    {
                        if (!mod.Enabled) continue;
                        try { mod.OnRaceStart(); }
                        catch (Exception ex) { Game.Error($"[{mod.Name}.OnRaceStart] {ex.Message}"); }
                    }
                }
                else if (!inRace && wasInRace)
                {
                    foreach (var mod in activeSet.Mods)
                    {
                        if (!mod.Enabled) continue;
                        try { mod.OnRaceEnd(); }
                        catch (Exception ex) { Game.Error($"[{mod.Name}.OnRaceEnd] {ex.Message}"); }
                    }
                }
                wasInRace = inRace;

                foreach (var mod in activeSet.Mods)
                {
                    if (!mod.Enabled) continue;
                    try { mod.Update(dt); }
                    catch (Exception ex) { Game.Error($"[{mod.Name}.Update] {ex.Message}"); }
                }

                dt = Game.Tick();
            }
        }
        finally
        {
            UnloadMods(activeSet);
        }

        return 0;
    }

    private static LoadedModSet LoadAndInit(string modsDir, string? looseDir)
    {
        LoadedModSet set;
        try
        {
            set = ModDiscovery.LoadFromDirectory(modsDir, looseDir);
        }
        catch (Exception ex)
        {
            Game.Error($"Failed to discover mods: {ex.Message}");
            return new LoadedModSet();
        }

        Game.Log($"Discovered {set.Mods.Count} ModSystem(s): {string.Join(", ", set.Mods.Select(m => m.Name))}");
        foreach (var mod in set.Mods)
        {
            if (!mod.Enabled) continue;
            try
            {
                mod.OnLoad();
            }
            catch (Exception ex)
            {
                Game.Error($"[{mod.Name}.OnLoad] {ex.Message}");
            }
        }
        return set;
    }

    private static void UnloadMods(LoadedModSet set)
    {
        for (int i = set.Mods.Count - 1; i >= 0; i--)
        {
            var mod = set.Mods[i];
            try { mod.OnUnload(); }
            catch (Exception ex) { Game.Error($"[{mod.Name}.OnUnload] {ex.Message}"); }
        }

        Car.ResetOverrides();
        Game.Fov = null;
        Game.LockCamera = null;
        Overlay.Clear();
        set.Mods.Clear();
        set.Context?.Unload();
    }

    private static void InstallConsoleForwarder()
    {
        Console.SetOut(new BridgeTextWriter(Console.Out, isError: false));
        Console.SetError(new BridgeTextWriter(Console.Error, isError: true));
    }

    private sealed class BridgeTextWriter(TextWriter inner, bool isError) : TextWriter
    {
        private readonly StringBuilder _buf = new();
        public override Encoding Encoding => Encoding.UTF8;

        public override void Write(char value)
        {
            inner.Write(value);
            if (value == '\n') FlushLine();
            else if (value != '\r') _buf.Append(value);
        }

        public override void WriteLine(string? value)
        {
            inner.WriteLine(value);
            if (!string.IsNullOrEmpty(value)) _buf.Append(value);
            FlushLine();
        }

        private void FlushLine()
        {
            if (_buf.Length == 0) return;
            string line = _buf.ToString();
            _buf.Clear();
            if (isError) Game.Warn(line);
            else Game.Log(line);
        }
    }

    private static Assembly? ResolveRoslynAssembly(AssemblyLoadContext ctx, AssemblyName name)
    {
        if (name.Name is not ("Microsoft.CodeAnalysis" or "Microsoft.CodeAnalysis.CSharp"))
            return null;

        string fileName = name.Name + ".dll";
        string local = Path.Combine(AppContext.BaseDirectory, fileName);
        if (File.Exists(local))
            return ctx.LoadFromAssemblyPath(local);

        _roslynDir ??= FindSdkRoslynDir();
        if (_roslynDir != null)
        {
            string candidate = Path.Combine(_roslynDir, fileName);
            if (File.Exists(candidate))
                return ctx.LoadFromAssemblyPath(candidate);
        }
        return null;
    }

    private static string? FindSdkRoslynDir()
    {
        var roots = new List<string>();
        string? envRoot = Environment.GetEnvironmentVariable("DOTNET_ROOT");
        if (!string.IsNullOrWhiteSpace(envRoot)) roots.Add(envRoot);
        string? procDir = Path.GetDirectoryName(Environment.ProcessPath);
        if (!string.IsNullOrEmpty(procDir)) roots.Add(procDir);
        roots.Add(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles), "dotnet"));

        foreach (string root in roots.Distinct(StringComparer.OrdinalIgnoreCase))
        {
            string sdkRoot = Path.Combine(root, "sdk");
            if (!Directory.Exists(sdkRoot)) continue;
            foreach (string sdk in Directory.GetDirectories(sdkRoot).OrderByDescending(Path.GetFileName, StringComparer.OrdinalIgnoreCase))
            {
                string bincore = Path.Combine(sdk, "Roslyn", "bincore");
                if (File.Exists(Path.Combine(bincore, "Microsoft.CodeAnalysis.CSharp.dll")))
                    return bincore;
            }
        }
        return null;
    }
}
