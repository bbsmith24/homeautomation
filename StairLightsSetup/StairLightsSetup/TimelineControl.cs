using System.ComponentModel;
using System.Drawing.Drawing2D;
using System.Windows.Forms.VisualStyles;

namespace StairLightsSetup;

// The pattern editor: one row per stair light, grouped under its pattern, time across in 100 ms
// steps. Drag along an empty part of a row to add an on-time in the toolbar's colour, drag a bar to
// move it (up or down onto another light too), drag either end to change its length. Clicking a
// bar selects it and shows its colour in the toolbar; changing the toolbar colour then changes the
// bar, and typing a number sets how long it's on, in seconds. Ctrl+click selects several bars.
// Drag along a pattern's header row (or the time ruler, for the current pattern) to select columns (a
// slice of time, for every light in the pattern) to copy and insert. Double-click a name to rename it; right-click for more. Every pattern has its own length.
internal sealed class TimelineControl : Control
{
    // sizes at 96 dpi
    private const int NameWidthBase = 240;   // pattern headers carry the Static checkbox too
    private const int RulerHeightBase = 30;
    private const int RowHeightBase = 24;
    private const int GroupHeightBase = 26;
    private const int EdgeGripBase = 5;
    private const double MinPxPerStep = 0.02;   // an hour, the longest pattern, still fits
    private const double MaxPxPerStep = 80;

    private enum RowKind { Group, Light }

    private sealed record Row(RowKind Kind, int Pattern, int Light, int Top, int Height);

    private enum DragMode { None, Create, Move, ResizeStart, ResizeEnd, Columns }

    private readonly HScrollBar hScroll = new() { Dock = DockStyle.Bottom };
    private readonly VScrollBar vScroll = new() { Dock = DockStyle.Right };
    private readonly ContextMenuStrip menu = new();
    // scrolls while a drag is held past an edge of the rows
    private readonly System.Windows.Forms.Timer autoScroll = new() { Interval = 30 };
    private Point dragMouse;
    private readonly List<Row> rows = new();
    private Project project = Project.CreateDefault();
    private double pxPerStep = 10;
    private int contentHeight;
    private int currentPattern;
    private int? playheadMs;

    private DragMode drag = DragMode.None;
    private StairLight? dragLight;
    private int dragPattern;
    private ColorBar? dragBar;
    private int dragAnchorMs, dragLo, dragHi, dragDurMs;
    private double dragGrabMs;
    private string? dragBefore;

    private StairLight? selectedLight;
    private ColorBar? selectedBar;
    // every selected bar (Ctrl+click adds or removes one) - selectedBar is the last one clicked
    private readonly List<ColorBar> selectedBars = new();

    // the selected columns: from colLo up to colHi in colPattern (null = none)
    private StairPattern? colPattern;
    private int colAnchor, colLo, colHi;
    private CopiedColumns? copiedColumns;

    // open over the selected bar while its on-time is typed
    private readonly TimeBox timeBox = new() { Visible = false };
    private ColorBar? timedBar;
    private string timeBefore = "";

    // a change was made - the argument is the project as JSON from before it (for undo)
    public event Action<string>? Committed;
    public event Action<string>? HoverText;
    public event Action? CurrentPatternChanged;
    public event Action<int>? RenamePatternRequested;
    public event Action<int>? RemovePatternRequested;
    public event Action<int>? DuplicatePatternRequested;
    // the Static checkbox in a pattern's header was clicked - the argument is the pattern index
    public event Action<int>? StaticToggleRequested;
    // a bar was clicked (its colour should show in the toolbar), or null when none is selected
    public event Action<ColorBar?>? SelectedBarChanged;

    public TimelineControl()
    {
        SetStyle(ControlStyles.AllPaintingInWmPaint | ControlStyles.OptimizedDoubleBuffer | ControlStyles.UserPaint |
                 ControlStyles.ResizeRedraw | ControlStyles.Selectable, true);
        BackColor = Color.White;
        TabStop = true;
        // vScroll is docked first (higher index), so it runs full height and hScroll stops beside it
        Controls.Add(hScroll);
        Controls.Add(vScroll);
        Controls.Add(timeBox);
        timeBox.BringToFront();   // the front control is docked last, so the scroll bars keep their places
        timeBox.Done += CommitTimeEdit;
        timeBox.Cancelled += () => CloseTimeBox();
        timeBox.Leave += (_, _) => CommitTimeEdit();
        hScroll.ValueChanged += (_, _) => ViewMoved();
        vScroll.ValueChanged += (_, _) => ViewMoved();
        autoScroll.Tick += (_, _) => AutoScrollTick();
        RebuildRows();
    }

    // colour and brightness for new on-times (the toolbar's)
    [Browsable(false), DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public Color PaintColor { get; set; } = Color.White;

    [Browsable(false), DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public int PaintBrightness { get; set; } = 255;

    [Browsable(false), DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public Project Project
    {
        get => project;
        set
        {
            EndDrag(commit: false);
            CloseTimeBox();
            project = value;
            RefreshAll();
            CurrentPatternChanged?.Invoke();
        }
    }

    [Browsable(false), DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public int CurrentPattern
    {
        get => currentPattern;
        set
        {
            int index = Math.Clamp(value, 0, Math.Max(0, project.Patterns.Count - 1));
            if (index == currentPattern)
            {
                return;
            }
            currentPattern = index;
            Invalidate();
            CurrentPatternChanged?.Invoke();
        }
    }

    // red line across the current pattern's rows while the preview plays; null hides it
    [Browsable(false), DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public int? PlayheadMs
    {
        get => playheadMs;
        set
        {
            playheadMs = value;
            Invalidate();
        }
    }

    public ColorBar? SelectedBar => selectedBar;

    // call after the main form changes the project (patterns, lengths, names)
    public void RefreshAll()
    {
        ClearStaleSelection();
        currentPattern = Math.Clamp(currentPattern, 0, Math.Max(0, project.Patterns.Count - 1));
        RebuildRows();
    }

    // make a pattern current and scroll its rows into view
    public void ShowPattern(int index)
    {
        CurrentPattern = index;
        var row = rows.FirstOrDefault(r => r.Kind == RowKind.Group && r.Pattern == currentPattern);
        if (row != null)
        {
            SetScrollY(row.Top);
        }
    }

    // change the selected bars' colour and/or brightness (from the toolbar); null leaves that part
    // of each bar as it is. The brightness box goes through every value on the way to the one that's
    // wanted, so that only merges bars once the box is left (MergeBars), not at a value in passing
    public void ApplyToSelected(Color? color, int? brightness)
    {
        var bars = selectedBars.ToList();
        Change(() =>
        {
            foreach (var bar in bars)
            {
                bar.Rgb = color ?? bar.Rgb;
                bar.Brightness = Math.Clamp(brightness ?? bar.Brightness, 0, 255);
            }
        }, merge: brightness == null);
    }

    public void Zoom(double factor) => ZoomAt(factor, NameWidth + (ViewRight - NameWidth) / 2);

    // show the longest pattern from start to end
    public void ZoomToFit()
    {
        double steps = LongestMs / (double)Project.StepMs;
        pxPerStep = Math.Clamp((ViewRight - NameWidth - S(20)) / steps, MinPxPerStep, MaxPxPerStep);
        UpdateScrollbars();
        SetScrollX(0);
        ViewMoved();
    }

    // keep the playhead on screen
    public void EnsureVisible(int ms)
    {
        int x = MsToX(ms);
        if (x < NameWidth || x > ViewRight - S(20))
        {
            SetScrollX((int)Math.Round(ms / (double)Project.StepMs * pxPerStep) - S(40));
        }
    }

    public static string FormatTime(long ms)
    {
        if (ms < 60000)
        {
            return $"{ms / 1000.0:0.0} s";
        }
        return $"{ms / 60000}:{ms % 60000 / 1000.0:00.0}";
    }

    public static string Percent(int brightness) => $"{(int)Math.Round(brightness * 100 / 255.0)}%";

    // ------------------------------------------------------------------ layout

    private int S(int value) => (int)Math.Round(value * DeviceDpi / 96.0);
    private int NameWidth => S(NameWidthBase);
    private int RulerHeight => S(RulerHeightBase);
    private int ViewRight => ClientSize.Width - vScroll.Width;
    private int ViewBottom => ClientSize.Height - hScroll.Height;
    private int ScrollX => hScroll.Value;
    private int ScrollY => vScroll.Value;

    private void RebuildRows()
    {
        rows.Clear();
        int y = 0;
        for (int p = 0; p < project.Patterns.Count; p++)
        {
            rows.Add(new Row(RowKind.Group, p, -1, y, S(GroupHeightBase)));
            y += S(GroupHeightBase);
            for (int l = 0; l < project.Patterns[p].Lights.Count; l++)
            {
                rows.Add(new Row(RowKind.Light, p, l, y, S(RowHeightBase)));
                y += S(RowHeightBase);
            }
        }
        contentHeight = y;
        UpdateScrollbars();
        Invalidate();
    }

    private int LongestMs => project.Patterns.Count > 0 ? project.Patterns.Max(p => p.LengthMs) : StairPattern.MinLengthMs;

    private void UpdateScrollbars()
    {
        int contentWidth = (int)Math.Ceiling(LongestMs / (double)Project.StepMs * pxPerStep) + S(60);
        Configure(hScroll, contentWidth, ViewRight - NameWidth, S(20));
        Configure(vScroll, contentHeight + S(10), ViewBottom - RulerHeight, S(RowHeightBase));
    }

    private static void Configure(ScrollBar bar, int content, int view, int small)
    {
        view = Math.Max(1, view);
        bar.Minimum = 0;
        bar.Maximum = Math.Max(0, content - 1);
        bar.LargeChange = view;
        bar.SmallChange = small;
        bar.Enabled = content > view;
        int max = Math.Max(0, bar.Maximum - bar.LargeChange + 1);
        if (bar.Value > max)
        {
            bar.Value = max;
        }
    }

    private void SetScrollX(int value) => hScroll.Value = Math.Clamp(value, 0, Math.Max(0, hScroll.Maximum - hScroll.LargeChange + 1));

    private void SetScrollY(int value) => vScroll.Value = Math.Clamp(value, 0, Math.Max(0, vScroll.Maximum - vScroll.LargeChange + 1));

    private void ZoomAt(double factor, int anchorX)
    {
        double anchorMs = XToMs(anchorX);
        pxPerStep = Math.Clamp(pxPerStep * factor, MinPxPerStep, MaxPxPerStep);
        UpdateScrollbars();
        SetScrollX((int)Math.Round(anchorMs / Project.StepMs * pxPerStep) - (anchorX - NameWidth));
        ViewMoved();
    }

    protected override void OnResize(EventArgs e)
    {
        base.OnResize(e);
        UpdateScrollbars();
        ViewMoved();
    }

    protected override void OnDpiChangedAfterParent(EventArgs e)
    {
        base.OnDpiChangedAfterParent(e);
        RebuildRows();
    }

    private int MsToX(long ms) => NameWidth + (int)Math.Round(ms / (double)Project.StepMs * pxPerStep) - ScrollX;

    private double XToMs(int x) => (x - NameWidth + ScrollX) / pxPerStep * Project.StepMs;

    private static int SnapRound(double ms) => (int)Math.Round(ms / Project.StepMs, MidpointRounding.AwayFromZero) * Project.StepMs;

    private static int SnapFloor(double ms) => (int)Math.Floor(ms / Project.StepMs) * Project.StepMs;

    private Row? RowAt(int y)
    {
        if (y < RulerHeight || y >= ViewBottom)
        {
            return null;
        }
        int contentY = y - RulerHeight + ScrollY;
        return rows.FirstOrDefault(r => contentY >= r.Top && contentY < r.Top + r.Height);
    }

    private int RowY(Row row) => RulerHeight + row.Top - ScrollY;

    private StairLight LightOf(Row row) => project.Patterns[row.Pattern].Lights[row.Light];

    private int LengthOf(int pattern) => project.Patterns[pattern].LengthMs;

    // the bar under x and which part of it: an end (resize) or the middle (move)
    private (ColorBar? bar, DragMode mode) HitBar(StairLight light, int x)
    {
        int grip = S(EdgeGripBase);
        foreach (var bar in light.Bars)
        {
            int x1 = MsToX(bar.StartMs), x2 = MsToX(bar.EndMs);
            if (x < x1 - grip || x > x2 + grip)
            {
                continue;
            }
            int edge = Math.Min(grip, (x2 - x1) / 3);
            if (x <= x1 + edge)
            {
                return (bar, DragMode.ResizeStart);
            }
            if (x >= x2 - edge)
            {
                return (bar, DragMode.ResizeEnd);
            }
            return (bar, DragMode.Move);
        }
        return (null, DragMode.None);
    }

    // how far a bar can go without running into its neighbours or past the pattern's end
    private (int lo, int hi) Limits(StairLight light, ColorBar bar, int lengthMs)
    {
        int lo = 0, hi = lengthMs;
        foreach (var other in light.Bars)
        {
            if (ReferenceEquals(other, bar))
            {
                continue;
            }
            if (other.StartMs < bar.StartMs)
            {
                lo = Math.Max(lo, other.EndMs);
            }
            else
            {
                hi = Math.Min(hi, other.StartMs);
            }
        }
        return (lo, hi);
    }

    // the gap around an off time, or null if the light is on there / the gap is too small
    private static (int lo, int hi)? FreeSpace(StairLight light, int ms, int lengthMs)
    {
        if (ms < 0 || ms >= lengthMs)
        {
            return null;
        }
        int lo = 0, hi = lengthMs;
        foreach (var bar in light.Bars)
        {
            if (bar.StartMs <= ms && ms < bar.EndMs)
            {
                return null;
            }
            if (bar.EndMs <= ms)
            {
                lo = Math.Max(lo, bar.EndMs);
            }
            else
            {
                hi = Math.Min(hi, bar.StartMs);
            }
        }
        return hi - lo >= Project.StepMs ? (lo, hi) : null;
    }

    // where a bar of durMs could go on light (ignoring the bar itself), as close to wantStart as
    // possible: the gap it lands in and its start, or null if no gap on the light is long enough
    private static (int lo, int hi, int start)? FitBar(StairLight light, ColorBar bar, int wantStart, int durMs, int lengthMs)
    {
        (int lo, int hi, int start)? best = null;
        int bestDistance = int.MaxValue;
        int lo = 0;
        var others = light.Bars.Where(b => !ReferenceEquals(b, bar)).OrderBy(b => b.StartMs).ToList();
        for (int idx = 0; idx <= others.Count; idx++)
        {
            int hi = idx < others.Count ? others[idx].StartMs : lengthMs;
            if (hi - lo >= durMs)
            {
                int start = Math.Clamp(wantStart, lo, hi - durMs);
                int distance = Math.Abs(start - wantStart);
                if (distance < bestDistance)
                {
                    best = (lo, hi, start);
                    bestDistance = distance;
                }
            }
            if (idx < others.Count)
            {
                lo = Math.Max(lo, others[idx].EndMs);
            }
        }
        return best;
    }

    // ------------------------------------------------------------------ columns

    // selected columns only count in the pattern they were selected in (undo makes new patterns)
    private bool HasColumns => colPattern != null && currentPattern < project.Patterns.Count &&
                               ReferenceEquals(colPattern, project.Patterns[currentPattern]) && colHi <= colPattern.LengthMs;

    private bool OnRuler(Point p) => p.Y < RulerHeight && p.X >= NameWidth && p.X < ViewRight;

    private bool InColumns(int x) => HasColumns && XToMs(x) >= colLo && XToMs(x) < colHi;

    private void ClearColumns()
    {
        colPattern = null;
        Invalidate();
    }

    // select from the anchor's step to the one at ms, whichever way round
    private void SelectColumnsTo(double ms)
    {
        int length = colPattern!.LengthMs;
        int at = Math.Clamp(SnapFloor(ms), 0, SnapFloor(length - 1));
        colLo = Math.Min(colAnchor, at);
        colHi = Math.Min(length, Math.Max(colAnchor, at) + Project.StepMs);
        HoverText?.Invoke($"Columns {FormatTime(colLo)} to {FormatTime(colHi)} ({FormatTime(colHi - colLo)}) - right-click to copy and insert");
        Invalidate();
    }

    // start selecting there, or stretch the present selection to there
    private bool StartColumns(int x, bool extend)
    {
        var pattern = project.Patterns[currentPattern];
        double ms = XToMs(x);
        if (ms >= pattern.LengthMs)
        {
            ClearColumns();
            return false;
        }
        Select(null, null);
        if (!extend || !HasColumns)
        {
            colPattern = pattern;
            colAnchor = Math.Max(0, SnapFloor(ms));
        }
        SelectColumnsTo(ms);
        return true;
    }

    // mouse down on the ruler or the current pattern's header row: a left drag selects columns. A
    // right-click outside the selected ones selects the one under it, for the menu
    private void PressColumns(MouseEventArgs e)
    {
        if (e.Button == MouseButtons.Left)
        {
            if (StartColumns(e.X, extend: (ModifierKeys & Keys.Shift) != 0))
            {
                drag = DragMode.Columns;
                dragMouse = e.Location;
                Capture = true;
                autoScroll.Start();
            }
        }
        else if (e.Button == MouseButtons.Right && !InColumns(e.X))
        {
            StartColumns(e.X, extend: false);
        }
    }

    private void CopyColumns()
    {
        if (HasColumns)
        {
            copiedColumns = colPattern!.CopyColumns(colLo, colHi);
            HoverText?.Invoke($"Copied {FormatTime(colHi - colLo)} of columns");
        }
    }

    // as many blank columns as are selected: every light off
    private void InsertBlankColumns(bool left) => InsertColumns(left, new CopiedColumns(colHi - colLo, new()));

    // put columns in on one side of the selected ones, and select what was put in
    private void InsertColumns(bool left, CopiedColumns? columns)
    {
        if (!HasColumns || columns == null)
        {
            return;
        }
        var pattern = colPattern!;
        if (pattern.LengthMs + columns.LengthMs > StairPattern.MaxLengthMs)
        {
            HoverText?.Invoke($"Not inserted - the pattern would be longer than {FormatTime(StairPattern.MaxLengthMs)}.");
            return;
        }
        int at = left ? colLo : colHi;
        Change(() => pattern.InsertColumns(columns, at));
        colAnchor = colLo = at;
        colHi = at + columns.LengthMs;
        RefreshAll();
        HoverText?.Invoke($"Inserted {FormatTime(columns.LengthMs)} at {FormatTime(at)} - the pattern is now {FormatTime(pattern.LengthMs)}");
    }

    private void AddColumnItems()
    {
        menu.Items.Add("Copy and insert to the left", null, (_, _) => { CopyColumns(); InsertColumns(left: true, copiedColumns); });
        menu.Items.Add("Copy and insert to the right", null, (_, _) => { CopyColumns(); InsertColumns(left: false, copiedColumns); });
        menu.Items.Add(new ToolStripSeparator());
        menu.Items.Add(new ToolStripMenuItem($"Copy columns {FormatTime(colLo)} to {FormatTime(colHi)}", null, (_, _) => CopyColumns())
            { ShortcutKeyDisplayString = "Ctrl+C" });
        string copied = copiedColumns == null ? "" : $" ({FormatTime(copiedColumns.LengthMs)})";
        menu.Items.Add(new ToolStripMenuItem($"Insert copied columns{copied} to the left", null, (_, _) => InsertColumns(left: true, copiedColumns))
            { ShortcutKeyDisplayString = "Ctrl+Shift+V", Enabled = copiedColumns != null });
        menu.Items.Add(new ToolStripMenuItem($"Insert copied columns{copied} to the right", null, (_, _) => InsertColumns(left: false, copiedColumns))
            { ShortcutKeyDisplayString = "Ctrl+V", Enabled = copiedColumns != null });
        menu.Items.Add(new ToolStripSeparator());
        string width = FormatTime(colHi - colLo);
        menu.Items.Add($"Insert blank columns ({width}) to the left", null, (_, _) => InsertBlankColumns(left: true));
        menu.Items.Add($"Insert blank columns ({width}) to the right", null, (_, _) => InsertBlankColumns(left: false));
    }

    // ------------------------------------------------------------------ editing

    private void Change(Action edit, bool merge = true)
    {
        string before = project.ToJson();
        edit();
        if (merge)
        {
            MergeBars();
        }
        ClearStaleSelection();
        Invalidate();
        CommitIfChanged(before);
    }

    // merge on-times that touch and look the same. A selected one that goes leaves the one it went into
    // selected instead
    public void MergeBars()
    {
        foreach (var light in project.Patterns.SelectMany(p => p.Lights))
        {
            light.MergeBars((gone, kept) =>
            {
                int at = selectedBars.IndexOf(gone);
                if (at >= 0)
                {
                    selectedBars[at] = kept;
                    if (selectedBars.IndexOf(kept) != selectedBars.LastIndexOf(kept))
                    {
                        selectedBars.Remove(kept);   // the later place stays, so the last one clicked is still last
                    }
                }
                selectedBar = ReferenceEquals(selectedBar, gone) ? kept : selectedBar;
                timedBar = ReferenceEquals(timedBar, gone) ? kept : timedBar;
            });
        }
        Invalidate();
    }

    private void CommitIfChanged(string? before)
    {
        if (before != null && before != project.ToJson())
        {
            Committed?.Invoke(before);
        }
    }

    // the light a bar is on, or null if it's gone from the project
    private StairLight? LightWith(ColorBar bar) => project.Patterns.SelectMany(g => g.Lights).FirstOrDefault(l => l.Bars.Contains(bar));

    private void ClearStaleSelection()
    {
        selectedBars.RemoveAll(b => LightWith(b) == null);
        if (selectedBar == null)
        {
            return;
        }
        if (selectedLight == null || !selectedLight.Bars.Contains(selectedBar) ||
            !project.Patterns.Any(p => p.Lights.Contains(selectedLight)))
        {
            var last = selectedBars.LastOrDefault();
            SetMainSelection(last == null ? null : LightWith(last), last);
        }
    }

    private void Select(StairLight? light, ColorBar? bar)
    {
        selectedBars.Clear();
        if (bar != null)
        {
            selectedBars.Add(bar);
        }
        SetMainSelection(light, bar);
    }

    // Ctrl+click: add the bar to the selection, or take it out
    private void ToggleSelected(StairLight light, ColorBar bar)
    {
        if (selectedBars.Remove(bar))
        {
            var last = selectedBars.LastOrDefault();
            SetMainSelection(last == null ? null : LightWith(last), last);
        }
        else
        {
            selectedBars.Add(bar);
            SetMainSelection(light, bar);
        }
    }

    private void SetMainSelection(StairLight? light, ColorBar? bar)
    {
        bool changed = !ReferenceEquals(bar, selectedBar);
        if (changed)
        {
            CloseTimeBox();
        }
        selectedLight = light;
        selectedBar = bar;
        if (changed)
        {
            SelectedBarChanged?.Invoke(bar);
        }
        Invalidate();
    }

    // ---- typing the selected bar's on-time

    // open the box over the selected bar: with text in it, or its present on-time when null.
    // caretFromEnd is how many characters the caret starts from the end
    private void OpenTimeBox(string? text, int caretFromEnd = 0)
    {
        if (selectedBar == null || drag != DragMode.None)
        {
            return;
        }
        timedBar = selectedBar;
        timeBefore = TimeBox.TextFor(selectedBar.DurationMs);
        timeBox.Text = text ?? timeBefore;
        if (!PlaceTimeBox())
        {
            ScrollToSelected();
            PlaceTimeBox();
        }
        timeBox.Visible = true;
        timeBox.Focus();
        timeBox.Select(Math.Max(0, timeBox.TextLength - caretFromEnd), 0);
        timeBox.Modified = text != null;
        HoverText?.Invoke("On-time in seconds - Enter to set it, Esc to cancel");
    }

    // put the box over its bar - false if the bar is scrolled out of view
    private bool PlaceTimeBox()
    {
        var row = rows.FirstOrDefault(r => r.Kind == RowKind.Light && ReferenceEquals(LightOf(r), selectedLight));
        if (row == null || timedBar == null)
        {
            return false;
        }
        int x1 = MsToX(timedBar.StartMs), x2 = MsToX(timedBar.EndMs), y = RowY(row);
        timeBox.Width = S(60);
        // centred on the part of the bar that shows
        int middle = (Math.Max(x1, NameWidth) + Math.Min(x2, ViewRight)) / 2;
        timeBox.Location = new Point(
            Math.Max(NameWidth, Math.Min(middle - timeBox.Width / 2, ViewRight - timeBox.Width)),
            y + (row.Height - timeBox.Height) / 2);
        return x2 > NameWidth && x1 < ViewRight && y >= RulerHeight && y + row.Height <= ViewBottom;
    }

    private void ScrollToSelected()
    {
        var row = rows.FirstOrDefault(r => r.Kind == RowKind.Light && ReferenceEquals(LightOf(r), selectedLight));
        if (row == null || selectedBar == null)
        {
            return;
        }
        int y = RowY(row);
        if (y < RulerHeight || y + row.Height > ViewBottom)
        {
            SetScrollY(row.Top - S(GroupHeightBase));
        }
        if (MsToX(selectedBar.EndMs) <= NameWidth || MsToX(selectedBar.StartMs) >= ViewRight)
        {
            SetScrollX((int)Math.Round(selectedBar.StartMs / (double)Project.StepMs * pxPerStep) - S(40));
        }
    }

    // scrolled, zoomed or resized: the box stays with its bar, and is done when the bar leaves view
    private void ViewMoved()
    {
        if (timeBox.Visible && !PlaceTimeBox())
        {
            CommitTimeEdit();
        }
        Invalidate();
    }

    // close the box without using what's in it - returns the bar it was open for
    private ColorBar? CloseTimeBox()
    {
        var bar = timedBar;
        if (bar == null)
        {
            return null;
        }
        timedBar = null;   // first: losing the focus would commit again
        if (timeBox.Focused)
        {
            Focus();   // before hiding, or the focus would go to some other control
        }
        timeBox.Visible = false;
        HoverText?.Invoke("");
        return bar;
    }

    // use the typed on-time, if one is being typed, for every selected bar. A bar keeps its start;
    // its end moves, but not into the light's next on-time or past the end of the pattern
    public void CommitTimeEdit()
    {
        int? typed = timeBox.Milliseconds;
        var bars = selectedBars.Where(b => LightWith(b) != null).ToList();
        // left as it was, so an odd imported time isn't touched
        bool same = !timeBox.Modified || (bars.Count == 1 && timeBox.Text == timeBefore);
        if (CloseTimeBox() == null || bars.Count == 0 || same || typed is not int ms)
        {
            return;
        }
        if (ms < Project.StepMs)
        {
            HoverText?.Invoke($"The shortest on-time is {FormatTime(Project.StepMs)} - not changed. Press Delete to remove the on-time.");
            return;
        }
        int cut = bars.Count(b => RoomFor(b) < ms);
        Change(() => bars.ForEach(b => b.EndMs = b.StartMs + Math.Min(ms, RoomFor(b))));
        HoverText?.Invoke(bars.Count > 1
            ? $"{bars.Count} on-times set to {FormatTime(ms)}" + (cut > 0 ? $" - {cut} had less room and got what fits" : "")
            : cut > 0
            ? $"Only {FormatTime(bars[0].DurationMs)} fits before the light's next on-time or the end of the pattern - set to that."
            : BarText(bars[0]));

        int RoomFor(ColorBar b)
        {
            var on = LightWith(b)!;
            return Limits(on, b, project.Patterns.First(p => p.Lights.Contains(on)).LengthMs).hi - b.StartMs;
        }
    }

    private void DeleteBars(List<ColorBar> bars) => Change(() => bars.ForEach(bar => LightWith(bar)?.Bars.Remove(bar)));

    // what a right-clicked bar's menu acts on: the whole selection if the bar is in it, else just the bar
    private List<ColorBar> MenuBars(ColorBar bar) => selectedBars.Contains(bar) ? selectedBars.ToList() : new List<ColorBar> { bar };

    private void RenameLight(Row row)
    {
        string current = project.LightNames[row.Light];
        string? name = Prompt.Show(FindForm(), "Rename light",
            $"Name for light {row.Light + 1} (the same in every pattern):", current);
        if (!string.IsNullOrWhiteSpace(name))
        {
            Change(() => project.LightNames[row.Light] = name.Trim());
        }
    }

    // pick a colour for bars, starting from bar's
    private void PickColor(ColorBar bar, List<ColorBar> bars)
    {
        using var dialog = new ColorDialog { Color = bar.Rgb, FullOpen = true, AnyColor = true };
        if (dialog.ShowDialog(FindForm()) == DialogResult.OK)
        {
            Change(() => bars.ForEach(b => b.Rgb = dialog.Color));
            SelectedBarChanged?.Invoke(bar);
        }
    }

    private void EndDrag(bool commit)
    {
        if (drag == DragMode.None)
        {
            return;
        }
        drag = DragMode.None;
        autoScroll.Stop();
        Capture = false;
        dragLight?.SortBars();
        if (commit)
        {
            MergeBars();
            CommitIfChanged(dragBefore);
        }
        dragBefore = null;
        dragLight = null;
        dragBar = null;
        Invalidate();
    }

    private static string BarText(ColorBar bar) =>
        $"{bar.Color} at {Percent(bar.Brightness)}, on {FormatTime(bar.StartMs)} to {FormatTime(bar.EndMs)} ({FormatTime(bar.DurationMs)})";

    private string LightTitle(int pattern, int light) =>
        $"{project.Patterns[pattern].Name} / {light + 1}. {project.LightNames[light]}";

    // the Static checkbox (and its label) at the left of a pattern's header row
    private Rectangle StaticBoxRect(Row row)
    {
        int size = S(13);
        return new Rectangle(S(6), RowY(row) + (row.Height - size) / 2, size, size);
    }

    private const string StaticLabel = "Static";

    private Rectangle StaticHitRect(Row row)
    {
        var box = StaticBoxRect(row);
        int labelW = TextRenderer.MeasureText(StaticLabel, Font).Width;
        return new Rectangle(box.X - S(2), RowY(row), box.Width + S(4) + labelW, row.Height);
    }

    private bool OnStaticBox(Row? row, Point p) =>
        row != null && row.Kind == RowKind.Group && p.X < NameWidth && StaticHitRect(row).Contains(p);

    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e);
        Focus();
        if (OnRuler(e.Location))
        {
            PressColumns(e);
            return;
        }
        var row = RowAt(e.Y);
        if (row == null || e.X >= ViewRight)
        {
            return;
        }
        CurrentPattern = row.Pattern;
        if (e.Button == MouseButtons.Left && OnStaticBox(row, e.Location))
        {
            StaticToggleRequested?.Invoke(row.Pattern);
            return;
        }
        if (row.Kind == RowKind.Group && e.X >= NameWidth)
        {
            PressColumns(e);
            return;
        }
        if (e.Button != MouseButtons.Left || row.Kind != RowKind.Light || e.X < NameWidth)
        {
            return;
        }
        ClearColumns();
        var light = LightOf(row);
        int length = LengthOf(row.Pattern);
        var (bar, mode) = HitBar(light, e.X);
        if ((ModifierKeys & Keys.Control) != 0)
        {
            // only selects - it never adds or moves a bar
            if (bar != null)
            {
                ToggleSelected(light, bar);
                HoverText?.Invoke($"{selectedBars.Count} on-time{(selectedBars.Count == 1 ? "" : "s")} selected");
            }
            return;
        }
        string before = project.ToJson();
        if (bar != null)
        {
            (dragLo, dragHi) = Limits(light, bar, length);
            dragGrabMs = XToMs(e.X) - bar.StartMs;
            dragDurMs = bar.DurationMs;
        }
        else
        {
            int ms = SnapFloor(XToMs(e.X));
            var space = FreeSpace(light, ms, length);
            if (space == null)
            {
                Select(null, null);
                return;
            }
            var (lo, hi) = space.Value;
            int start = Math.Max(lo, Math.Min(ms, hi - Project.StepMs));
            bar = new ColorBar { StartMs = start, EndMs = Math.Min(start + Project.StepMs, hi), Rgb = PaintColor, Brightness = PaintBrightness };
            light.Bars.Add(bar);
            light.SortBars();
            (dragLo, dragHi) = (lo, hi);
            dragAnchorMs = start;
            mode = DragMode.Create;
        }
        drag = mode;
        dragLight = light;
        dragPattern = row.Pattern;
        dragBar = bar;
        dragBefore = before;
        Select(light, bar);
        dragMouse = e.Location;
        Capture = true;
        autoScroll.Start();
        HoverText?.Invoke($"{LightTitle(row.Pattern, row.Light)}   {BarText(bar)}");
        Invalidate();
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        if (drag != DragMode.None && (MouseButtons & MouseButtons.Left) == 0)
        {
            EndDrag(commit: true);   // the button came up somewhere we didn't see
        }
        if (drag != DragMode.None && (dragBar != null || drag == DragMode.Columns))
        {
            dragMouse = e.Location;
            DragTo(e.X, e.Y);
            return;
        }
        Hover(e.Location);
    }

    private void DragTo(int x, int y)
    {
        double ms = XToMs(x);
        if (drag == DragMode.Columns)
        {
            SelectColumnsTo(ms);
            return;
        }
        var bar = dragBar!;
        if (drag == DragMode.Move)
        {
            MoveToRowAt(y, bar, SnapRound(ms - dragGrabMs));
        }
        switch (drag)
        {
            case DragMode.Create:
            {
                int at = SnapFloor(ms);
                bar.StartMs = Math.Max(dragLo, Math.Min(dragAnchorMs, at));
                bar.EndMs = Math.Min(dragHi, Math.Max(dragAnchorMs, at) + Project.StepMs);
                break;
            }
            case DragMode.Move:
            {
                int start = Math.Max(dragLo, Math.Min(SnapRound(ms - dragGrabMs), dragHi - dragDurMs));
                bar.StartMs = start;
                bar.EndMs = start + dragDurMs;
                break;
            }
            case DragMode.ResizeStart:
                bar.StartMs = Math.Max(dragLo, Math.Min(SnapRound(ms), bar.EndMs - Project.StepMs));
                break;
            case DragMode.ResizeEnd:
                bar.EndMs = Math.Min(dragHi, Math.Max(SnapRound(ms), bar.StartMs + Project.StepMs));
                break;
        }
        int lightIdx = project.Patterns[dragPattern].Lights.IndexOf(dragLight!);
        HoverText?.Invoke($"{LightTitle(dragPattern, Math.Max(0, lightIdx))}   {BarText(bar)}");
        Invalidate();
    }

    // while moving a bar: if the mouse is over another light and the bar fits there, take it
    // across, landing as close to wantStart as the target light's other on-times allow
    private void MoveToRowAt(int y, ColorBar bar, int wantStart)
    {
        // above or below the rows (while auto-scrolling) counts as the edge row
        var row = RowAt(Math.Clamp(y, RulerHeight, ViewBottom - 1));
        if (row == null || row.Kind != RowKind.Light)
        {
            return;
        }
        var target = LightOf(row);
        int length = LengthOf(row.Pattern);
        if (ReferenceEquals(target, dragLight) || FitBar(target, bar, wantStart, dragDurMs, length) is not { } fit)
        {
            return;
        }
        dragLight!.Bars.Remove(bar);
        bar.StartMs = fit.start;
        bar.EndMs = fit.start + dragDurMs;
        target.Bars.Add(bar);
        target.SortBars();
        (dragLo, dragHi) = (fit.lo, fit.hi);
        dragLight = target;
        dragPattern = row.Pattern;
        selectedLight = target;
        CurrentPattern = row.Pattern;
    }

    // while dragging with the mouse held past an edge, scroll that way - faster the further past
    // it is - and keep the dragged bar under the mouse
    private void AutoScrollTick()
    {
        if (drag == DragMode.None || (dragBar == null && drag != DragMode.Columns))
        {
            autoScroll.Stop();
            return;
        }
        if ((MouseButtons & MouseButtons.Left) == 0)
        {
            EndDrag(commit: true);   // the button came up somewhere we didn't see
            return;
        }
        int margin = S(8);
        int dx = 0, dy = 0;
        if (dragMouse.X < NameWidth + margin)
        {
            dx = dragMouse.X - (NameWidth + margin);
        }
        else if (dragMouse.X > ViewRight - margin)
        {
            dx = dragMouse.X - (ViewRight - margin);
        }
        // only a bar move can change rows, so only it scrolls up and down
        if (drag == DragMode.Move)
        {
            if (dragMouse.Y < RulerHeight + margin)
            {
                dy = dragMouse.Y - (RulerHeight + margin);
            }
            else if (dragMouse.Y > ViewBottom - margin)
            {
                dy = dragMouse.Y - (ViewBottom - margin);
            }
        }
        if (dx == 0 && dy == 0)
        {
            return;
        }
        int oldX = ScrollX, oldY = ScrollY;
        SetScrollX(ScrollX + Speed(dx));
        SetScrollY(ScrollY + Speed(dy));
        if (ScrollX != oldX || ScrollY != oldY)
        {
            DragTo(dragMouse.X, dragMouse.Y);
        }

        int Speed(int past) => past == 0 ? 0 : Math.Sign(past) * Math.Min(S(4) + Math.Abs(past) / 2, S(60));
    }

    private void Hover(Point p)
    {
        var row = RowAt(p.Y);
        Cursor cursor = Cursors.Default;
        string text = "";
        if (row != null && p.X >= NameWidth && p.X < ViewRight)
        {
            int ms = Math.Max(0, SnapFloor(XToMs(p.X)));
            text = FormatTime(ms);
            if (row.Kind == RowKind.Light)
            {
                var light = LightOf(row);
                var (bar, mode) = HitBar(light, p.X);
                cursor = mode switch
                {
                    DragMode.ResizeStart or DragMode.ResizeEnd => Cursors.SizeWE,
                    DragMode.Move => Cursors.SizeAll,
                    _ => ms < LengthOf(row.Pattern) ? Cursors.Cross : Cursors.Default,
                };
                text = $"{LightTitle(row.Pattern, row.Light)}   {FormatTime(ms)}" +
                       (bar != null ? $"   {BarText(bar)}" : "");
            }
            else
            {
                text = $"{project.Patterns[row.Pattern].Name}   {FormatTime(ms)} - drag along this row to select columns, right-click to copy and insert them";
            }
        }
        else if (row != null && row.Kind == RowKind.Light && p.X < NameWidth)
        {
            text = $"Light {row.Light + 1} - double-click to rename it (the same name in every pattern)";
        }
        else if (OnRuler(p))
        {
            text = $"{FormatTime(Math.Max(0, SnapFloor(XToMs(p.X))))} - drag along the ruler to select columns, right-click to copy and insert them";
        }
        else if (OnStaticBox(row, p))
        {
            cursor = Cursors.Hand;
            text = project.Patterns[row!.Pattern].Static
                ? $"Pattern {row.Pattern + 1} is static: the colours at 0.0 s stay on until openHAB picks another pattern. Click to make it play."
                : $"Pattern {row.Pattern + 1} plays and repeats. Click to make it static (the colours at 0.0 s stay on).";
        }
        else if (row != null && row.Kind == RowKind.Group)
        {
            text = $"Pattern {row.Pattern + 1} - double-click to rename it, right-click for more";
        }
        Cursor = cursor;
        HoverText?.Invoke(text);
    }

    protected override void OnMouseUp(MouseEventArgs e)
    {
        base.OnMouseUp(e);
        if (drag != DragMode.None)
        {
            EndDrag(commit: true);
            return;
        }
        if (e.Button == MouseButtons.Right)
        {
            ShowMenu(e.Location);
        }
    }

    protected override void OnMouseLeave(EventArgs e)
    {
        base.OnMouseLeave(e);
        if (drag == DragMode.None)
        {
            HoverText?.Invoke("");
        }
    }

    protected override void OnMouseDoubleClick(MouseEventArgs e)
    {
        base.OnMouseDoubleClick(e);
        var row = RowAt(e.Y);
        if (e.Button != MouseButtons.Left || row == null || e.X >= ViewRight)
        {
            return;
        }
        if (row.Kind == RowKind.Group)
        {
            // a quick second click on the checkbox is just another toggle, not a rename, and past the
            // name it's selecting columns
            if (e.X < NameWidth && !OnStaticBox(row, e.Location))
            {
                RenamePatternRequested?.Invoke(row.Pattern);
            }
        }
        else if (e.X < NameWidth)
        {
            RenameLight(row);
        }
        else if ((ModifierKeys & Keys.Control) == 0 && HitBar(LightOf(row), e.X).bar is { } bar)
        {
            EndDrag(commit: true);   // the second press started a move - nothing has moved
            PickColor(bar, new List<ColorBar> { bar });
        }
    }

    protected override void OnMouseWheel(MouseEventArgs e)
    {
        base.OnMouseWheel(e);
        if ((ModifierKeys & Keys.Control) != 0)
        {
            ZoomAt(e.Delta > 0 ? 1.25 : 0.8, Math.Max(e.X, NameWidth));
        }
        else if ((ModifierKeys & Keys.Shift) != 0)
        {
            SetScrollX(ScrollX - e.Delta);
        }
        else
        {
            SetScrollY(ScrollY - (int)(e.Delta / 120.0 * 3 * S(RowHeightBase)));
        }
    }

    protected override void OnKeyDown(KeyEventArgs e)
    {
        base.OnKeyDown(e);
        if (e.KeyCode == Keys.Delete && drag == DragMode.None && selectedLight != null && selectedBar != null)
        {
            DeleteBars(selectedBars.ToList());
            e.Handled = true;
        }
        else if (HasColumns && drag == DragMode.None &&
                 e.KeyData is (Keys.Control | Keys.C) or (Keys.Control | Keys.V) or (Keys.Control | Keys.Shift | Keys.V) or Keys.Escape)
        {
            switch (e.KeyData)
            {
                case Keys.Control | Keys.C:
                    CopyColumns();
                    break;
                case Keys.Escape:
                    ClearColumns();
                    break;
                default:
                    InsertColumns(left: e.Shift, copiedColumns);
                    break;
            }
            e.Handled = true;
        }
        else if (e.KeyData is Keys.Left or Keys.Right && selectedBar != null)
        {
            // edit the present on-time, with the caret at the end (Left: one in from it)
            OpenTimeBox(null, e.KeyData == Keys.Left ? 1 : 0);
            e.Handled = true;
        }
    }

    // the arrows would otherwise move the focus to another control
    protected override bool IsInputKey(Keys keyData) =>
        (keyData is Keys.Left or Keys.Right && selectedBar != null) || base.IsInputKey(keyData);

    // with a bar selected, a digit or decimal point starts a new on-time; Backspace edits the present one
    protected override void OnKeyPress(KeyPressEventArgs e)
    {
        base.OnKeyPress(e);
        if (selectedBar == null || drag != DragMode.None)
        {
            return;
        }
        if (TimeBox.IsTimeKey(e.KeyChar))
        {
            OpenTimeBox(e.KeyChar == ',' ? "." : e.KeyChar.ToString());
            e.Handled = true;
        }
        else if (e.KeyChar == '\b')
        {
            OpenTimeBox(TimeBox.TextFor(selectedBar.DurationMs)[..^1]);
            e.Handled = true;
        }
    }

    private void ShowMenu(Point p)
    {
        if (OnRuler(p))
        {
            if (InColumns(p.X))
            {
                menu.Items.Clear();
                AddColumnItems();
                menu.Show(this, p);
            }
            return;
        }
        var row = RowAt(p.Y);
        if (row == null || p.X >= ViewRight)
        {
            return;
        }
        menu.Items.Clear();
        if (row.Pattern == currentPattern && p.X >= NameWidth && InColumns(p.X))
        {
            AddColumnItems();
            menu.Items.Add(new ToolStripSeparator());
        }
        if (row.Kind == RowKind.Group)
        {
            menu.Items.Add("Rename pattern…", null, (_, _) => RenamePatternRequested?.Invoke(row.Pattern));
            menu.Items.Add("Duplicate pattern", null, (_, _) => DuplicatePatternRequested?.Invoke(row.Pattern));
            menu.Items.Add("Remove pattern", null, (_, _) => RemovePatternRequested?.Invoke(row.Pattern));
        }
        else
        {
            var light = LightOf(row);
            int length = LengthOf(row.Pattern);
            if (p.X >= NameWidth)
            {
                var (bar, _) = HitBar(light, p.X);
                if (bar != null)
                {
                    var bars = MenuBars(bar);
                    menu.Items.Add(bars.Count > 1 ? $"Change colour of these {bars.Count} on-times…" : "Change colour…", null, (_, _) => PickColor(bar, bars));
                    if (bars.Count == 1)
                    {
                        menu.Items.Add("Use this colour for new on-times", null, (_, _) => Select(light, bar));
                    }
                    menu.Items.Add(bars.Count > 1 ? $"Delete these {bars.Count} on-times" : "Delete this on-time", null, (_, _) => DeleteBars(bars));
                    menu.Items.Add(new ToolStripSeparator());
                }
            }
            menu.Items.Add("Rename light…", null, (_, _) => RenameLight(row));
            menu.Items.Add("On for the whole pattern (toolbar colour)", null, (_, _) => Change(() =>
            {
                light.Bars.Clear();
                light.Bars.Add(new ColorBar { StartMs = 0, EndMs = length, Rgb = PaintColor, Brightness = PaintBrightness });
            }));
            var recolor = menu.Items.Add("Give all its on-times the toolbar colour", null, (_, _) => Change(() =>
            {
                foreach (var bar in light.Bars)
                {
                    bar.Rgb = PaintColor;
                    bar.Brightness = PaintBrightness;
                }
            }));
            recolor.Enabled = light.Bars.Count > 0;
            var clear = menu.Items.Add("Clear this light", null, (_, _) => Change(() => light.Bars.Clear()));
            clear.Enabled = light.Bars.Count > 0;
        }
        menu.Show(this, p);
    }

    // ------------------------------------------------------------------ drawing

    private int LabelStepMs()
    {
        int[] candidates = { 100, 200, 500, 1000, 2000, 5000, 10000, 15000, 30000, 60000, 120000, 300000, 600000 };
        foreach (int step in candidates)
        {
            if (step / (double)Project.StepMs * pxPerStep >= S(70))
            {
                return step;
            }
        }
        return candidates[^1];
    }

    private static Color TextColorFor(Color c) => c.R * 0.299 + c.G * 0.587 + c.B * 0.114 > 150 ? Color.Black : Color.White;

    // a bar's fill: its colour, darkened toward black as its brightness drops (but never so far
    // that a dim bar disappears)
    private static Color FillFor(ColorBar bar)
    {
        double keep = 0.35 + 0.65 * bar.Brightness / 255.0;
        var c = bar.Rgb;
        return Color.FromArgb((int)(c.R * keep), (int)(c.G * keep), (int)(c.B * keep));
    }

    protected override void OnPaint(PaintEventArgs e)
    {
        var g = e.Graphics;
        int nameW = NameWidth, rulerH = RulerHeight, right = ViewRight, bottom = ViewBottom;
        using var groupBrush = new SolidBrush(Color.FromArgb(224, 230, 242));
        using var currentGroupBrush = new SolidBrush(Color.FromArgb(188, 204, 236));
        using var altBrush = new SolidBrush(Color.FromArgb(246, 247, 250));
        using var beyondBrush = new HatchBrush(HatchStyle.BackwardDiagonal, Color.FromArgb(212, 212, 212), Color.FromArgb(240, 240, 240));
        using var minorPen = new Pen(Color.FromArgb(236, 236, 236));
        using var majorPen = new Pen(Color.FromArgb(196, 196, 196));
        using var rowPen = new Pen(Color.FromArgb(224, 224, 224));
        using var boldFont = new Font(Font, FontStyle.Bold);
        const TextFormatFlags LeftFlags = TextFormatFlags.Left | TextFormatFlags.VerticalCenter | TextFormatFlags.EndEllipsis | TextFormatFlags.NoPrefix;

        g.Clear(BackColor);
        int t0 = Math.Max(0, SnapFloor(XToMs(nameW)));
        int t1 = (int)Math.Ceiling(XToMs(right));
        int gridStep = pxPerStep >= 5 ? Project.StepMs : pxPerStep * 10 >= 6 ? 1000 : pxPerStep * 100 >= 6 ? 10000 : 60000;

        // ---- rows, grid and bars
        g.SetClip(Rectangle.FromLTRB(nameW, rulerH, right, bottom));
        foreach (var row in rows)
        {
            int y = RowY(row);
            if (y + row.Height < rulerH || y > bottom)
            {
                continue;
            }
            var rect = new Rectangle(nameW, y, right - nameW, row.Height);
            if (row.Kind == RowKind.Group)
            {
                g.FillRectangle(row.Pattern == currentPattern ? currentGroupBrush : groupBrush, rect);
                continue;
            }
            if (row.Light % 2 == 1)
            {
                g.FillRectangle(altBrush, rect);
            }
            int lengthX = MsToX(LengthOf(row.Pattern));
            if (lengthX < right)
            {
                g.FillRectangle(beyondBrush, Rectangle.FromLTRB(Math.Max(lengthX, nameW), y, right, y + row.Height));
            }
        }
        for (int t = t0 - t0 % gridStep; t <= t1; t += gridStep)
        {
            int x = MsToX(t);
            g.DrawLine(t % 1000 == 0 ? majorPen : minorPen, x, rulerH, x, bottom);
        }
        using var selectedPen = new Pen(Color.Black, S(2));
        foreach (var row in rows)
        {
            int y = RowY(row);
            if (row.Kind != RowKind.Light || y + row.Height < rulerH || y > bottom)
            {
                continue;
            }
            g.DrawLine(rowPen, nameW, y + row.Height - 1, right, y + row.Height - 1);
            foreach (var bar in LightOf(row).Bars)
            {
                int x1 = MsToX(bar.StartMs), x2 = MsToX(bar.EndMs);
                if (x2 < nameW || x1 > right)
                {
                    continue;
                }
                Color fillColor = FillFor(bar);
                using var fill = new SolidBrush(fillColor);
                using var edgePen = new Pen(ControlPaint.Dark(fillColor));
                var rect = new Rectangle(x1, y + S(3), Math.Max(2, x2 - x1), row.Height - S(6));
                g.FillRectangle(fill, rect);
                g.DrawRectangle(selectedBars.Contains(bar) ? selectedPen : edgePen, rect.X, rect.Y, rect.Width - 1, rect.Height - 1);
                string label = $"{FormatTime(bar.DurationMs)}  {Percent(bar.Brightness)}";
                if (TextRenderer.MeasureText(g, label, Font).Width + S(6) > rect.Width)
                {
                    label = FormatTime(bar.DurationMs);
                }
                if (TextRenderer.MeasureText(g, label, Font).Width + S(6) <= rect.Width)
                {
                    TextRenderer.DrawText(g, label, Font, rect, TextColorFor(fillColor),
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                }
            }
        }
        if (HasColumns)
        {
            using var columnBrush = new SolidBrush(Color.FromArgb(70, 30, 110, 220));
            using var columnPen = new Pen(Color.FromArgb(30, 110, 220), S(1));
            int x1 = MsToX(colLo), x2 = MsToX(colHi);
            foreach (var row in rows.Where(r => r.Pattern == currentPattern))
            {
                int y = RowY(row);
                g.FillRectangle(columnBrush, x1, y, x2 - x1, row.Height);
                g.DrawLine(columnPen, x1, y, x1, y + row.Height);
                g.DrawLine(columnPen, x2, y, x2, y + row.Height);
            }
        }
        if (playheadMs is int playX)
        {
            using var playPen = new Pen(Color.Red, S(2));
            int x = MsToX(playX);
            foreach (var row in rows.Where(r => r.Pattern == currentPattern && r.Kind == RowKind.Light))
            {
                int y = RowY(row);
                g.DrawLine(playPen, x, y, x, y + row.Height);
            }
        }
        g.ResetClip();

        // ---- names (fixed on the left)
        g.SetClip(Rectangle.FromLTRB(0, rulerH, nameW, bottom));
        foreach (var row in rows)
        {
            int y = RowY(row);
            if (y + row.Height < rulerH || y > bottom)
            {
                continue;
            }
            var rect = new Rectangle(0, y, nameW, row.Height);
            if (row.Kind == RowKind.Group)
            {
                g.FillRectangle(row.Pattern == currentPattern ? currentGroupBrush : groupBrush, rect);
                var pattern = project.Patterns[row.Pattern];
                var box = StaticBoxRect(row);
                CheckBoxRenderer.DrawCheckBox(g, box.Location,
                    pattern.Static ? CheckBoxState.CheckedNormal : CheckBoxState.UncheckedNormal);
                var hit = StaticHitRect(row);
                TextRenderer.DrawText(g, StaticLabel, Font,
                    Rectangle.FromLTRB(box.Right + S(3), y, hit.Right, y + row.Height), Color.Black, LeftFlags);
                int textX = hit.Right + S(8);
                TextRenderer.DrawText(g, $"{row.Pattern + 1}. {pattern.Name}  ({(pattern.Static ? "colours at 0.0 s" : FormatTime(pattern.LengthMs))})", boldFont,
                    new Rectangle(textX, y, Math.Max(0, nameW - textX - S(4)), row.Height), Color.Black, LeftFlags);
                continue;
            }
            var light = LightOf(row);
            // while the preview plays, the current pattern's names show what each LED shows
            var lit = playheadMs is int ph && row.Pattern == currentPattern ? light.BarAt(ph) : null;
            if (lit != null)
            {
                using var litBrush = new SolidBrush(lit.Shown);
                g.FillRectangle(litBrush, rect);
            }
            else if (row.Light % 2 == 1)
            {
                g.FillRectangle(altBrush, rect);
            }
            TextRenderer.DrawText(g, $"{row.Light + 1}.  {project.LightNames[row.Light]}", Font,
                new Rectangle(S(8), y, nameW - S(12), row.Height), lit != null ? TextColorFor(lit.Shown) : Color.Black, LeftFlags);
            g.DrawLine(rowPen, 0, y + row.Height - 1, nameW, y + row.Height - 1);
        }
        g.ResetClip();
        g.DrawLine(Pens.Gray, nameW - 1, rulerH, nameW - 1, bottom);

        // ---- time ruler (fixed at the top)
        g.FillRectangle(SystemBrushes.Control, 0, 0, right, rulerH);
        var currentP = project.Patterns[currentPattern];
        TextRenderer.DrawText(g, currentP.Static ? $"{currentP.Name}: static" : $"{currentP.Name}: {FormatTime(currentP.LengthMs)}", Font,
            new Rectangle(S(6), 0, nameW - S(10), rulerH), Color.Black, LeftFlags);
        g.SetClip(Rectangle.FromLTRB(nameW, 0, right, rulerH));
        if (HasColumns)
        {
            using var columnBrush = new SolidBrush(Color.FromArgb(150, 190, 240));
            g.FillRectangle(columnBrush, MsToX(colLo), 0, MsToX(colHi) - MsToX(colLo), rulerH);
        }
        for (int t = t0 - t0 % gridStep; t <= t1; t += gridStep)
        {
            int x = MsToX(t);
            g.DrawLine(Pens.DarkGray, x, rulerH - S(4), x, rulerH);
        }
        int labelStep = LabelStepMs();
        for (int t = t0 - t0 % labelStep; MsToX(t) <= right; t += labelStep)
        {
            int x = MsToX(t);
            g.DrawLine(Pens.Gray, x, rulerH - S(10), x, rulerH);
            TextRenderer.DrawText(g, FormatTime(t), Font, new Point(x + S(2), S(2)), Color.Black, TextFormatFlags.NoPrefix);
        }
        if (playheadMs is int playR)
        {
            using var playPen = new Pen(Color.Red, S(2));
            int x = MsToX(playR);
            g.DrawLine(playPen, x, 0, x, rulerH);
        }
        g.ResetClip();
        g.DrawLine(Pens.Gray, 0, rulerH - 1, right, rulerH - 1);
        g.FillRectangle(SystemBrushes.Control, right, bottom, ClientSize.Width - right, ClientSize.Height - bottom);
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing)
        {
            menu.Dispose();
            autoScroll.Dispose();
        }
        base.Dispose(disposing);
    }
}
