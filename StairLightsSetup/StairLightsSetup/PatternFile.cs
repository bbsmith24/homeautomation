using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

namespace StairLightsSetup;

// one line of a setup file: each light's colour as RRGGBBLL (0 = off, written "-") for Ms
public sealed record StairStep(uint[] Colors, int Ms)
{
    public bool SameColors(StairStep other) => Colors.AsSpan().SequenceEqual(other.Colors);
}

// StairLights_V5's setup file (uploaded on its /lights page): any number of patterns, each
// starting with "[pattern] name", then one step per line - 14 colours, light 1 first, each
// RRGGBBLL (hex red, green, blue, brightness; RRGGBB alone = full brightness; - = off), then the
// step's time in ms. Time 0 on every step = static: the controller holds the first step until
// another pattern is picked. Blank lines and anything after # or // are ignored. Limits and rules match
// StairLights_V5.h and ScanPatternFile() in its main.cpp
public static class PatternFile
{
    public const string PatternSection = "[pattern]";
    public const int Lights = 14;                 // NUMPIXELS
    public const int MaxPatterns = 32;            // MAX_PATTERNS
    public const int MaxSteps = 1000;             // MAX_PATTERN_STEPS (per pattern)
    public const int MaxStepMs = 3600000;         // MAX_STEP_MS
    public const int MaxNameLength = 32;          // MAX_PATTERN_NAME
    public const int MaxLineLength = 300;         // MAX_PATTERN_LINE
    public const int MaxFileBytes = 524288;       // MAX_PATTERN_FILE_BYTES

    private static readonly Regex LightNameLine = new(@"^\s*#\s*light\s+(\d+)\s*=\s*(.*?)\s*$", RegexOptions.IgnoreCase);

    public sealed class ParsedPattern
    {
        public string Name { get; set; } = "";
        public List<StairStep> Steps { get; } = new();
        public long TotalMs => Steps.Sum(s => (long)s.Ms);
        public bool Static => Steps.Count > 0 && Steps.All(s => s.Ms == 0);
        // time 0 is all or nothing (as the controller checks it)
        public bool MixedZero => Steps.Any(s => s.Ms == 0) && !Static;
    }

    public sealed class ParseResult
    {
        public List<ParsedPattern> Patterns { get; } = new();
        public string?[] Names { get; } = new string?[Lights];   // from "# light N = name" lines
    }

    // RRGGBBLL of a bar, 0 = no bar
    public static uint ColorOf(ColorBar? bar) =>
        bar == null ? 0u : ((uint)bar.Rgb.R << 24) | ((uint)bar.Rgb.G << 16) | ((uint)bar.Rgb.B << 8) | (uint)bar.Brightness;

    public static string ColorText(uint color) => color == 0 ? "-" : color.ToString("X8", CultureInfo.InvariantCulture);

    // a pattern as steps: a new step wherever any light changes, steps that look the same
    // merged, steps longer than the controller's limit split
    public static List<StairStep> BuildSteps(StairPattern pattern)
    {
        if (pattern.Static)
        {
            // one step, time 0: the controller holds it
            return new List<StairStep> { new(pattern.Lights.Select(l => ColorOf(l.BarAt(0))).ToArray(), 0) };
        }
        int length = pattern.LengthMs;
        var times = new SortedSet<int> { 0, length };
        foreach (var bar in pattern.Lights.SelectMany(l => l.Bars))
        {
            times.Add(Math.Clamp(bar.StartMs, 0, length));
            times.Add(Math.Clamp(bar.EndMs, 0, length));
        }
        var steps = new List<StairStep>();
        int? previous = null;
        foreach (int time in times)
        {
            if (previous is int start && time > start)
            {
                var colors = pattern.Lights.Select(l => ColorOf(l.BarAt(start))).ToArray();
                var step = new StairStep(colors, time - start);
                if (steps.Count > 0 && steps[^1].SameColors(step))
                {
                    steps[^1] = steps[^1] with { Ms = steps[^1].Ms + step.Ms };
                }
                else
                {
                    steps.Add(step);
                }
            }
            previous = time;
        }
        var result = new List<StairStep>();
        foreach (var step in steps)
        {
            int ms = step.Ms;
            while (ms > MaxStepMs)
            {
                result.Add(step with { Ms = MaxStepMs });
                ms -= MaxStepMs;
            }
            result.Add(step with { Ms = ms });
        }
        return result;
    }

    // the name as the controller will read it: one line, no comment marks, at most 32 characters
    public static string FileName(StairPattern pattern, int number)
    {
        string name = pattern.Name.Replace('\r', ' ').Replace('\n', ' ').Replace('#', ' ').Replace("//", "/").Trim();
        if (name.Length > MaxNameLength)
        {
            name = name[..MaxNameLength].TrimEnd();
        }
        return name.Length == 0 ? $"Pattern {number}" : name;
    }

    // the setup file to upload - light names go in comments, which the controller ignores
    public static string ToText(Project project)
    {
        var text = new StringBuilder();
        void Line(string line) => text.Append(line).Append('\n');
        Line("# StairLights_V5 setup file - made by StairLightsSetup");
        Line("# upload it on the controller's Lights and patterns page (http://<controller>/lights)");
        Line("#");
        Line("# Each pattern starts with \"[pattern] name\", then one step per line: 14 colours,");
        Line("# light 1 first, each RRGGBBLL (hex red, green, blue, brightness; - = off), then the");
        Line("# step's time in milliseconds. Steps play in order and start over after the last one.");
        Line("# Time 0 on every step = static: the first step stays on until another pattern is picked.");
        Line("# openHAB picks a pattern by its number (1 = first) on Stair_Lights/Pattern; 0 = solid colour.");
        Line("#");
        for (int idx = 0; idx < Lights; idx++)
        {
            Line($"# light {idx + 1} = {OneLine(project.LightNames[idx])}");
        }
        for (int p = 0; p < project.Patterns.Count; p++)
        {
            var pattern = project.Patterns[p];
            var steps = BuildSteps(pattern);
            Line("#");
            Line($"{PatternSection} {FileName(pattern, p + 1)}");
            Line(pattern.Static
                ? $"# pattern {p + 1}: static - stays on until openHAB picks another pattern"
                : $"# pattern {p + 1}: {steps.Count} steps, {pattern.LengthMs} ms");
            Line("# light 1 ... light 14   ms");
            foreach (var step in steps)
            {
                Line(string.Join(' ', step.Colors.Select(ColorText)) + " " + step.Ms.ToString(CultureInfo.InvariantCulture));
            }
        }
        return text.ToString();
    }

    // read a setup file the same way the controller does (StairLights_V5 ScanPatternFile())
    public static ParseResult Parse(string text)
    {
        var result = new ParseResult();
        ParsedPattern? current = null;
        string[] lines = text.Split('\n');
        for (int lineNo = 1; lineNo <= lines.Length; lineNo++)
        {
            string raw = lines[lineNo - 1].TrimEnd('\r');
            var match = LightNameLine.Match(raw);
            if (match.Success && int.TryParse(match.Groups[1].Value, out int light) && light >= 1 && light <= Lights)
            {
                result.Names[light - 1] = match.Groups[2].Value;
            }
            if (raw.Length > MaxLineLength)
            {
                throw new FormatException($"Line {lineNo}: longer than {MaxLineLength} characters.");
            }
            string line = raw;
            int cut = line.IndexOf('#');
            if (cut >= 0)
            {
                line = line[..cut];
            }
            cut = line.IndexOf("//", StringComparison.Ordinal);
            if (cut >= 0)
            {
                line = line[..cut];
            }
            line = line.Trim();
            if (line.Length == 0)
            {
                continue;
            }
            if (line.StartsWith('['))
            {
                if (line.Length < PatternSection.Length || !line[..PatternSection.Length].Equals(PatternSection, StringComparison.OrdinalIgnoreCase))
                {
                    throw new FormatException($"Line {lineNo}: unknown section \"{line}\" - a pattern starts with {PatternSection} name.");
                }
                if (current != null && current.Steps.Count == 0)
                {
                    throw new FormatException($"Line {lineNo}: pattern {result.Patterns.Count} has no steps.");
                }
                if (current != null && current.MixedZero)
                {
                    throw new FormatException($"Line {lineNo}: pattern {result.Patterns.Count}: time 0 (static) has to be on every step or none.");
                }
                if (result.Patterns.Count >= MaxPatterns)
                {
                    throw new FormatException($"Line {lineNo}: more than {MaxPatterns} patterns.");
                }
                string name = line[PatternSection.Length..].Trim();
                if (name.Length > MaxNameLength)
                {
                    name = name[..MaxNameLength];
                }
                current = new ParsedPattern { Name = name.Length > 0 ? name : $"Pattern {result.Patterns.Count + 1}" };
                result.Patterns.Add(current);
                continue;
            }
            string[] tokens = line.Replace('\t', ' ').Replace(',', ' ').Split(' ', StringSplitOptions.RemoveEmptyEntries);
            if (tokens.Length != Lights + 1)
            {
                throw new FormatException($"Line {lineNo}: expected {Lights} colours then a time in ms, got {tokens.Length} values.");
            }
            var colors = new uint[Lights];
            for (int idx = 0; idx < Lights; idx++)
            {
                colors[idx] = ParseColor(tokens[idx], lineNo, idx + 1);
            }
            string msText = tokens[Lights];
            if (msText.Length > 7 || !int.TryParse(msText, NumberStyles.None, CultureInfo.InvariantCulture, out int ms) || ms > MaxStepMs)
            {
                throw new FormatException($"Line {lineNo}: time must be 0 (static) or 1 to {MaxStepMs} ms (\"{msText}\").");
            }
            if (current == null)
            {
                throw new FormatException($"Line {lineNo}: a step before the first {PatternSection} line.");
            }
            if (current.Steps.Count >= MaxSteps)
            {
                throw new FormatException($"Line {lineNo}: pattern {result.Patterns.Count} has more than {MaxSteps} steps.");
            }
            current.Steps.Add(new StairStep(colors, ms));
        }
        if (result.Patterns.Count == 0)
        {
            throw new FormatException($"There are no {PatternSection} sections in the file.");
        }
        if (current!.Steps.Count == 0)
        {
            throw new FormatException($"Pattern {result.Patterns.Count} has no steps.");
        }
        if (current.MixedZero)
        {
            throw new FormatException($"Pattern {result.Patterns.Count}: time 0 (static) has to be on every step or none.");
        }
        return result;
    }

    // "-" = off, RRGGBB = full brightness, RRGGBBLL
    private static uint ParseColor(string token, int lineNo, int light)
    {
        if (token == "-")
        {
            return 0;
        }
        bool hex = (token.Length == 6 || token.Length == 8) && token.All(Uri.IsHexDigit);
        if (!hex)
        {
            throw new FormatException($"Line {lineNo}: light {light}: \"{token}\" isn't a colour (RRGGBBLL, RRGGBB or -).");
        }
        uint value = uint.Parse(token, NumberStyles.HexNumber, CultureInfo.InvariantCulture);
        if (token.Length == 6)
        {
            value = (value << 8) | 0xFF;
        }
        // 00000000 (black, brightness 0) shows nothing, so it reads as off like "-"
        return value;
    }

    // a parsed pattern as a StairPattern: a bar wherever a light keeps one colour across steps
    public static StairPattern ToPattern(ParsedPattern parsed)
    {
        var pattern = StairPattern.Create(parsed.Name);
        if (parsed.Static)
        {
            // the first step is what shows - each lit light gets one bar across the whole pattern
            pattern.Static = true;
            pattern.LengthMs = StaticLengthMs;
            for (int idx = 0; idx < Lights; idx++)
            {
                uint color = parsed.Steps[0].Colors[idx];
                if (color != 0)
                {
                    pattern.Lights[idx].Bars.Add(BarOf(color, 0, StaticLengthMs));
                }
            }
            return pattern;
        }
        long total = parsed.TotalMs;
        pattern.LengthMs = (int)Math.Clamp(total, StairPattern.MinLengthMs, StairPattern.MaxLengthMs);
        for (int idx = 0; idx < Lights; idx++)
        {
            int time = 0;
            int? openSince = null;
            uint openColor = 0;
            void Close(int end)
            {
                if (openSince is int start && openColor != 0 && end > start)
                {
                    pattern.Lights[idx].Bars.Add(BarOf(openColor, start, end));
                }
                openSince = null;
            }
            foreach (var step in parsed.Steps)
            {
                uint color = step.Colors[idx];
                if (openSince == null || color != openColor)
                {
                    Close(time);
                    openSince = time;
                    openColor = color;
                }
                time += step.Ms;
            }
            Close(time);
        }
        pattern.ClipBars();
        return pattern;
    }

    // how long an imported static pattern shows in the editor (only 0.0 s matters)
    public const int StaticLengthMs = 2000;

    private static ColorBar BarOf(uint color, int start, int end) => new()
    {
        StartMs = start,
        EndMs = end,
        Rgb = Color.FromArgb((int)(color >> 24) & 0xFF, (int)(color >> 16) & 0xFF, (int)(color >> 8) & 0xFF),
        Brightness = (int)(color & 0xFF),
    };

    private static string OneLine(string text) => text.Replace('\r', ' ').Replace('\n', ' ');
}
