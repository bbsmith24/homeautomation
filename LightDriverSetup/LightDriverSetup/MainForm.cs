using System.Diagnostics;
using System.Text;

namespace LightDriverSetup;

// LightDriverSetup - lay out a light sequence for one or more LightDriverCode controllers and
// export each controller's pattern file (upload it on the controller's setup page)
internal sealed class MainForm : Form
{
    private const string SequenceFilter = "Light sequence (*.ldseq)|*.ldseq|All files (*.*)|*.*";
    private const string PatternFilter = "Pattern files (*.txt)|*.txt|All files (*.*)|*.*";
    private const int MaxUndo = 200;

    private readonly TimelineControl timeline = new() { Dock = DockStyle.Fill };
    private readonly NumericUpDown lengthBox = new()
    {
        DecimalPlaces = 1,
        Increment = 0.1m,
        Minimum = Project.MinLengthMs / 1000m,
        Maximum = Project.MaxLengthMs / 1000m,
        Width = 80,
        TextAlign = HorizontalAlignment.Right,
    };
    private readonly ToolStripButton playButton = new("▶ Play");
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
    private string? filePath;
    private string? lastExportFolder;
    private bool dirty;
    private bool settingLength;

    public MainForm(string? openPath)
    {
        Text = "LightDriverSetup";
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
        timeline.CurrentControllerChanged += UpdateStatus;
        timeline.RenameControllerRequested += RenameController;
        timeline.RemoveControllerRequested += RemoveController;
        lengthBox.ValueChanged += (_, _) => ChangeLength();
        playTimer.Tick += (_, _) =>
        {
            int ms = (int)(playClock.ElapsedMilliseconds % project.LengthMs);
            timeline.PlayheadMs = ms;
            timeline.EnsureVisible(ms);
        };

        SetProject(project);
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
        file.DropDownItems.Add(Item("&Import pattern file into the current controller…", Keys.Control | Keys.I, (_, _) => ImportPattern()));
        file.DropDownItems.Add(Item("&Export pattern files…", Keys.Control | Keys.E, (_, _) => ExportPatterns()));
        file.DropDownItems.Add(new ToolStripSeparator());
        file.DropDownItems.Add(Item("E&xit", Keys.None, (_, _) => Close()));

        var edit = new ToolStripMenuItem("&Edit");
        undoItem = Item("&Undo", Keys.Control | Keys.Z, (_, _) => Undo());
        redoItem = Item("&Redo", Keys.Control | Keys.Y, (_, _) => Redo());
        edit.DropDownItems.Add(undoItem);
        edit.DropDownItems.Add(redoItem);

        var controllers = new ToolStripMenuItem("&Controllers");
        controllers.DropDownItems.Add(Item("&Add controller…", Keys.None, (_, _) => AddController()));
        controllers.DropDownItems.Add(Item("&Rename current controller…", Keys.F2, (_, _) => RenameController(timeline.CurrentController)));
        controllers.DropDownItems.Add(Item("Re&move current controller", Keys.None, (_, _) => RemoveController(timeline.CurrentController)));
        controllers.DropDownItems.Add(new ToolStripSeparator());
        controllers.DropDownItems.Add(Item("Move &up", Keys.None, (_, _) => MoveController(-1)));
        controllers.DropDownItems.Add(Item("Move &down", Keys.None, (_, _) => MoveController(1)));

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

        strip.Items.AddRange(new ToolStripItem[] { file, edit, controllers, view, help });
        return strip;
    }

    private static ToolStripMenuItem Item(string text, Keys keys, EventHandler click) =>
        new(text, null, click) { ShortcutKeys = keys };

    private ToolStrip BuildToolStrip()
    {
        var strip = new ToolStrip { GripStyle = ToolStripGripStyle.Hidden, Padding = new Padding(4, 2, 4, 2) };
        strip.Items.Add(new ToolStripLabel("Sequence length"));
        strip.Items.Add(new ToolStripControlHost(lengthBox));
        strip.Items.Add(new ToolStripLabel("s"));
        strip.Items.Add(new ToolStripSeparator());
        strip.Items.Add(new ToolStripButton("Zoom −", null, (_, _) => timeline.Zoom(0.8)));
        strip.Items.Add(new ToolStripButton("Zoom +", null, (_, _) => timeline.Zoom(1.25)));
        strip.Items.Add(new ToolStripButton("Fit", null, (_, _) => timeline.ZoomToFit()));
        strip.Items.Add(new ToolStripSeparator());
        playButton.Click += (_, _) => TogglePlay();
        strip.Items.Add(playButton);
        strip.Items.Add(new ToolStripSeparator());
        strip.Items.Add(new ToolStripButton("Add controller", null, (_, _) => AddController()));
        strip.Items.Add(new ToolStripButton("Export pattern files", null, (_, _) => ExportPatterns()));
        strip.Items.Add(new ToolStripSeparator());
        strip.Items.Add(currentLabel);
        return strip;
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
        lengthBox.Value = Math.Clamp(project.LengthMs / 1000m, lengthBox.Minimum, lengthBox.Maximum);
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
        int current = timeline.CurrentController;
        SetProject(Project.FromJson(state));
        timeline.CurrentController = current;
        dirty = true;
        AfterChange();
    }

    private void AfterChange()
    {
        Text = $"{(filePath == null ? "Untitled" : Path.GetFileName(filePath))}{(dirty ? " *" : "")} - LightDriverSetup";
        undoItem.Enabled = undo.Count > 0;
        redoItem.Enabled = redo.Count > 0;
        UpdateStatus();
    }

    // current controller and how many steps its pattern file would have
    private void UpdateStatus()
    {
        var controller = project.Controllers[timeline.CurrentController];
        int steps = PatternFile.BuildSteps(controller, project.LengthMs).Count;
        currentLabel.Text = $"Current controller: {controller.Name}";
        stepsLabel.Text = steps > PatternFile.MaxSteps
            ? $"{controller.Name}: {steps} steps - over the controller's {PatternFile.MaxSteps} step limit"
            : $"{controller.Name}: {steps} steps";
        stepsLabel.ForeColor = steps > PatternFile.MaxSteps ? Color.Red : SystemColors.ControlText;
    }

    private void ChangeLength()
    {
        if (settingLength)
        {
            return;
        }
        int ms = (int)Math.Round(lengthBox.Value * 10) * Project.StepMs;
        if (ms == project.LengthMs)
        {
            return;
        }
        string before = project.ToJson();
        project.SetLength(ms);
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
        var answer = MessageBox.Show(this, "Save changes to the sequence?", "LightDriverSetup",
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
        using var dialog = new OpenFileDialog { Filter = SequenceFilter, Title = "Open a light sequence" };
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
            Filter = SequenceFilter,
            Title = "Save the light sequence",
            FileName = filePath != null ? Path.GetFileName(filePath) : "lights.ldseq",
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

    // read a pattern file (from LightDriverCode or exported earlier) into the current controller
    private void ImportPattern()
    {
        var controller = project.Controllers[timeline.CurrentController];
        using var dialog = new OpenFileDialog { Filter = PatternFilter, Title = $"Import a pattern file into {controller.Name}" };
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
        long total = parsed.TotalMs;
        if (total > Project.MaxLengthMs)
        {
            MessageBox.Show(this, $"That pattern runs {TimelineControl.FormatTime(total)}; a sequence can be at most {TimelineControl.FormatTime(Project.MaxLengthMs)}.",
                "Import", MessageBoxButtons.OK, MessageBoxIcon.Warning);
            return;
        }
        if (controller.Lights.Any(l => l.Bars.Count > 0) &&
            MessageBox.Show(this, $"Replace everything in {controller.Name} with the pattern file?", "Import",
                MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
        {
            return;
        }
        string before = project.ToJson();
        if (total != project.LengthMs &&
            MessageBox.Show(this,
                $"The pattern runs {TimelineControl.FormatTime(total)} and the sequence is {TimelineControl.FormatTime(project.LengthMs)}.\n\n" +
                $"Change the sequence length to {TimelineControl.FormatTime(total)}?" +
                (total > project.LengthMs ? "\n\nIf you don't, the end of the pattern is cut off." : ""),
                "Import", MessageBoxButtons.YesNo, MessageBoxIcon.Question) == DialogResult.Yes)
        {
            project.SetLength((int)total);
        }
        PatternFile.ApplyTo(controller, parsed);
        project.Normalize();
        timeline.RefreshAll();
        SetLengthBox();
        PushUndo(before);
        bool oddTimes = parsed.Steps.Any(s => s.Ms % Project.StepMs != 0);
        hoverLabel.Text = $"Imported {parsed.Steps.Count} steps into {controller.Name}." +
                          (oddTimes ? " Some times aren't whole tenths of a second - they're kept as they are." : "");
    }

    // one pattern file per controller, named after the controller, plus "<name> lights.txt" with
    // its light names by port
    private void ExportPatterns()
    {
        timeline.CommitTimeEdit();
        using var dialog = new FolderBrowserDialog
        {
            Description = "Folder for the pattern files (one per controller)",
            UseDescriptionForTitle = true,
            SelectedPath = lastExportFolder ?? (filePath != null ? Path.GetDirectoryName(filePath) ?? "" : ""),
        };
        if (dialog.ShowDialog(this) != DialogResult.OK)
        {
            return;
        }
        string folder = dialog.SelectedPath;
        lastExportFolder = folder;
        var files = new List<(string Path, string Text, int Steps, string NamesPath, string NamesText)>();
        var problems = new List<string>();
        var usedNames = new HashSet<string>(StringComparer.OrdinalIgnoreCase);
        foreach (var controller in project.Controllers)
        {
            var steps = PatternFile.BuildSteps(controller, project.LengthMs);
            if (steps.Count > PatternFile.MaxSteps)
            {
                problems.Add($"{controller.Name}: {steps.Count} steps, the controller takes at most {PatternFile.MaxSteps} - not saved");
                continue;
            }
            string text = PatternFile.ToText(controller, project.LengthMs, steps);
            if (Encoding.UTF8.GetByteCount(text) > PatternFile.MaxFileBytes)
            {
                problems.Add($"{controller.Name}: the file is over the controller's {PatternFile.MaxFileBytes} byte limit - not saved");
                continue;
            }
            string baseName = SafeFileName(controller.Name);
            string name = baseName;
            for (int n = 2; usedNames.Contains(name) || usedNames.Contains(name + " lights"); n++)
            {
                name = $"{baseName} ({n})";
            }
            usedNames.Add(name);
            usedNames.Add(name + " lights");
            files.Add((Path.Combine(folder, name + ".txt"), text, steps.Count,
                Path.Combine(folder, name + " lights.txt"), PatternFile.NamesText(controller)));
        }
        var existing = files.SelectMany(f => new[] { f.Path, f.NamesPath })
            .Where(path => File.Exists(path)).Select(path => Path.GetFileName(path)).ToList();
        if (existing.Count > 0 &&
            MessageBox.Show(this, "Replace these files?\n\n" + string.Join("\n", existing), "Export",
                MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
        {
            return;
        }
        var saved = new List<string>();
        foreach (var file in files)
        {
            try
            {
                File.WriteAllText(file.Path, file.Text, new UTF8Encoding(false));
                saved.Add($"{Path.GetFileName(file.Path)}   ({file.Steps} steps)");
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                problems.Add($"{Path.GetFileName(file.Path)}: {ex.Message}");
                continue;
            }
            try
            {
                File.WriteAllText(file.NamesPath, file.NamesText, new UTF8Encoding(false));
                saved.Add($"{Path.GetFileName(file.NamesPath)}   (light names)");
            }
            catch (Exception ex) when (ex is IOException or UnauthorizedAccessException)
            {
                problems.Add($"{Path.GetFileName(file.NamesPath)}: {ex.Message}");
            }
        }
        string message = saved.Count > 0
            ? $"Saved in {folder}:\n\n{string.Join("\n", saved)}\n\nUpload each file on its controller's setup page (http://192.168.42.99/)."
            : "Nothing was saved.";
        if (problems.Count > 0)
        {
            message += "\n\nProblems:\n" + string.Join("\n", problems);
        }
        MessageBox.Show(this, message, "Export", MessageBoxButtons.OK,
            problems.Count > 0 ? MessageBoxIcon.Warning : MessageBoxIcon.Information);
    }

    private static string SafeFileName(string name)
    {
        var invalid = Path.GetInvalidFileNameChars();
        string safe = new string(name.Select(ch => invalid.Contains(ch) ? '_' : ch).ToArray()).Trim().TrimEnd('.');
        return safe.Length == 0 ? "controller" : safe;
    }

    // ------------------------------------------------------------------ controllers

    private void AddController()
    {
        string? name = Prompt.Show(this, "Add controller", "Name for the new controller:", $"Controller {project.Controllers.Count + 1}");
        if (string.IsNullOrWhiteSpace(name))
        {
            return;
        }
        string before = project.ToJson();
        project.Controllers.Add(LightController.Create(name.Trim()));
        timeline.RefreshAll();
        timeline.ShowController(project.Controllers.Count - 1);
        PushUndo(before);
    }

    private void RenameController(int index)
    {
        var controller = project.Controllers[index];
        string? name = Prompt.Show(this, "Rename controller", "Name for the controller:", controller.Name);
        if (string.IsNullOrWhiteSpace(name) || name.Trim() == controller.Name)
        {
            return;
        }
        string before = project.ToJson();
        controller.Name = name.Trim();
        timeline.RefreshAll();
        PushUndo(before);
    }

    private void RemoveController(int index)
    {
        var controller = project.Controllers[index];
        if (project.Controllers.Count == 1)
        {
            MessageBox.Show(this, "A sequence needs at least one controller.", "Remove controller",
                MessageBoxButtons.OK, MessageBoxIcon.Information);
            return;
        }
        int onTimes = controller.Lights.Sum(l => l.Bars.Count);
        if (MessageBox.Show(this, $"Remove {controller.Name}" + (onTimes > 0 ? $" and its {onTimes} on-times?" : "?"),
                "Remove controller", MessageBoxButtons.YesNo, MessageBoxIcon.Question) != DialogResult.Yes)
        {
            return;
        }
        string before = project.ToJson();
        project.Controllers.RemoveAt(index);
        timeline.RefreshAll();
        PushUndo(before);
    }

    private void MoveController(int delta)
    {
        int from = timeline.CurrentController, to = from + delta;
        if (to < 0 || to >= project.Controllers.Count)
        {
            return;
        }
        string before = project.ToJson();
        (project.Controllers[from], project.Controllers[to]) = (project.Controllers[to], project.Controllers[from]);
        timeline.RefreshAll();
        timeline.ShowController(to);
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
            "Each controller is one LightDriverCode board with 16 lights (ports 1-16). Time runs left to right in 0.1 s steps; " +
            "every controller's pattern is as long as the sequence and starts over at the end.\n\n" +
            "• Drag along an empty part of a light's row to add an on-time.\n" +
            "• Drag a bar to move it, drag either end to change its length.\n" +
            "• Click a bar, then type how long it's on in seconds (like 2.5) and press Enter; Esc cancels. Left, Right or Backspace edits the present time.\n" +
            "• Click a bar and press Delete, or right-click it, to remove it.\n" +
            "• Ctrl+click bars to select several: right-click one of them, press Delete or type a time to change them all.\n" +
            "• Double-click a light's or controller's name to rename it.\n" +
            "• Ctrl+wheel zooms, Shift+wheel scrolls sideways.\n" +
            "• Play (F5) previews the sequence: lit lights are highlighted on the left.\n\n" +
            "File > Export pattern files saves one .txt per controller. Upload each one on its controller's setup page " +
            "(join its LightDriverCode-XXXX WiFi, go to http://192.168.42.99/).",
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
        }
        base.Dispose(disposing);
    }
}
