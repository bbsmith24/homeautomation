namespace LightDriverSetup;

// a small "type a name" dialog
internal static class Prompt
{
    public static string? Show(IWin32Window? owner, string title, string label, string value)
    {
        using var form = new Form
        {
            Text = title,
            FormBorderStyle = FormBorderStyle.FixedDialog,
            StartPosition = FormStartPosition.CenterParent,
            MinimizeBox = false,
            MaximizeBox = false,
            ShowInTaskbar = false,
            AutoSize = true,
            AutoSizeMode = AutoSizeMode.GrowAndShrink,
            Padding = new Padding(12),
            Font = new Font("Segoe UI", 9f),
        };
        var layout = new TableLayoutPanel { AutoSize = true, ColumnCount = 1 };
        var text = new Label { Text = label, AutoSize = true, Margin = new Padding(0, 0, 0, 6) };
        var box = new TextBox { Text = value, Width = 340, Margin = new Padding(0) };
        var buttons = new FlowLayoutPanel
        {
            FlowDirection = FlowDirection.RightToLeft,
            AutoSize = true,
            Dock = DockStyle.Fill,
            Margin = new Padding(0, 12, 0, 0),
        };
        var cancel = new Button { Text = "Cancel", DialogResult = DialogResult.Cancel };
        var ok = new Button { Text = "OK", DialogResult = DialogResult.OK };
        buttons.Controls.Add(cancel);
        buttons.Controls.Add(ok);
        layout.Controls.Add(text);
        layout.Controls.Add(box);
        layout.Controls.Add(buttons);
        form.Controls.Add(layout);
        form.AcceptButton = ok;
        form.CancelButton = cancel;
        form.Shown += (_, _) => box.SelectAll();
        return form.ShowDialog(owner) == DialogResult.OK ? box.Text : null;
    }
}
