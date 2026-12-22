using System.Text.Json;
using System.Text.Json.Serialization;

namespace LightDriverSetup;

// one on-time of a light: on from StartMs up to (not including) EndMs
public sealed class Bar
{
    public int StartMs { get; set; }
    public int EndMs { get; set; }

    [JsonIgnore]
    public int DurationMs => EndMs - StartMs;
}

// one output port of a controller
public sealed class Light
{
    public string Name { get; set; } = "";
    // the controller output it drives, 1-16. Fixed to the light: dragging rows to reorder them
    // changes only where it shows. 0 (files from before this existed) = its place in the list
    public int Port { get; set; }
    public List<Bar> Bars { get; set; } = new();
    // on in the default pattern - what the controller shows whenever the pattern isn't playing.
    // True unless unticked, so files from before this existed keep the old "all on" between patterns
    public bool Default { get; set; } = true;

    public bool IsOnAt(int ms) => Bars.Any(b => b.StartMs <= ms && ms < b.EndMs);

    public void SortBars() => Bars.Sort((a, b) => a.StartMs.CompareTo(b.StartMs));
}

// one LightDriverCode board - 16 lights, gets its own pattern file
public sealed class LightController
{
    public string Name { get; set; } = "";
    // in display order - Light.Port says which output each one is
    public List<Light> Lights { get; set; } = new();

    public static LightController Create(string name)
    {
        var controller = new LightController { Name = name };
        for (int idx = 0; idx < PatternFile.Ports; idx++)
        {
            controller.Lights.Add(new Light { Name = $"Light {idx + 1}", Port = idx + 1 });
        }
        return controller;
    }

    // the light on output portIndex (0 = port 1)
    public Light ByPort(int portIndex) => Lights.First(l => l.Port == portIndex + 1);

    // make the ports 1-16 each used once: lights with a missing or repeated port get the free
    // ones in list order (so an old file keeps port = place in the list)
    public void FixPorts()
    {
        var used = new HashSet<int>();
        var needPort = new List<Light>();
        foreach (var light in Lights)
        {
            if (light.Port >= 1 && light.Port <= PatternFile.Ports && used.Add(light.Port))
            {
                continue;
            }
            needPort.Add(light);
        }
        var free = Enumerable.Range(1, PatternFile.Ports).Where(p => !used.Contains(p)).GetEnumerator();
        foreach (var light in needPort)
        {
            free.MoveNext();
            light.Port = free.Current;
        }
    }
}

// the whole sequence: every controller runs a pattern of the same length (saved as .ldseq, JSON)
public sealed class Project
{
    public const int StepMs = 100;            // editing grid
    public const int MinLengthMs = StepMs;
    public const int MaxLengthMs = 3600000;   // one hour

    private static readonly JsonSerializerOptions JsonOptions = new() { WriteIndented = true };

    public int Version { get; set; } = 1;
    public int LengthMs { get; set; } = 10000;
    public List<LightController> Controllers { get; set; } = new();

    public static Project CreateDefault()
    {
        var project = new Project();
        project.Controllers.Add(LightController.Create("Controller 1"));
        return project;
    }

    public string ToJson() => JsonSerializer.Serialize(this, JsonOptions);

    public static Project FromJson(string json)
    {
        var project = JsonSerializer.Deserialize<Project>(json, JsonOptions)
                      ?? throw new InvalidDataException("The file is empty.");
        project.Normalize();
        return project;
    }

    // change the sequence length - on-times past the new end are cut off
    public void SetLength(int ms)
    {
        LengthMs = Math.Clamp(ms, MinLengthMs, MaxLengthMs);
        ClipBars();
    }

    // repair anything a hand-edited or older file could hold: 16 lights per controller on ports 1-16, bars
    // sorted with no overlaps, nothing past the end of the sequence
    public void Normalize()
    {
        LengthMs = Math.Clamp(LengthMs, MinLengthMs, MaxLengthMs);
        Controllers ??= new();
        if (Controllers.Count == 0)
        {
            Controllers.Add(LightController.Create("Controller 1"));
        }
        foreach (var controller in Controllers)
        {
            controller.Name ??= "";
            controller.Lights ??= new();
            controller.Lights.RemoveAll(l => l == null);
            while (controller.Lights.Count < PatternFile.Ports)
            {
                controller.Lights.Add(new Light { Name = $"Light {controller.Lights.Count + 1}" });
            }
            if (controller.Lights.Count > PatternFile.Ports)
            {
                controller.Lights.RemoveRange(PatternFile.Ports, controller.Lights.Count - PatternFile.Ports);
            }
            controller.FixPorts();
            foreach (var light in controller.Lights)
            {
                light.Name ??= "";
                light.Bars ??= new();
                light.Bars.RemoveAll(b => b == null || b.EndMs <= b.StartMs);
                light.SortBars();
                var merged = new List<Bar>();
                foreach (var bar in light.Bars)
                {
                    if (merged.Count > 0 && bar.StartMs <= merged[^1].EndMs)
                    {
                        merged[^1].EndMs = Math.Max(merged[^1].EndMs, bar.EndMs);
                    }
                    else
                    {
                        merged.Add(bar);
                    }
                }
                light.Bars = merged;
            }
        }
        ClipBars();
    }

    private void ClipBars()
    {
        foreach (var light in Controllers.SelectMany(c => c.Lights))
        {
            light.Bars.RemoveAll(b => b.StartMs >= LengthMs || b.EndMs <= 0);
            foreach (var bar in light.Bars)
            {
                bar.StartMs = Math.Max(0, bar.StartMs);
                bar.EndMs = Math.Min(LengthMs, bar.EndMs);
            }
        }
    }
}
