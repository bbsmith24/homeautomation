using System.Diagnostics;
using System.Text;

namespace StairLightsSetup;

// StairLightsSetup - lay out colour patterns for the 14 StairLights_V5 lights and export them as
// one setup file (upload it on the controller's Lights and patterns page). openHAB then picks a
// pattern by number over MQTT
internal sealed class MainForm : Form
{
    private const string AppName = "StairLightsSetup";
    private const string ProjectFilter = "Stair light patterns (*.slseq)|*.slseq|All files (*.*)|*.*";
    private const string SetupFilter = "Setup files (*.txt)|*.txt|All files (*.*)|*.*";
    private const int MaxUndo = 200;

    private readonly TimelineControl timeline = new() { Dock = DockStyle.Fill };
    private readonly NumericUpDown lengthBox = new()
    {
        DecimalPlaces = 1,
        Increment = 0.1m,
        Minimum = StairPattern.MinLengthMs / 1000m,
        Maximum = StairPattern.MaxLengthMs / 1000m,
        Width = 80,
        TextAlign = HorizontalAlignment.Right,
    };
    private readonly NumericUpDown brightnessBox = new()
    {
        Minimum = 0,
        Maximum = 100,
        Value = 100,
        Width = 56,
        TextAlign = HorizontalAlignment.Right,
    };
    private readonly ToolStripButton colorButton = new("Colour…") { DisplayStyle = ToolStripItemDisplayStyle.ImageAndText };
    private readonly ToolStripButton playButton = new("▶ Play");
    private readonly ToolStripButton staticButton = new("Static")
    {
        CheckOnClick = true,
        ToolTipText = "Static pattern: the colours at 0.0 s stay on until openHAB picks another pattern",
    };
    private readonly ToolStripLabel currentLabel = new();
    private readonly ToolStripStatusLabel hoverLabel = new() { Spring = true, TextAlign = ContentAlignment.MiddleLeft };
    private readonly ToolStripStatusLabel stepsLabel = new();
    private readonly System.Windows.Forms.Timer playTimer = new() { Interval = 25 };
    private readonly Stopwatch playClock = new();
    private readonly List<string> undo = new();
    private readonly List<string> redo = new();
    private ToolStripMenuItem undoItem = null!;
    private ToolStripMenuItem redoItem = null!;
    private Project project = Project.CreateDefault();
    private Color paintColor = Color.White;
    private string? filePath;
    private string? lastExportPath;
    private bool dirty;
    private bool settingLength;
    private bool settingBrightness;

    public MainForm(string? openPath)
    {
        Text = AppName;
        Font = new Font("Segoe UI", 9f);
        Size = new Size(1300, 850);
        StartPosition = FormStartPosition.CenterScreen;

        var menu = BuildMenu();
        var tools = BuildToolStrip();
        var status = new StatusStrip();
        status.Items.Add(hoverLabel);
        status.Items.Add(stepsLabel);
        // docking runs from the last control added: status bottom, menu top, tools under it, timeline fills
        Controls.Add(timeline);
        Controls.Add(tools);
        Controls.Add(menu);
        Controls.Add(status);
        MainMenuStrip = menu;

        timeline.Committed += PushUndo;
        timeline.HoverText += text => hoverLabel.Text = text;
        timeline.CurrentPatternChanged += () =>
        {
            SetLengthBox();
            UpdateStatus();
        };
        timeline.RenamePatternRequested += RenamePattern;
        timeline.RemovePatternRequested += RemovePattern;
        timeline.DuplicatePatternRequested += DuplicatePattern;
        timeline.StaticToggleRequested += index => SetStatic(index, !project.Patterns[index].Static);
        timeline.SelectedBarChanged += bar =>
        {
            // a clicked bar's colour becomes the toolbar's (and the colour for new on-times)
            if (bar != null)
            {
                SetPaint(bar.Rgb, bar.Brightness);
            }
        };
        lengthBox.ValueChanged += (_, _) => ChangeLength();
        brightnessBox.ValueChanged += (_, _) =>
        {
            if (!settingBrightness)
            {
                SetPaint(paintColor, (int)Math.Round((double)brightnessBox.Value * 255 / 100));
                timeline.ApplyToSelected(null, timeline.PaintBrightness);
            }
        };
        brightnessBox.Leave += (_, _) => timeline.MergeBars();
        playTimer.Tick += (_, _) =>
        {
            var playing = project.Patterns[timeline.CurrentPattern];
            // a static pattern just holds 0.0 s
            int ms = playing.Static ? 0 : (int)(playClock.ElapsedMilliseconds % playing.LengthMs);
            timeline.PlayheadMs = ms;
            timeline.EnsureVisible(ms);
        };

        SetProject(project);
        SetPaint(Color.White, 255);
        if (openPath != null)
        {
            OpenFile(openPath);
        }
        AfterChange();
    }

    // ------------------------------------------------------------------ menus and toolbar

    private MenuStrip BuildMenu()
    {
        var strip = new MenuStrip();

        var file = new ToolStripMenuItem("&File");
        file.DropDownItems.Add(Item("&New", Keys.Control | Keys.N, (_, _) => NewProject()));
        file.DropDownItems.Add(Item("&Open…", Keys.Control | Keys.O, (_, _) => OpenProject()));
        file.DropDownItems.Add(Item("&Save", Keys.Control | Keys.S, (_, _) => Save()));
        file.DropDownItems.Add(Item("Save &As…", Keys.Control | Keys.Shift | Keys.S, (_, _) => SaveAs()));
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add(Item("&Import setup file…", Keys.Control | Keys.I, (_, _) => ImportSetup()));
        file.DropDownItems.Add(Item("&Export setup file…", Keys.Control | Keys.E, (_, _) => ExportSetup()));
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add(Item("E&xit", Keys.None, (_, _) => Close()));

        var edit = new ToolStripMenuItem("&Edit");
        undoItem = Item("&Undo", Keys.Control | Keys.Z, (_, _) => Undo());
        redoItem = Item("&Redo", Keys.Control | Keys.Y, (_, _) => Redo());
        edit.DropDownItems.Add(undoItem);
        edit.DropDownItems.Add(redoItem);

        var patterns = new ToolStripMenuItem("&Patterns");
        patterns.DropDownItems.Add(Item("&Add pattern…", Keys.None, (_, _) => AddPattern()));
        patterns.DropDownItems.Add(Item("&Duplicate current pattern", Keys.Control | Keys.D, (_, _) => DuplicatePattern(timeline.CurrentPattern)));
        patterns.DropDownItems.Add(Item("&Rename current pattern…", Keys.F2, (_, _) => RenamePattern(timeline.CurrentPattern)));
        patterns.DropDownItems.Add(Item("Re&move current pattern", Keys.None, (_, _) => RemovePattern(timeline.CurrentPattern)));
        patterns.DropDownItems.Add(new ToolStripSeparator());
        patterns.DropDownItems.Add(Item("Move &up", Keys.None, (_, _) => MovePattern(-1)));
        patterns.DropDownItems.Add(Item("Move do&wn", Keys.None, (_, _) => MovePattern(1)));

        var view = new ToolStripMenuItem("&View");
        var zoomIn = Item("Zoom &in", Keys.Control | Keys.Oemplus, (_, _) => timeline.Zoom(1.25));
        zoomIn.ShortcutKeyDisplayString = "Ctrl++";
        var zoomOut = Item("Zoom &out", Keys.Control | Keys.OemMinus, (_, _) => timeline.Zoom(0.8));
        zoomOut.ShortcutKeyDisplayString = "Ctrl+-";
        view.DropDownItems.Add(zoomIn);
        view.DropDownItems.Add(zoomOut);
        view.DropDownItems.Add(Item("Zoom to &fit", Keys.Control | Keys.D0, (_, _) => timeline.ZoomToFit()));
        view.DropDownItems.Add(new ToolStripSeparator());
        view.DropDownItems.Add(Item("&Play / stop", Keys.F5, (_, _) => TogglePlay()));

        var help = new ToolStripMenuItem("&Help");
        help.DropDownItems.Add(Item("&How to edit", Keys.F1, (_, _) => ShowHelp()));

        strip.Items.AddRange(new ToolStripItem[] { file, edit, patterns, view, help });
        return strip;
    }

    private static ToolStripMenuItem Item(string text, Keys keys, EventHandler click) =>
        new(text, null, click) { ShortcutKeys = keys };

    private ToolStrip BuildToolStrip()
    {
        var strip = new ToolStrip { GripStyle = ToolStripGripStyle.Hidden, Padding = new Padding(4, 2, 4, 2) };
        strip.Items.Add(new ToolStripLabel("Pattern length"));
        strip.Items.Add(new ToolStripControlHost(lengthBox));
        strip.Items.Add(new ToolStripLabel("s"));
        staticButton.Click += (_, _) => SetStatic(staticButton.Checked);
        strip.Items.Add(staticButton);
        strip.Items.Add(new ToolStripSeparator());
        colorButton.Click += (_, _) => ChooseColor();
        colorButton.ToolTipText = "Colour for new on-times - and for the selected on-time";
        strip.Items.Add(colorButton);
        strip.Items.Add(new ToolStripLabel("Brightness"));
        strip.Items.Add(new ToolStripControlHost(brightnessBox));
        strip.Items.Add(new ToolStripLabel("%"));
        strip.Items.Add(new ToolStripSeparator());
        strip.Items.Add(new ToolStripButton("Zoom −", null, (_, _) => timeline.Zoom(0.8)));
        strip.Items.Add(new ToolStripButton("Zoom +", null, (_, _) => timeline.Zoom(1.25)));
        strip.Items.Add(new ToolStripButton("Fit", null, (_, _) => timeline.ZoomToFit()));
        strip.Items.Add(new ToolStripSeparator());
        playButton.Click += (_, _) => TogglePlay();
        strip.Items.Add(playButton);
        strip.Items.Add(new ToolStripSeparator());
        strip.Items.Add(new ToolStripButton("Add pattern", null, (_, _) => AddPattern()));
        strip.Items.Add(new ToolStripButton("Export setup file", null, (_, _) => ExportSetup()));
        strip.Items.Add(new ToolStripSeparator());
        strip.Items.Add(currentLabel);
        return strip;
    }

    // ------------------------------------------------------------------ colour

    private void ChooseColor()
    {
        using var dialog = new ColorDialog { Color = paintColor, FullOpen = true, AnyColor = true };
        if (dialog.ShowDialog(this) == DialogResult.OK)
        {
            SetPaint(dialog.Color, timeline.PaintBrightness);
            timeline.ApplyToSelected(dialog.Color, null);
        }
    }

    // the toolbar colour/brightness, used for new on-times
    private void SetPaint(Color color, int brightness)
    {
        paintColor = color;
        timeline.PaintColor = color;
        timeline.PaintBrightness = brightness;
        settingBrightness = true;
        brightnessBox.Value = (decimal)Math.Round(brightness * 100 / 255.0);
        settingBrightness = false;
        var old = colorButton.Image;
        colorButton.Image = Swatch(color);
        old?.Dispose();
        colorButton.Text = $"#{color.R:X2}{color.G:X2}{color.B:X2}";
    }

    private static Bitmap Swatch(Color color)
    {
        var bitmap = new Bitmap(16, 16);
        using var g = Graphics.FromImage(bitmap);
        using var brush = new SolidBrush(color);
        g.FillRectangle(brush, 0, 0, 16, 16);
        g.DrawRectangle(Pens.Black, 0, 0, 15, 15);
        return bitmap;
    }

    // ------------------------------------------------------------------ state, undo

    private void SetProject(Project newProject)
    {
        project = newProject;
        timeline.Project = newProject;
        SetLengthBox();
    }

    private void SetLengthBox()
    {
        settingLength = true;
        var pattern = project.Patterns[timeline.CurrentPattern];
        lengthBox.Value = Math.Clamp(pattern.LengthMs / 1000m, lengthBox.Minimum, lengthBox.Maximum);
        settingLength = false;
    }

    // a change was made; before = the project as it was (JSON)
    private void PushUndo(string before)
    {
        undo.Add(before);
        if (undo.Count > MaxUndo)
        {
            undo.RemoveAt(0);
        }
        redo.Clear();
        dirty = true;
        AfterChange();
    }

    private void Undo() => Step(undo, redo);

    private void Redo() => Step(redo, undo);

    private void Step(List<string> from, List<string> to)
    {
        timeline.CommitTimeEdit();   // a time still being typed is a change of its own
        if (from.Count == 0)
        {
            return;
        }
        to.Add(project.ToJson());
        string state = from[^1];
        from.RemoveAt(from.Count - 1);
        int current = timeline.CurrentPattern;
        SetProject(Project.FromJson(state));
        timeline.CurrentPattern = current;
        dirty = true;
        AfterChange();
    }

    private void AfterChange()
    {
        Text = $"{(filePath == null ? "Untitled" : Path.GetFileName(filePath))}{(dirty ? " *" : "")} - {AppName}";
        undoItem.Enabled = undo.Count > 0;
        redoItem.Enabled = redo.Count > 0;
        SetLengthBox();
        UpdateStatus();
    }

    // current pattern and how many steps it would have in the setup file
    private void UpdateStatus()
    {
        int index = timeline.CurrentPattern;
        var pattern = project.Patterns[index];
        int steps = PatternFile.BuildSteps(pattern).Count;
        currentLabel.Text = $"Current pattern: {index + 1}. {pattern.Name}   (openHAB: {index + 1})";
        staticButton.Checked = pattern.Static;
        lengthBox.Enabled = !pattern.Static;
        string patternsText = $"{project.Patterns.Count} pattern{(project.Patterns.Count == 1 ? "" : "s")}";
        stepsLabel.Text = pattern.Static
            ? $"{pattern.Name}: static - the colours at 0.0 s stay on until openHAB picks another pattern   {patternsText}"
            : steps > PatternFile.MaxSteps
            ? $"{pattern.Name}: {steps} steps - over the controller's {PatternFile.MaxSteps} step limit"
            : $"{pattern.Name}: {steps} steps   {patternsText}";
        stepsLabel.ForeColor = steps > PatternFile.MaxSteps ? Color.Red : SystemColors.ControlText;
    }

    // static on/off for the current pattern (undoable)
    private void SetStatic(bool isStatic) => SetStatic(timeline.CurrentPattern, isStatic);

    private void SetStatic(int index, bool isStatic)
    {
        var pattern = project.Patterns[index];
        if (pattern.Static == isStatic)
        {
            UpdateStatus();
            return;
        }
        string before = project.ToJson();
        pattern.Static = isStatic;
        timeline.RefreshAll();
        PushUndo(before);
        if (isStatic && pattern.Lights.All(l => l.BarAt(0) == null) && pattern.Lights.Any(l => l.Bars.Count > 0))
        {
            hoverLabel.Text = "Static uses the colours at 0.0 s, and no light is on there yet - drag on-times that start at 0.0 s.";
        }
    }

    private void ChangeLength()
    {
        if (settingLength)
        {
            return;
        }
        var pattern = project.Patterns[timeline.CurrentPattern];
        int ms = (int)Math.Round(lengthBox.Value * 10) * Project.StepMs;
        if (ms == pattern.LengthMs)
        {
            return;
        }
        string before = project.ToJson();
        pattern.SetLength(ms);
        timeline.RefreshAll();
        PushUndo(before);
    }

    // ------------------------------------------------------------------ files

    private bool ConfirmDiscard()
    {
        timeline.CommitTimeEdit();
        if (!dirty)
        {
            return true;
        }
        var answer = MessageBox.Show(this, "Save changes to the patterns?", AppName,
            MessageBoxButtons.YesNoCancel, MessageBoxIcon.Warning);
        return answer switch
        {
            DialogResult.Yes => Save(),
            DialogResult.No => true,
            _ => false,
        };
    }

    private void NewProject()
    {
        if (!ConfirmDiscard())
        {
            return;
        }
        StopPlay();
        SetProject(Project.CreateDefault());
        filePath = null;
        undo.Clear();
        redo.Clear();
        dirty = false;
        AfterChange();
    }

    private void OpenProject()
    {
        if (!ConfirmDiscard())
        {
            return;
        }
        using var dialog = new OpenFileDialog { Filter = ProjectFilter, Title = "Open stair light patterns" };
        if (dialog.ShowDialog(this) == DialogResult.OK)
        {
            OpenFile(dialog.FileName);
        }
    }

    private void OpenFile(string path)
    {
        try
        {
            var opened = Project.FromJson(File.ReadAllText(path));
            StopPlay();
            SetProject(opened);
            filePath = path;
            undo.Clear();
            redo.Clear();
            dirty = false;
            AfterChange();
            timeline.ZoomToFit();
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException or InvalidDataException or System.Text.Json.JsonException)
        {
            MessageBox.Show(this, $"Couldn't open {Path.GetFileName(path)}:\n\n{ex.Message}", "Open",
                MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }

    private bool Save()
    {
        timeline.CommitTimeEdit();
        if (filePath == null)
        {
            return SaveAs();
        }
        try
        {
            File.WriteAllText(filePath, project.ToJson(), new UTF8Encoding(false));
            dirty = false;
            AfterChange();
            return true;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            MessageBox.Show(this, $"Couldn't save {Path.GetFileName(filePath)}:\n\n{ex.Message}", "Save",
                MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return false;
        }
    }

    private bool SaveAs()
    {
        timeline.CommitTimeEdit();
        using var dialog = new SaveFileDialog
        {
            Filter = ProjectFilter,
            Title = "Save the stair light patterns",
            FileName = filePath != null ? Path.GetFileName(filePath) : "stairlights.slseq",
        };
        if (filePath != null)
        {
            dialog.InitialDirectory = Path.GetDirectoryName(filePath);
        }
        if (dialog.ShowDialog(this) != DialogResult.OK)
        {
            return false;
        }
        filePath = dialog.FileName;
        return Save();
    }

    // read a setup file (exported earlier, or downloaded from the controller) - replaces every pattern
    private void ImportSetup()
    {
        using var dialog = new OpenFileDialog { Filter = SetupFilter, Title = "Import a stair lights setup file" };
        if (dialog.ShowDialog(this) != DialogResult.OK)
        {
            return;
        }
        PatternFile.ParseResult parsed;
        try
        {
            parsed = PatternFile.Parse(File.ReadAllText(dialog.FileName));
        }
        catch (Exception ex) when (ex is FormatException or IOException or UnauthorizedAccessException)
        {
            MessageBox.Show(this, $"Couldn't import {Path.GetFileName(dialog.FileName)}:\n\n{ex.Message}", "Import",
                MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        var tooLong = parsed.Patterns.Where(p => p.TotalMs > StairPattern.MaxLengthMs).Select(p => p.Name).ToList();
        if (tooLong.Count > 0)
        {
            MessageBox.Show(this, $"These patterns run longer than {TimelineControl.FormatTime(StairPattern.MaxLengthMs)} and can't be edited here:\n\n" +
                string.Join("\n", tooLong), "Import", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        if (project.Patterns.Any(p => p.Lights.Any(l => l.Bars.Count > 0)) &&
            MessageBox.Show(this, $"Replace all {project.Patterns.Count} patterns with the {parsed.Patterns.Count} in the file?", "Import",
                MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
        {
            return;
        }
        string before = project.ToJson();
        StopPlay();
        project.Patterns = parsed.Patterns.Select(PatternFile.ToPattern).ToList();
        for (int idx = 0; idx < PatternFile.Lights; idx++)
        {
            if (!string.IsNullOrWhiteSpace(parsed.Names[idx]))
            {
                project.LightNames[idx] = parsed.Names[idx]!;
            }
        }
        project.Normalize();
        timeline.RefreshAll();
        timeline.CurrentPattern = 0;
        PushUndo(before);
        bool oddTimes = parsed.Patterns.Any(p => p.Steps.Any(s => s.Ms % Project.StepMs != 0));
        hoverLabel.Text = $"Imported {parsed.Patterns.Count} pattern{(parsed.Patterns.Count == 1 ? "" : "s")}." +
                          (oddTimes ? " Some times aren't whole tenths of a second - they're kept as they are." : "");
    }

    // every pattern in one setup file, in list order (pattern 1 first = openHAB's 1)
    private void ExportSetup()
    {
        timeline.CommitTimeEdit();
        var problems = new List<string>();
        if (project.Patterns.Count > PatternFile.MaxPatterns)
        {
            problems.Add($"{project.Patterns.Count} patterns - the controller takes at most {PatternFile.MaxPatterns}");
        }
        for (int p = 0; p < project.Patterns.Count; p++)
        {
            int steps = PatternFile.BuildSteps(project.Patterns[p]).Count;
            if (steps > PatternFile.MaxSteps)
            {
                problems.Add($"{p + 1}. {project.Patterns[p].Name}: {steps} steps - the controller takes at most {PatternFile.MaxSteps} per pattern");
            }
        }
        string text = PatternFile.ToText(project);
        int bytes = Encoding.UTF8.GetByteCount(text);
        if (bytes > PatternFile.MaxFileBytes)
        {
            problems.Add($"the file would be {bytes} bytes - the controller takes at most {PatternFile.MaxFileBytes}");
        }
        if (problems.Count > 0)
        {
            MessageBox.Show(this, "The setup file wasn't saved:\n\n" + string.Join("\n", problems), "Export",
                MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        using var dialog = new SaveFileDialog
        {
            Filter = SetupFilter,
            Title = "Export the stair lights setup file",
            FileName = lastExportPath != null ? Path.GetFileName(lastExportPath) : "stairlights.txt",
            InitialDirectory = lastExportPath != null ? Path.GetDirectoryName(lastExportPath) :
                               filePath != null ? Path.GetDirectoryName(filePath) : "",
        };
        if (dialog.ShowDialog(this) != DialogResult.OK)
        {
            return;
        }
        try
        {
            File.WriteAllText(dialog.FileName, text, new UTF8Encoding(false));
            lastExportPath = dialog.FileName;
        }
        catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
        {
            MessageBox.Show(this, $"Couldn't save {Path.GetFileName(dialog.FileName)}:\n\n{ex.Message}", "Export",
                MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        var list = project.Patterns.Select((p, i) => $"{i + 1}. {PatternFile.FileName(p, i + 1)}   " +
            (p.Static ? "(static)" : $"({PatternFile.BuildSteps(p).Count} steps)"));
        MessageBox.Show(this,
            $"Saved {Path.GetFileName(dialog.FileName)} ({bytes} bytes):\n\n{string.Join("\n", list)}\n\n" +
            "Upload it on the controller's Lights and patterns page (http://<controller>/lights). " +
            "openHAB picks a pattern by its number on Stair_Lights/Pattern; 0 = solid colour.",
            "Export", MessageBoxButtons.OK, MessageBoxIcon.Information);
    }

    // ------------------------------------------------------------------ patterns

    private void AddPattern()
    {
        string? name = Prompt.Show(this, "Add pattern", "Name for the new pattern:", $"Pattern {project.Patterns.Count + 1}");
        if (string.IsNullOrWhiteSpace(name))
        {
            return;
        }
        string before = project.ToJson();
        var pattern = StairPattern.Create(name.Trim());
        pattern.LengthMs = project.Patterns[timeline.CurrentPattern].LengthMs;
        project.Patterns.Add(pattern);
        timeline.RefreshAll();
        timeline.ShowPattern(project.Patterns.Count - 1);
        PushUndo(before);
    }

    private void DuplicatePattern(int index)
    {
        string before = project.ToJson();
        // a deep copy through JSON
        var copy = Project.FromJson(project.ToJson()).Patterns[index];
        copy.Name = $"{copy.Name} copy";
        project.Patterns.Insert(index + 1, copy);
        timeline.RefreshAll();
        timeline.ShowPattern(index + 1);
        PushUndo(before);
    }

    private void RenamePattern(int index)
    {
        var pattern = project.Patterns[index];
        string? name = Prompt.Show(this, "Rename pattern", $"Name for pattern {index + 1} (openHAB can pick it by name too):", pattern.Name);
        if (string.IsNullOrWhiteSpace(name) || name.Trim() == pattern.Name)
        {
            return;
        }
        string before = project.ToJson();
        pattern.Name = name.Trim();
        timeline.RefreshAll();
        PushUndo(before);
    }

    private void RemovePattern(int index)
    {
        var pattern = project.Patterns[index];
        if (project.Patterns.Count == 1)
        {
            MessageBox.Show(this, "The setup file needs at least one pattern.", "Remove pattern",
                MessageBoxButtons.OK, MessageBoxIcon.Information);
            return;
        }
        int onTimes = pattern.Lights.Sum(l => l.Bars.Count);
        if (MessageBox.Show(this, $"Remove {pattern.Name}" + (onTimes > 0 ? $" and its {onTimes} on-times?" : "?") +
                "\n\nThe patterns after it move up one number for openHAB.",
                "Remove pattern", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
        {
            return;
        }
        string before = project.ToJson();
        StopPlay();
        project.Patterns.RemoveAt(index);
        timeline.RefreshAll();
        PushUndo(before);
    }

    private void MovePattern(int delta)
    {
        int from = timeline.CurrentPattern, to = from + delta;
        if (to < 0 || to >= project.Patterns.Count)
        {
            return;
        }
        string before = project.ToJson();
        (project.Patterns[from], project.Patterns[to]) = (project.Patterns[to], project.Patterns[from]);
        timeline.RefreshAll();
        timeline.ShowPattern(to);
        PushUndo(before);
    }

    // ------------------------------------------------------------------ preview, help

    private void TogglePlay()
    {
        if (playTimer.Enabled)
        {
            StopPlay();
            return;
        }
        playClock.Restart();
        playTimer.Start();
        playButton.Text = "■ Stop";
    }

    private void StopPlay()
    {
        playTimer.Stop();
        playClock.Stop();
        timeline.PlayheadMs = null;
        playButton.Text = "▶ Play";
    }

    private void ShowHelp()
    {
        MessageBox.Show(this,
            "Each pattern is a group of the 14 stair lights (light 1 = the first LED on the strip). Time runs left to right " +
            "in 0.1 s steps; each pattern has its own length and starts over at the end.\n\n" +
            "• Pick a colour and brightness in the toolbar, then drag along an empty part of a light's row to add an on-time.\n" +
            "• Drag a bar to move it (up or down onto another light too), drag either end to change its length.\n" +
            "• Click a bar to select it: the toolbar shows its colour, and changing the toolbar colour or brightness changes it.\n" +
            "• With a bar selected, type how long it's on in seconds (like 2.5), then Enter; Esc cancels. Left, Right or Backspace edits the present time.\n" +
            "• Ctrl+click bars to select several: right-click one of them, or use the toolbar, Delete or a typed time, to change them all.\n" +
            "• Drag along a pattern's header row to select columns in it, or along the time ruler for the current pattern (Shift+click stretches them), then right-click them to copy and insert them to the left or right. Everything after them moves later and the pattern gets longer. The same menu inserts blank columns, with every light off, as wide as the selection.\n" +
            "• To insert columns somewhere else, copy them (Ctrl+C), select columns there - in another pattern too - and insert to the right (Ctrl+V) or left (Ctrl+Shift+V).\n" +
            "• On-times on the same light that touch and have the same colour and brightness become one.\n" +
            "• Double-click a bar to pick its colour; press Delete or right-click it to remove it.\n" +
            "• Double-click a light's or pattern's name to rename it.\n" +
            "• Static (the checkbox in a pattern's header, or the toolbar): the colours at 0.0 s stay on until openHAB picks another pattern - nothing plays.\n" +
            "• Ctrl+wheel zooms, Shift+wheel scrolls sideways. Fit (Ctrl+0) shows the longest pattern from start to end.\n" +
            "• Play (F5) previews the current pattern: the names on the left show each light's colour.\n\n" +
            "File > Export setup file saves every pattern in one .txt. Upload it on the controller's Lights and patterns " +
            "page (http://<controller>/lights). openHAB picks a pattern by its number (1 = first in the list) on " +
            "Stair_Lights/Pattern; 0 = the solid colour from the colour and brightness topics.",
            "How to edit", MessageBoxButtons.OK, MessageBoxIcon.Information);
    }

    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        base.OnFormClosing(e);
        if (!e.Cancel && !ConfirmDiscard())
        {
            e.Cancel = true;
        }
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            playTimer.Dispose();
            colorButton.Image?.Dispose();
        }
        base.Dispose(disposing);
    }
}
