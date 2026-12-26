namespace StairLightsSetup;

internal static class Program
{
    // StairLightsSetup [patterns.slseq] - opens the patterns file when one is given
    [STAThread]
    private static void Main(string[] args)
    {
        ApplicationConfiguration.Initialize();
        Application.Run(new MainForm(args.Length > 0 ? args[0] : null));
    }
}
