using System.Globalization;
using System.Text;
using System.Text.RegularExpressions;

namespace LightDriverSetup;

// one line of a pattern file: which ports are on (bit 15 = port 1) and for how long
public readonly record struct PatternStep(ushort Bits, int Ms);

// LightDriverCode's pattern file (patterns/pattern1.txt): one step per line, 16 characters of 0/1
// (first = port 1) then the step's time in ms. Limits match LightDriverCode's DeviceSpecific.h.
// A "[pattern]" line starts the steps (optional - a file without sections is all steps), and a
// "[default]" line starts the default section: one line of 16 characters with no time, the lights
// the controller shows whenever the pattern isn't playing. No default section = all on
public static class PatternFile
{
    public const string PatternSection = "[pattern]";
    public const string DefaultSection = "[default]";
    public const int Ports = 16;              // DEFINED_OUTPUTS
    public const int MaxSteps = 2000;         // MAX_PATTERN_STEPS
    public const int MaxStepMs = 3600000;     // MAX_STEP_MS
    public const int MaxFileBytes = 65536;    // MAX_PATTERN_FILE_BYTES

    private static readonly Regex PortNameLine = new(@"^\s*#\s*port\s+(\d+)\s*=\s*(.*?)\s*$", RegexOptions.IgnoreCase);

    public sealed class ParseResult
    {
        public List<PatternStep> Steps { get; } = new();
        public string?[] Names { get; } = new string?[Ports];   // from "# port N = name" lines
        public ushort? DefaultBits { get; set; }                 // from [default], null = none
        public long TotalMs => Steps.Sum(s => (long)s.Ms);
    }

    // the controller's lights as steps: a new step wherever any light turns on or off, steps with
    // the same lights merged, steps longer than the controller's limit split
    public static List<PatternStep> BuildSteps(LightController controller, int lengthMs)
    {
        var times = new SortedSet<int> { 0, lengthMs };
        foreach (var bar in controller.Lights.SelectMany(l => l.Bars))
        {
            times.Add(Math.Clamp(bar.StartMs, 0, lengthMs));
            times.Add(Math.Clamp(bar.EndMs, 0, lengthMs));
        }
        var steps = new List<PatternStep>();
        int? previous = null;
        foreach (int time in times)
        {
            if (previous is int start && time > start)
            {
                ushort bits = BitsAt(controller, start);
                if (steps.Count > 0 && steps[steps.Count - 1].Bits == bits)
                {
                    steps[steps.Count - 1] = steps[steps.Count - 1] with { Ms = steps[steps.Count - 1].Ms + (time - start) };
                }
                else
                {
                    steps.Add(new PatternStep(bits, time - start));
                }
            }
            previous = time;
        }
        var result = new List<PatternStep>();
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

    public static ushort BitsAt(LightController controller, int ms)
    {
        ushort bits = 0;
        for (int idx = 0; idx < Ports; idx++)
        {
            if (controller.ByPort(idx).IsOnAt(ms))
            {
                bits |= (ushort)(1 << (15 - idx));
            }
        }
        return bits;
    }

    // the ticked lights (Light.Default) - bit 15 = port 1
    public static ushort DefaultBits(LightController controller)
    {
        ushort bits = 0;
        for (int idx = 0; idx < Ports; idx++)
        {
            if (controller.ByPort(idx).Default)
            {
                bits |= (ushort)(1 << (15 - idx));
            }
        }
        return bits;
    }

    public static string BitString(ushort bits)
    {
        var chars = new char[Ports];
        for (int idx = 0; idx < Ports; idx++)
        {
            chars[idx] = (bits & (1 << (15 - idx))) != 0 ? '1' : '0';
        }
        return new string(chars);
    }

    // the file to upload - light names go in comments, which the controller ignores
    public static string ToText(LightController controller, int lengthMs, IReadOnlyList<PatternStep> steps)
    {
        var text = new StringBuilder();
        void Line(string line) => text.Append(line).Append('\n');
        Line("# LightDriverCode pattern file - made by LightDriverSetup");
        Line($"# controller: {OneLine(controller.Name)}");
        Line($"# {steps.Count} steps, {lengthMs} ms - upload it on the controller's setup page (http://192.168.42.99/)");
        Line("#");
        Line("# One step per line: 16 characters of 0/1 then the step's time in milliseconds.");
        Line("#   first character = port 1 ... last character = port 16, 1 = on, 0 = off");
        Line("# Steps play in order and start over after the last one.");
        Line($"# {DefaultSection}: one line of 16 characters, no time - the lights that are on whenever");
        Line("# the pattern isn't playing.");
        Line("#");
        for (int idx = 0; idx < Ports; idx++)
        {
            Line($"# port {idx + 1} = {OneLine(controller.ByPort(idx).Name)}");
        }
        Line("#");
        Line(PatternSection);
        Line("# port 1 ... port 16   ms");
        foreach (var step in steps)
        {
            Line($"{BitString(step.Bits)} {step.Ms.ToString(CultureInfo.InvariantCulture)}");
        }
        Line(DefaultSection);
        Line("# port 1 ... port 16");
        Line(BitString(DefaultBits(controller)));
        return text.ToString();
    }

    // plain list of the controller's light names by port, saved beside the pattern file
    public static string NamesText(LightController controller)
    {
        var text = new StringBuilder();
        text.Append($"{OneLine(controller.Name)} - lights by port\r\n\r\n");
        for (int idx = 0; idx < Ports; idx++)
        {
            text.Append($"{idx + 1,2}. {OneLine(controller.ByPort(idx).Name)}\r\n");
        }
        return text.ToString();
    }

    // read a pattern file the same way the controller does (LightDriverCode ParsePattern()):
    // blank lines and anything after # or // ignored, '{' '}' ',' and a 0b prefix skipped,
    // [pattern] / [default] switch sections
    public static ParseResult Parse(string text)
    {
        var result = new ParseResult();
        bool inDefault = false;
        string[] lines = text.Split('\n');
        for (int lineNo = 1; lineNo <= lines.Length; lineNo++)
        {
            string raw = lines[lineNo - 1].TrimEnd('\r');
            var match = PortNameLine.Match(raw);
            if (match.Success && int.TryParse(match.Groups[1].Value, out int port) && port >= 1 && port <= Ports)
            {
                result.Names[port - 1] = match.Groups[2].Value;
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
            if (line.StartsWith('['))
            {
                if (line.Equals(PatternSection, StringComparison.OrdinalIgnoreCase))
                {
                    inDefault = false;
                }
                else if (line.Equals(DefaultSection, StringComparison.OrdinalIgnoreCase))
                {
                    inDefault = true;
                }
                else
                {
                    throw new FormatException($"Line {lineNo}: unknown section \"{line}\" - only {PatternSection} and {DefaultSection}.");
                }
                continue;
            }
            line = line.Replace('{', ' ').Replace('}', ' ').Replace(',', ' ').Replace('\t', ' ').Trim();
            if (line.Length == 0)
            {
                continue;
            }
            string[] tokens = line.Split(' ', StringSplitOptions.RemoveEmptyEntries);
            if (inDefault)
            {
                if (tokens.Length != 1)
                {
                    throw new FormatException($"Line {lineNo}: the default is 16 bits with no time, got \"{line}\".");
                }
                if (result.DefaultBits != null)
                {
                    throw new FormatException($"Line {lineNo}: the default section can only have one line.");
                }
                result.DefaultBits = ParseBits(tokens[0], lineNo);
                continue;
            }
            if (tokens.Length != 2)
            {
                throw new FormatException($"Line {lineNo}: expected 16 bits then a time in ms, got \"{line}\".");
            }
            ushort word = ParseBits(tokens[0], lineNo);
            if (!int.TryParse(tokens[1], NumberStyles.None, CultureInfo.InvariantCulture, out int ms) || ms < 1 || ms > MaxStepMs)
            {
                throw new FormatException($"Line {lineNo}: time must be 1 to {MaxStepMs} ms (\"{tokens[1]}\").");
            }
            if (result.Steps.Count >= MaxSteps)
            {
                throw new FormatException($"Line {lineNo}: more than {MaxSteps} steps.");
            }
            result.Steps.Add(new PatternStep(word, ms));
        }
        if (result.Steps.Count == 0)
        {
            throw new FormatException("There are no steps in the file.");
        }
        return result;
    }

    // 16 characters of 0/1 (an optional 0b prefix), first = port 1 = bit 15
    private static ushort ParseBits(string token, int lineNo)
    {
        string bits = token;
        if (bits.StartsWith("0b", StringComparison.OrdinalIgnoreCase))
        {
            bits = bits[2..];
        }
        if (bits.Length != Ports)
        {
            throw new FormatException($"Line {lineNo}: need {Ports} bits, got {bits.Length} (\"{bits}\").");
        }
        ushort word = 0;
        for (int idx = 0; idx < Ports; idx++)
        {
            if (bits[idx] != '0' && bits[idx] != '1')
            {
                throw new FormatException($"Line {lineNo}: bits can only be 0 or 1 (\"{bits}\").");
            }
            if (bits[idx] == '1')
            {
                word |= (ushort)(1 << (15 - idx));
            }
        }
        return word;
    }

    // replace the controller's on-times (and names, where the file has them) with the file's steps
    public static void ApplyTo(LightController controller, ParseResult parsed)
    {
        var openSince = new int?[Ports];
        foreach (var light in controller.Lights)
        {
            light.Bars.Clear();
        }
        int time = 0;
        foreach (var step in parsed.Steps)
        {
            for (int idx = 0; idx < Ports; idx++)
            {
                bool on = (step.Bits & (1 << (15 - idx))) != 0;
                if (on && openSince[idx] == null)
                {
                    openSince[idx] = time;
                }
                else if (!on && openSince[idx] is int start)
                {
                    controller.ByPort(idx).Bars.Add(new Bar { StartMs = start, EndMs = time });
                    openSince[idx] = null;
                }
            }
            time += step.Ms;
        }
        for (int idx = 0; idx < Ports; idx++)
        {
            var light = controller.ByPort(idx);
            if (openSince[idx] is int start)
            {
                light.Bars.Add(new Bar { StartMs = start, EndMs = time });
            }
            if (!string.IsNullOrWhiteSpace(parsed.Names[idx]))
            {
                light.Name = parsed.Names[idx]!;
            }
            // no default section - the controller shows all on, so tick them all
            light.Default = parsed.DefaultBits is not ushort defaultBits || (defaultBits & (1 << (15 - idx))) != 0;
        }
    }

    private static string OneLine(string text) => text.Replace('\r', ' ').Replace('\n', ' ');
}
