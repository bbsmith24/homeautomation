using System.ComponentModel;
using System.Drawing.Drawing2D;

namespace LightDriverSetup;

// The sequence editor: one row per light, grouped under its controller, time across in 100 ms
// steps. Drag along an empty part of a row to add an on-time, drag a bar to move it (up or down
// onto another light too, on any controller), drag either end to change its length. Drag a name up
// or down to reorder the rows of its controller - each light keeps its port. With a bar selected,
// typing a number sets how long it's on, in seconds. Ctrl+click selects several bars. Double-click a
// name to rename it; right-click for more. The checkbox in front of each name puts that light in the
// default pattern - what the controller shows whenever the pattern isn't playing.
internal sealed class TimelineControl : Control
{
    // sizes at 96 dpi
    private const int NameWidthBase = 190;
    private const int RulerHeightBase = 30;
    private const int RowHeightBase = 24;
    private const int GroupHeightBase = 26;
    private const int EdgeGripBase = 5;
    private const double MinPxPerStep = 0.5;
    private const double MaxPxPerStep = 80;

    // one colour per port
    private static readonly Color[] Palette =
    {
        Color.FromArgb(0xE6, 0x19, 0x4B), Color.FromArgb(0x3C, 0xB4, 0x4B), Color.FromArgb(0x43, 0x63, 0xD8), Color.FromArgb(0xF5, 0x82, 0x31),
        Color.FromArgb(0x91, 0x1E, 0xB4), Color.FromArgb(0x42, 0xD4, 0xF4), Color.FromArgb(0xF0, 0x32, 0xE6), Color.FromArgb(0xBF, 0xEF, 0x45),
        Color.FromArgb(0xFA, 0xBE, 0xD4), Color.FromArgb(0x46, 0x99, 0x90), Color.FromArgb(0xDC, 0xBE, 0xFF), Color.FromArgb(0x9A, 0x63, 0x24),
        Color.FromArgb(0xFF, 0xE1, 0x19), Color.FromArgb(0x80, 0x00, 0x00), Color.FromArgb(0xAA, 0xFF, 0xC3), Color.FromArgb(0x00, 0x00, 0x75),
    };

    private enum RowKind { Group, Light }

    private sealed record Row(RowKind Kind, int Controller, int Light, int Top, int Height);

    private enum DragMode { None, Create, Move, ResizeStart, ResizeEnd, Reorder }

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
    private int currentController;
    private int? playheadMs;

    private DragMode drag = DragMode.None;
    private Light? dragLight;
    private int dragController;
    private Bar? dragBar;
    private int dragAnchorMs, dragLo, dragHi, dragDurMs;
    private double dragGrabMs;
    private string? dragBefore;

    private Light? selectedLight;
    private Bar? selectedBar;
    // every selected bar (Ctrl+click adds or removes one) - selectedBar is the last one clicked
    private readonly List<Bar> selectedBars = new();

    // open over the selected bar while its on-time is typed
    private readonly TimeBox timeBox = new() { Visible = false };
    private Bar? timedBar;
    private string timeBefore = "";

    // a change was made - the argument is the project as JSON from before it (for undo)
    public event Action<string>? Committed;
    public event Action<string>? HoverText;
    public event Action? CurrentControllerChanged;
    public event Action<int>? RenameControllerRequested;
    public event Action<int>? RemoveControllerRequested;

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
            CurrentControllerChanged?.Invoke();
        }
    }

    [Browsable(false), DesignerSerializationVisibility(DesignerSerializationVisibility.Hidden)]
    public int CurrentController
    {
        get => currentController;
        set
        {
            int index = Math.Clamp(value, 0, Math.Max(0, project.Controllers.Count - 1));
            if (index == currentController)
            {
                return;
            }
            currentController = index;
            Invalidate();
            CurrentControllerChanged?.Invoke();
        }
    }

    // red line across the rows while the preview plays; null hides it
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

    // call after the main form changes the project (controllers, length)
    public void RefreshAll()
    {
        ClearStaleSelection();
        currentController = Math.Clamp(currentController, 0, Math.Max(0, project.Controllers.Count - 1));
        RebuildRows();
    }

    // make a controller current and scroll its rows into view
    public void ShowController(int index)
    {
        CurrentController = index;
        var row = rows.FirstOrDefault(r => r.Kind == RowKind.Group && r.Controller == currentController);
        if (row != null)
        {
            SetScrollY(row.Top);
        }
    }

    public void Zoom(double factor) => ZoomAt(factor, NameWidth + (ViewRight - NameWidth) / 2);

    public void ZoomToFit()
    {
        double steps = project.LengthMs / (double)Project.StepMs;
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

    // ------------------------------------------------------------------ layout

    private int S(int value) => (int)Math.Round(value * DeviceDpi / 96.0);
    private int NameWidth => S(NameWidthBase);
    // the default-pattern checkbox column, at the left of the names
    private int CheckAreaRight => S(20);

    private Rectangle CheckBoxRect(int rowY, int rowHeight)
    {
        int size = S(13);
        return new Rectangle(S(4), rowY + (rowHeight - size) / 2, size, size);
    }
    private int RulerHeight => S(RulerHeightBase);
    private int ViewRight => ClientSize.Width - vScroll.Width;
    private int ViewBottom => ClientSize.Height - hScroll.Height;
    private int ScrollX => hScroll.Value;
    private int ScrollY => vScroll.Value;

    private void RebuildRows()
    {
        rows.Clear();
        int y = 0;
        for (int c = 0; c < project.Controllers.Count; c++)
        {
            rows.Add(new Row(RowKind.Group, c, -1, y, S(GroupHeightBase)));
            y += S(GroupHeightBase);
            for (int l = 0; l < project.Controllers[c].Lights.Count; l++)
            {
                rows.Add(new Row(RowKind.Light, c, l, y, S(RowHeightBase)));
                y += S(RowHeightBase);
            }
        }
        contentHeight = y;
        UpdateScrollbars();
        Invalidate();
    }

    private void UpdateScrollbars()
    {
        int contentWidth = (int)Math.Ceiling(project.LengthMs / (double)Project.StepMs * pxPerStep) + S(60);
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

    private Light LightOf(Row row) => project.Controllers[row.Controller].Lights[row.Light];

    // the bar under x and which part of it: an end (resize) or the middle (move)
    private (Bar? bar, DragMode mode) HitBar(Light light, int x)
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

    // how far a bar can go without running into its neighbours
    private (int lo, int hi) Limits(Light light, Bar bar)
    {
        int lo = 0, hi = project.LengthMs;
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
    private (int lo, int hi)? FreeSpace(Light light, int ms)
    {
        if (ms < 0 || ms >= project.LengthMs)
        {
            return null;
        }
        int lo = 0, hi = project.LengthMs;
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
    private (int lo, int hi, int start)? FitBar(Light light, Bar bar, int wantStart, int durMs)
    {
        (int lo, int hi, int start)? best = null;
        int bestDistance = int.MaxValue;
        int lo = 0;
        var others = light.Bars.Where(b => !ReferenceEquals(b, bar)).OrderBy(b => b.StartMs).ToList();
        for (int idx = 0; idx <= others.Count; idx++)
        {
            int hi = idx < others.Count ? others[idx].StartMs : project.LengthMs;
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

    // ------------------------------------------------------------------ editing

    private void Change(Action edit)
    {
        string before = project.ToJson();
        edit();
        ClearStaleSelection();
        Invalidate();
        CommitIfChanged(before);
    }

    private void CommitIfChanged(string? before)
    {
        if (before != null && before != project.ToJson())
        {
            Committed?.Invoke(before);
        }
    }

    // the light a bar is on, or null if it's gone from the project
    private Light? LightWith(Bar bar) => project.Controllers.SelectMany(g => g.Lights).FirstOrDefault(l => l.Bars.Contains(bar));

    private void ClearStaleSelection()
    {
        selectedBars.RemoveAll(b => LightWith(b) == null);
        if (selectedBar == null)
        {
            return;
        }
        if (selectedLight == null || !selectedLight.Bars.Contains(selectedBar) ||
            !project.Controllers.Any(c => c.Lights.Contains(selectedLight)))
        {
            var last = selectedBars.LastOrDefault();
            SetMainSelection(last == null ? null : LightWith(last), last);
        }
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
    private Bar? CloseTimeBox()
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
    // its end moves, but not into the light's next on-time or past the end of the sequence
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
            ? $"Only {FormatTime(bars[0].DurationMs)} fits before the light's next on-time or the end of the sequence - set to that."
            : BarText(bars[0]));

        int RoomFor(Bar b) => Limits(LightWith(b)!, b).hi - b.StartMs;
    }

    private void Select(Light? light, Bar? bar)
    {
        selectedBars.Clear();
        if (bar != null)
        {
            selectedBars.Add(bar);
        }
        SetMainSelection(light, bar);
    }

    // Ctrl+click: add the bar to the selection, or take it out
    private void ToggleSelected(Light light, Bar bar)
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

    private void SetMainSelection(Light? light, Bar? bar)
    {
        if (!ReferenceEquals(bar, selectedBar))
        {
            CloseTimeBox();
        }
        selectedLight = light;
        selectedBar = bar;
        Invalidate();
    }

    private void DeleteBars(List<Bar> bars) => Change(() => bars.ForEach(bar => LightWith(bar)?.Bars.Remove(bar)));

    // what a right-clicked bar's menu acts on: the whole selection if the bar is in it, else just the bar
    private List<Bar> MenuBars(Bar bar) => selectedBars.Contains(bar) ? selectedBars.ToList() : new List<Bar> { bar };

    private void RenameLight(Row row)
    {
        var light = LightOf(row);
        string? name = Prompt.Show(FindForm(), "Rename light",
            $"Name for port {light.Port} of {project.Controllers[row.Controller].Name}:", light.Name);
        if (!string.IsNullOrWhiteSpace(name))
        {
            Change(() => light.Name = name.Trim());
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
            CommitIfChanged(dragBefore);
        }
        dragBefore = null;
        dragLight = null;
        dragBar = null;
        Invalidate();
    }

    private static string BarText(Bar bar) =>
        $"on {FormatTime(bar.StartMs)} to {FormatTime(bar.EndMs)} ({FormatTime(bar.DurationMs)})";

    protected override void OnMouseDown(MouseEventArgs e)
    {
        base.OnMouseDown(e);
        Focus();
        var row = RowAt(e.Y);
        if (row == null || e.X >= ViewRight)
        {
            return;
        }
        CurrentController = row.Controller;
        if (e.Button == MouseButtons.Left && row.Kind == RowKind.Light && e.X < CheckAreaRight)
        {
            var toggled = LightOf(row);
            Change(() => toggled.Default = !toggled.Default);
            return;
        }
        if (e.Button == MouseButtons.Left && row.Kind == RowKind.Light && e.X < NameWidth)
        {
            // drag the name to reorder (a click or double-click without moving changes nothing)
            drag = DragMode.Reorder;
            dragLight = LightOf(row);
            dragController = row.Controller;
            dragBar = null;
            dragBefore = project.ToJson();
            dragMouse = e.Location;
            Capture = true;
            autoScroll.Start();
            Invalidate();
            return;
        }
        if (e.Button != MouseButtons.Left || row.Kind != RowKind.Light || e.X < NameWidth)
        {
            return;
        }
        var light = LightOf(row);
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
            (dragLo, dragHi) = Limits(light, bar);
            dragGrabMs = XToMs(e.X) - bar.StartMs;
            dragDurMs = bar.DurationMs;
        }
        else
        {
            int ms = SnapFloor(XToMs(e.X));
            var space = FreeSpace(light, ms);
            if (space == null)
            {
                Select(null, null);
                return;
            }
            var (lo, hi) = space.Value;
            int start = Math.Max(lo, Math.Min(ms, hi - Project.StepMs));
            bar = new Bar { StartMs = start, EndMs = Math.Min(start + Project.StepMs, hi) };
            light.Bars.Add(bar);
            light.SortBars();
            (dragLo, dragHi) = (lo, hi);
            dragAnchorMs = start;
            mode = DragMode.Create;
        }
        drag = mode;
        dragLight = light;
        dragController = row.Controller;
        dragBar = bar;
        dragBefore = before;
        Select(light, bar);
        dragMouse = e.Location;
        Capture = true;
        autoScroll.Start();
        HoverText?.Invoke($"{project.Controllers[row.Controller].Name} / {light.Name}   {BarText(bar)}");
        Invalidate();
    }

    protected override void OnMouseMove(MouseEventArgs e)
    {
        base.OnMouseMove(e);
        if (drag != DragMode.None && (MouseButtons & MouseButtons.Left) == 0)
        {
            EndDrag(commit: true);   // the button came up somewhere we didn't see
        }
        if (drag != DragMode.None && (dragBar != null || drag == DragMode.Reorder))
        {
            dragMouse = e.Location;
            DragTo(e.X, e.Y);
            return;
        }
        Hover(e.Location);
    }

    private void DragTo(int x, int y)
    {
        if (drag == DragMode.Reorder)
        {
            ReorderTo(y);
            return;
        }
        var bar = dragBar!;
        double ms = XToMs(x);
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
        HoverText?.Invoke($"{project.Controllers[dragController].Name} / {dragLight?.Name}   {BarText(bar)}");
        Invalidate();
    }

    // while moving a bar: if the mouse is over another light and the bar fits there, take it
    // across, landing as close to wantStart as the target light's other on-times allow
    private void MoveToRowAt(int y, Bar bar, int wantStart)
    {
        // above or below the rows (while auto-scrolling) counts as the edge row
        var row = RowAt(Math.Clamp(y, RulerHeight, ViewBottom - 1));
        if (row == null || row.Kind != RowKind.Light)
        {
            return;
        }
        var target = LightOf(row);
        if (ReferenceEquals(target, dragLight) || FitBar(target, bar, wantStart, dragDurMs) is not { } fit)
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
        dragController = row.Controller;
        selectedLight = target;
        CurrentController = row.Controller;
    }

    // while dragging a name: move its light to the row under the mouse. Rows stay within the
    // light's own controller (above it = first, below it = last) and the light keeps its port
    private void ReorderTo(int y)
    {
        var row = RowAt(Math.Clamp(y, RulerHeight, ViewBottom - 1));
        if (row == null || dragLight == null)
        {
            return;
        }
        var lights = project.Controllers[dragController].Lights;
        int target = row.Controller < dragController ? 0
                   : row.Controller > dragController ? lights.Count - 1
                   : row.Kind == RowKind.Group ? 0
                   : row.Light;
        int from = lights.IndexOf(dragLight);
        if (from >= 0 && target != from)
        {
            lights.RemoveAt(from);
            lights.Insert(target, dragLight);
            RebuildRows();
        }
        HoverText?.Invoke($"{project.Controllers[dragController].Name} / {dragLight.Name} (port {dragLight.Port})   row {target + 1}");
    }

    // while dragging with the mouse held past an edge, scroll that way - faster the further past
    // it is - and keep the dragged bar under the mouse
    private void AutoScrollTick()
    {
        if (drag == DragMode.None || (dragBar == null && drag != DragMode.Reorder))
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
        if (drag == DragMode.Reorder)
        {
            // rows only - no sideways scroll
        }
        else if (dragMouse.X < NameWidth + margin)
        {
            dx = dragMouse.X - (NameWidth + margin);
        }
        else if (dragMouse.X > ViewRight - margin)
        {
            dx = dragMouse.X - (ViewRight - margin);
        }
        // only a bar move or a name drag can change rows, so only they scroll up and down
        if (drag == DragMode.Move || drag == DragMode.Reorder)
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
                    _ => ms < project.LengthMs ? Cursors.Cross : Cursors.Default,
                };
                text = $"{project.Controllers[row.Controller].Name} / {light.Name}   {FormatTime(ms)}" +
                       (bar != null ? $"   {BarText(bar)}" : "");
            }
        }
        else if (row != null && row.Kind == RowKind.Light && p.X < CheckAreaRight)
        {
            cursor = Cursors.Hand;
            text = $"{LightOf(row).Name}: " + (LightOf(row).Default ? "on" : "off") +
                   " in the default pattern (shown whenever the pattern isn't playing) - click to change";
        }
        else if (row != null && row.Kind == RowKind.Light && p.X < NameWidth)
        {
            cursor = Cursors.SizeNS;
            text = $"Port {LightOf(row).Port} - drag up or down to reorder (the port stays the same), double-click to rename";
        }
        else if (row != null && row.Kind == RowKind.Group)
        {
            text = "Double-click to rename the controller";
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
            RenameControllerRequested?.Invoke(row.Controller);
        }
        else if (e.X >= CheckAreaRight && e.X < NameWidth)
        {
            // the second press started a name drag - end it first (nothing has moved)
            EndDrag(commit: true);
            RenameLight(row);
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
        var row = RowAt(p.Y);
        if (row == null || p.X >= ViewRight)
        {
            return;
        }
        menu.Items.Clear();
        if (row.Kind == RowKind.Group)
        {
            menu.Items.Add("Rename controller…", null, (_, _) => RenameControllerRequested?.Invoke(row.Controller));
            menu.Items.Add("Remove controller", null, (_, _) => RemoveControllerRequested?.Invoke(row.Controller));
        }
        else
        {
            var light = LightOf(row);
            if (p.X >= NameWidth)
            {
                var (bar, _) = HitBar(light, p.X);
                if (bar != null)
                {
                    var bars = MenuBars(bar);
                    menu.Items.Add(bars.Count > 1 ? $"Delete these {bars.Count} on-times" : "Delete this on-time", null, (_, _) => DeleteBars(bars));
                    menu.Items.Add(new ToolStripSeparator());
                }
            }
            menu.Items.Add("Rename light…", null, (_, _) => RenameLight(row));
            menu.Items.Add("On for the whole sequence", null, (_, _) => Change(() =>
            {
                light.Bars.Clear();
                light.Bars.Add(new Bar { StartMs = 0, EndMs = project.LengthMs });
            }));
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
        int lengthX = MsToX(project.LengthMs);
        int t0 = Math.Max(0, SnapFloor(XToMs(nameW)));
        int t1 = Math.Min(project.LengthMs, (int)Math.Ceiling(XToMs(right)));
        int gridStep = pxPerStep >= 5 ? Project.StepMs : pxPerStep * 10 >= 6 ? 1000 : 10000;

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
                g.FillRectangle(row.Controller == currentController ? currentGroupBrush : groupBrush, rect);
            }
            else if (row.Light % 2 == 1)
            {
                g.FillRectangle(altBrush, rect);
            }
        }
        if (lengthX < right)
        {
            g.FillRectangle(beyondBrush, Rectangle.FromLTRB(Math.Max(lengthX, nameW), rulerH, right, bottom));
        }
        for (int t = t0 - t0 % gridStep; t <= t1; t += gridStep)
        {
            int x = MsToX(t);
            g.DrawLine(t % 1000 == 0 ? majorPen : minorPen, x, rulerH, x, bottom);
        }
        foreach (var row in rows)
        {
            int y = RowY(row);
            if (row.Kind != RowKind.Light || y + row.Height < rulerH || y > bottom)
            {
                continue;
            }
            g.DrawLine(rowPen, nameW, y + row.Height - 1, right, y + row.Height - 1);
            Color color = Palette[(LightOf(row).Port - 1) % Palette.Length];
            using var fill = new SolidBrush(color);
            using var edgePen = new Pen(ControlPaint.Dark(color));
            using var selectedPen = new Pen(Color.Black, S(2));
            foreach (var bar in LightOf(row).Bars)
            {
                int x1 = MsToX(bar.StartMs), x2 = MsToX(bar.EndMs);
                if (x2 < nameW || x1 > right)
                {
                    continue;
                }
                var rect = new Rectangle(x1, y + S(3), Math.Max(2, x2 - x1), row.Height - S(6));
                g.FillRectangle(fill, rect);
                g.DrawRectangle(selectedBars.Contains(bar) ? selectedPen : edgePen, rect.X, rect.Y, rect.Width - 1, rect.Height - 1);
                string label = FormatTime(bar.DurationMs);
                if (TextRenderer.MeasureText(g, label, Font).Width + S(6) <= rect.Width)
                {
                    TextRenderer.DrawText(g, label, Font, rect, TextColorFor(color),
                        TextFormatFlags.HorizontalCenter | TextFormatFlags.VerticalCenter | TextFormatFlags.NoPadding);
                }
            }
        }
        if (playheadMs is int playX)
        {
            using var playPen = new Pen(Color.Red, S(2));
            int x = MsToX(playX);
            g.DrawLine(playPen, x, rulerH, x, bottom);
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
                g.FillRectangle(row.Controller == currentController ? currentGroupBrush : groupBrush, rect);
                TextRenderer.DrawText(g, project.Controllers[row.Controller].Name, boldFont,
                    new Rectangle(S(6), y, nameW - S(10), row.Height), Color.Black, LeftFlags);
            }
            else
            {
                var light = LightOf(row);
                Color color = Palette[(light.Port - 1) % Palette.Length];
                bool lit = playheadMs is int ph && light.IsOnAt(ph);
                using var fill = new SolidBrush(color);
                if (lit)
                {
                    g.FillRectangle(fill, rect);
                }
                else if (row.Light % 2 == 1)
                {
                    g.FillRectangle(altBrush, rect);
                }
                ControlPaint.DrawCheckBox(g, CheckBoxRect(y, row.Height),
                    ButtonState.Flat | (light.Default ? ButtonState.Checked : ButtonState.Normal));
                g.FillRectangle(fill, S(24), y + S(6), S(10), row.Height - S(12));
                g.DrawRectangle(lit ? Pens.Black : Pens.Gray, S(24), y + S(6), S(10), row.Height - S(12));
                TextRenderer.DrawText(g, $"{light.Port}.  {light.Name}", Font,
                    new Rectangle(S(40), y, nameW - S(44), row.Height), lit ? TextColorFor(color) : Color.Black, LeftFlags);
                g.DrawLine(rowPen, 0, y + row.Height - 1, nameW, y + row.Height - 1);
                if (drag == DragMode.Reorder && ReferenceEquals(light, dragLight))
                {
                    using var dragPen = new Pen(Color.Black, S(2));
                    g.DrawRectangle(dragPen, S(1), y + S(1), nameW - S(3), row.Height - S(3));
                }
            }
        }
        g.ResetClip();
        g.DrawLine(Pens.Gray, nameW - 1, rulerH, nameW - 1, bottom);

        // ---- time ruler (fixed at the top)
        g.FillRectangle(SystemBrushes.Control, 0, 0, right, rulerH);
        TextRenderer.DrawText(g, $"Sequence {FormatTime(project.LengthMs)}", Font,
            new Rectangle(S(6), 0, nameW - S(10), rulerH), Color.Black, LeftFlags);
        g.SetClip(Rectangle.FromLTRB(nameW, 0, right, rulerH));
        for (int t = t0 - t0 % gridStep; t <= t1; t += gridStep)
        {
            int x = MsToX(t);
            g.DrawLine(Pens.DarkGray, x, rulerH - S(4), x, rulerH);
        }
        int labelStep = LabelStepMs();
        for (int t = t0 - t0 % labelStep; t <= project.LengthMs && MsToX(t) <= right; t += labelStep)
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
