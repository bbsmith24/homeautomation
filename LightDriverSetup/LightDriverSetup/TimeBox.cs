using System.Globalization;
using System.Text.RegularExpressions;

namespace LightDriverSetup;

// The small box over a selected bar for typing its on-time in seconds. It only takes digits and
// one decimal point with one digit after it (the 0.1 s grid); Left/Right, Home/End, Backspace and
// Delete edit as usual. Enter or leaving the box is done, Esc cancels.
internal sealed class TimeBox : TextBox
{
    // up to 3600 s (an hour, the longest sequence)
    private static readonly Regex Legal = new(@"^[0-9]{0,4}(\.[0-9]?)?$", RegexOptions.CultureInvariant);

    public event Action? Done;
    public event Action? Cancelled;

    public TimeBox()
    {
        BorderStyle = BorderStyle.FixedSingle;
        TextAlign = HorizontalAlignment.Right;
        ShortcutsEnabled = false;   // no paste, so nothing gets past the key check
    }

    // a key that can start or continue a time; a comma counts as the decimal point
    public static bool IsTimeKey(char c) => c is (>= '0' and <= '9') or '.' or ',';

    public static string TextFor(int ms) => (ms / 1000.0).ToString("0.0##", CultureInfo.InvariantCulture);

    // the typed time in ms, or null if there's no number
    public int? Milliseconds =>
        decimal.TryParse(Text, NumberStyles.AllowDecimalPoint, CultureInfo.InvariantCulture, out decimal seconds)
            ? (int)(seconds * 1000)
            : null;

    protected override void OnKeyPress(KeyPressEventArgs e)
    {
        base.OnKeyPress(e);
        if (char.IsControl(e.KeyChar))
        {
            return;
        }
        if (e.KeyChar == ',')
        {
            e.KeyChar = '.';
        }
        string next = Text.Remove(SelectionStart, SelectionLength).Insert(SelectionStart, e.KeyChar.ToString());
        e.Handled = !Legal.IsMatch(next);
    }

    protected override bool ProcessCmdKey(ref Message msg, Keys keyData)
    {
        switch (keyData)
        {
            case Keys.Enter:
                Done?.Invoke();
                return true;
            case Keys.Escape:
                Cancelled?.Invoke();
                return true;
        }
        return base.ProcessCmdKey(ref msg, keyData);
    }
}
