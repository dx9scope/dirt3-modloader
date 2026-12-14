using System.Reflection;
using System.Runtime.Loader;
using System.Text;
using Microsoft.CodeAnalysis;
using Microsoft.CodeAnalysis.CSharp;

namespace D3ML.Host;

internal sealed class ModLoadContext : AssemblyLoadContext
{
    private readonly string _probeDir;

    public ModLoadContext(string probeDir) : base(isCollectible: true)
    {
        _probeDir = probeDir;
    }

    protected override Assembly? Load(AssemblyName assemblyName)
    {
        if (string.Equals(assemblyName.Name, "D3ML", StringComparison.OrdinalIgnoreCase))
            return typeof(ModSystem).Assembly;

        string candidate = Path.Combine(_probeDir, assemblyName.Name + ".dll");
        if (File.Exists(candidate))
            return LoadFromStream(new MemoryStream(File.ReadAllBytes(candidate)));

        return null;
    }
}

public sealed class LoadedModSet
{
    internal ModLoadContext? Context { get; init; }
    public List<ModSystem> Mods { get; init; } = [];
    public Dictionary<string, DateTime> WatchedFiles { get; init; } = new(StringComparer.OrdinalIgnoreCase);

    public void Unload()
    {
        Mods.Clear();
        Context?.Unload();
    }
}

public static class ModDiscovery
{
    public static LoadedModSet LoadFromDirectory(string modsDir, string? looseScriptsDir = null)
    {
        var result = new LoadedModSet();
        var ctx = new ModLoadContext(modsDir);
        var loadedAssemblies = new List<Assembly>();

        if (Directory.Exists(modsDir))
        {
            foreach (string dllPath in Directory.EnumerateFiles(modsDir, "*.dll", SearchOption.TopDirectoryOnly).OrderBy(p => p, StringComparer.OrdinalIgnoreCase))
            {
                string fileName = Path.GetFileName(dllPath);
                if (IsHostOrFrameworkDll(fileName))
                    continue;

                byte[] bytes = File.ReadAllBytes(dllPath);
                string pdbPath = Path.ChangeExtension(dllPath, ".pdb");
                Assembly asm = File.Exists(pdbPath)
                    ? ctx.LoadFromStream(new MemoryStream(bytes), new MemoryStream(File.ReadAllBytes(pdbPath)))
                    : ctx.LoadFromStream(new MemoryStream(bytes));

                if (ContainsModSystemTypes(asm))
                {
                    loadedAssemblies.Add(asm);
                    result.WatchedFiles[dllPath] = File.GetLastWriteTimeUtc(dllPath);
                }
            }
        }

        if (!string.IsNullOrEmpty(looseScriptsDir) && Directory.Exists(looseScriptsDir))
        {
            var csFiles = Directory.EnumerateFiles(looseScriptsDir, "*.cs", SearchOption.TopDirectoryOnly)
                .Where(p => !Path.GetFileName(p).StartsWith('_'))
                .OrderBy(p => p, StringComparer.OrdinalIgnoreCase)
                .ToList();

            if (csFiles.Count > 0)
            {
                foreach (string f in csFiles)
                    result.WatchedFiles[f] = File.GetLastWriteTimeUtc(f);

                Assembly? scriptAsm = CompileLooseMods(csFiles, ctx);
                if (scriptAsm != null)
                    loadedAssemblies.Add(scriptAsm);
            }
        }

        foreach (Assembly asm in loadedAssemblies)
        {
            Type[] types;
            try { types = asm.GetTypes(); }
            catch (ReflectionTypeLoadException ex)
            {
                types = ex.Types.Where(t => t != null).Cast<Type>().ToArray();
            }

            foreach (Type type in types)
            {
                if (type.IsAbstract || !type.IsSubclassOf(typeof(ModSystem)))
                    continue;

                if (Activator.CreateInstance(type) is ModSystem mod)
                    result.Mods.Add(mod);
            }
        }

        result.Mods.Sort((a, b) =>
        {
            int p = a.Priority.CompareTo(b.Priority);
            return p != 0 ? p : string.Compare(a.Name, b.Name, StringComparison.OrdinalIgnoreCase);
        });

        return new LoadedModSet
        {
            Context = ctx,
            Mods = result.Mods,
            WatchedFiles = result.WatchedFiles,
        };
    }

    public static bool HasChanges(LoadedModSet current, string modsDir, string? looseScriptsDir)
    {
        var expected = new Dictionary<string, DateTime>(StringComparer.OrdinalIgnoreCase);

        if (Directory.Exists(modsDir))
        {
            foreach (string dllPath in Directory.EnumerateFiles(modsDir, "*.dll", SearchOption.TopDirectoryOnly))
            {
                string fileName = Path.GetFileName(dllPath);
                if (IsHostOrFrameworkDll(fileName)) continue;
                if (current.WatchedFiles.ContainsKey(dllPath))
                    expected[dllPath] = File.GetLastWriteTimeUtc(dllPath);
            }
        }

        if (!string.IsNullOrEmpty(looseScriptsDir) && Directory.Exists(looseScriptsDir))
        {
            foreach (string cs in Directory.EnumerateFiles(looseScriptsDir, "*.cs", SearchOption.TopDirectoryOnly))
            {
                if (!Path.GetFileName(cs).StartsWith('_'))
                    expected[cs] = File.GetLastWriteTimeUtc(cs);
            }
        }

        if (expected.Count != current.WatchedFiles.Count)
            return true;

        foreach (var (path, ts) in expected)
        {
            if (!current.WatchedFiles.TryGetValue(path, out DateTime prev) || prev != ts)
                return true;
        }
        return false;
    }

    private static bool IsHostOrFrameworkDll(string fileName) =>
        fileName.Equals("D3ML.dll", StringComparison.OrdinalIgnoreCase)
        || fileName.Equals("D3ML.Host.dll", StringComparison.OrdinalIgnoreCase)
        || fileName.StartsWith("Microsoft.", StringComparison.OrdinalIgnoreCase)
        || fileName.StartsWith("System.", StringComparison.OrdinalIgnoreCase);

    private static bool ContainsModSystemTypes(Assembly asm)
    {
        try
        {
            return asm.GetTypes().Any(t => !t.IsAbstract && t.IsSubclassOf(typeof(ModSystem)));
        }
        catch
        {
            return false;
        }
    }

    private static Assembly? CompileLooseMods(List<string> csFiles, AssemblyLoadContext ctx)
    {
        var parseOpts = CSharpParseOptions.Default.WithLanguageVersion(LanguageVersion.Latest);
        var trees = new List<SyntaxTree>(csFiles.Count + 1)
        {
            CSharpSyntaxTree.ParseText(
                "global using System;\nglobal using System.Collections.Generic;\nglobal using System.IO;\nglobal using System.Linq;\nglobal using System.Threading;\nglobal using System.Threading.Tasks;\nglobal using D3ML;",
                parseOpts,
                path: "_GlobalUsings.cs"),
        };
        foreach (string path in csFiles)
            trees.Add(CSharpSyntaxTree.ParseText(File.ReadAllText(path, Encoding.UTF8), parseOpts, path: path));

        var refs = new List<MetadataReference>();
        var seen = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        if (AppContext.GetData("TRUSTED_PLATFORM_ASSEMBLIES") is string tpa)
        {
            foreach (string p in tpa.Split(Path.PathSeparator, StringSplitOptions.RemoveEmptyEntries))
            {
                if (Path.GetFileName(p).StartsWith("Microsoft.CodeAnalysis", StringComparison.OrdinalIgnoreCase))
                    continue;
                if (seen.Add(p) && File.Exists(p))
                    refs.Add(MetadataReference.CreateFromFile(p));
            }
        }
        string d3mlLoc = typeof(ModSystem).Assembly.Location;
        if (seen.Add(d3mlLoc) && File.Exists(d3mlLoc))
            refs.Add(MetadataReference.CreateFromFile(d3mlLoc));

        var comp = CSharpCompilation.Create(
            $"D3ML_LooseMods_{DateTime.UtcNow.Ticks}",
            trees,
            refs,
            new CSharpCompilationOptions(OutputKind.DynamicallyLinkedLibrary, optimizationLevel: OptimizationLevel.Release, allowUnsafe: true)
        );

        using var ms = new MemoryStream();
        var emit = comp.Emit(ms);
        if (!emit.Success)
        {
            foreach (var d in emit.Diagnostics.Where(d => d.Severity == DiagnosticSeverity.Error))
                Game.Error($"[LooseCS] {d}");
            return null;
        }
        ms.Position = 0;
        return ctx.LoadFromStream(ms);
    }
}
