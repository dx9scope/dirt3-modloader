namespace D3ML;

/// <summary>Base class for DiRT 3 C# mods discovered via reflection by D3ML.Host.</summary>
public abstract class ModSystem
{
    public virtual string Name => GetType().Name;
    public virtual int Priority => 0;
    public bool Enabled { get; set; } = true;

    public virtual void OnLoad() { }
    public virtual void Update(float deltaTime) { }
    public virtual void OnRaceStart() { }
    public virtual void OnRaceEnd() { }
    public virtual void OnUnload() { }
}
