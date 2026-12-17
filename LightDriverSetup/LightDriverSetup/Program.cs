namespace LightDriverSetup;

internal static class Program
{
    // LightDriverSetup [sequence.ldseq] - opens the sequence file when one is given
    [STAThread]
    private static void Main(string[] args)
    {
        ApplicationConfiguration.Initialize();
        Application.Run(new MainForm(args.Length > 0 ? args[0] : null));
    }
}
