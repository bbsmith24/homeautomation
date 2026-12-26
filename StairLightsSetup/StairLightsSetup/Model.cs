using System.Globalization;
using System.Text.Json;
using System.Text.Json.Serialization;

namespace StairLightsSetup;

// one on-time of a light: from StartMs up to (not including) EndMs, in one colour and brightness
public sealed class ColorBar
{
    public int StartMs { get; set; }
    public int EndMs { get; set; }
    public string Color { get; set; } = "#FFFFFF";   // #RRGGBB
    public int Brightness { get; set; } = 255;       // 0-255, as the controller uses it

    [JsonIgnore]
    public int DurationMs => EndMs - StartMs;

    [JsonIgnore]
    public Color Rgb
    {
        get => ParseColor(Color) ?? System.Drawing.Color.White;
        set => Color = $"#{value.R:X2}{value.G:X2}{value.B:X2}";
    }

    // what the controller sends to the LED: the colour scaled by the brightness
    [JsonIgnore]
    public Color Shown => System.Drawing.Color.FromArgb(Scale(Rgb.R), Scale(Rgb.G), Scale(Rgb.B));

    private int Scale(int value) => (value * Brightness + 127) / 255;

    public bool SameLook(ColorBar other) => Rgb.ToArgb() == other.Rgb.ToArgb() && Brightness == other.Brightness;

    public static Color? ParseColor(string? text)
    {
        if (text == null)
        {
            return null;
        }
        string hex = text.Trim().TrimStart('#');
        if (hex.Length != 6 || !int.TryParse(hex, NumberStyles.HexNumber, CultureInfo.InvariantCulture, out int rgb))
        {
            return null;
        }
        return System.Drawing.Color.FromArgb((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF);
    }
}

// one stair light in one pattern
public sealed class StairLight
{
    public List<ColorBar> Bars { get; set; } = new();

    public ColorBar? BarAt(int ms) => Bars.FirstOrDefault(b => b.StartMs <= ms && ms < b.EndMs);

    public void SortBars() => Bars.Sort((a, b) => a.StartMs.CompareTo(b.StartMs));
}

// one pattern - the controller plays it in a loop when it's selected (over MQTT or its /lights page)
public sealed class StairPattern
{
    public const int MinLengthMs = Project.StepMs;
    public const int MaxLengthMs = 3600000;   // one hour

    public string Name { get; set; } = "";
    public int LengthMs { get; set; } = 10000;
    // static: the colours at 0.0 s stay on until openHAB picks another pattern (exported as one
    // step with time 0) - nothing after 0.0 s is used
    public bool Static { get; set; }
    public List<StairLight> Lights { get; set; } = new();

    public static StairPattern Create(string name)
    {
        var pattern = new StairPattern { Name = name };
        for (int idx = 0; idx < PatternFile.Lights; idx++)
        {
            pattern.Lights.Add(new StairLight());
        }
        return pattern;
    }

    // change the length - on-times past the new end are cut off
    public void SetLength(int ms)
    {
        LengthMs = Math.Clamp(ms, MinLengthMs, MaxLengthMs);
        ClipBars();
    }

    public void ClipBars()
    {
        foreach (var light in Lights)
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

// everything in one setup file: the light names and every pattern (saved as .slseq, JSON)
public sealed class Project
{
    public const int StepMs = 100;   // editing grid

    private static readonly JsonSerializerOptions JsonOptions = new() { WriteIndented = true };

    public int Version { get; set; } = 1;
    // light 1 is the first LED on the strip
    public List<string> LightNames { get; set; } = new();
    public List<StairPattern> Patterns { get; set; } = new();

    public static Project CreateDefault()
    {
        var project = new Project();
        project.Patterns.Add(StairPattern.Create("Pattern 1"));
        project.Normalize();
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

    // repair anything a hand-edited or older file could hold: 14 names and 14 lights per pattern,
    // valid colours, bars sorted with no overlaps, nothing past the end of a pattern
    public void Normalize()
    {
        LightNames ??= new();
        while (LightNames.Count < PatternFile.Lights)
        {
            LightNames.Add($"Light {LightNames.Count + 1}");
        }
        if (LightNames.Count > PatternFile.Lights)
        {
            LightNames.RemoveRange(PatternFile.Lights, LightNames.Count - PatternFile.Lights);
        }
        for (int idx = 0; idx < LightNames.Count; idx++)
        {
            LightNames[idx] ??= $"Light {idx + 1}";
        }
        Patterns ??= new();
        Patterns.RemoveAll(p => p == null);
        if (Patterns.Count == 0)
        {
            Patterns.Add(StairPattern.Create("Pattern 1"));
        }
        foreach (var pattern in Patterns)
        {
            pattern.Name ??= "";
            pattern.LengthMs = Math.Clamp(pattern.LengthMs, StairPattern.MinLengthMs, StairPattern.MaxLengthMs);
            pattern.Lights ??= new();
            pattern.Lights.RemoveAll(l => l == null);
            while (pattern.Lights.Count < PatternFile.Lights)
            {
                pattern.Lights.Add(new StairLight());
            }
            if (pattern.Lights.Count > PatternFile.Lights)
            {
                pattern.Lights.RemoveRange(PatternFile.Lights, pattern.Lights.Count - PatternFile.Lights);
            }
            foreach (var light in pattern.Lights)
            {
                light.Bars ??= new();
                light.Bars.RemoveAll(b => b == null || b.EndMs <= b.StartMs);
                foreach (var bar in light.Bars)
                {
                    bar.Rgb = bar.Rgb;   // rewrites a bad colour as white
                    bar.Brightness = Math.Clamp(bar.Brightness, 0, 255);
                }
                light.SortBars();
                // overlapping on-times: the later one starts where the earlier one ends
                var kept = new List<ColorBar>();
                foreach (var bar in light.Bars)
                {
                    if (kept.Count > 0 && bar.StartMs < kept[^1].EndMs)
                    {
                        bar.StartMs = kept[^1].EndMs;
                        if (bar.EndMs <= bar.StartMs)
                        {
                            continue;
                        }
                    }
                    kept.Add(bar);
                }
                light.Bars = kept;
            }
            pattern.ClipBars();
        }
    }
}
