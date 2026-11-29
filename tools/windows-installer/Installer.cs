using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Reflection;
using System.Threading;
using System.Windows.Forms;

internal static class Installer
{
    private static readonly bool French = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "fr";
    private static string T(string fr, string en) { return French ? fr : en; }

    [STAThread]
    private static int Main()
    {
        Application.EnableVisualStyles();
        try
        {
            using (var picker = new OpenFileDialog())
            {
                picker.Title = T("Choisissez votre ROM Daytona USA Revision A", "Choose your Daytona USA Revision A ROM");
                picker.Filter = "Daytona USA Revision A (*.zip, *.7z)|*.zip;*.7z";
                if (picker.ShowDialog() != DialogResult.OK) return 0;
                string rom = picker.FileName;
                var message = T("L'installation va préparer le jeu à partir de votre ROM. Elle télécharge les outils manquants et peut prendre plus d'une demi-heure. Continuer ?",
                                "Setup will build the game from your ROM. It downloads missing tools and can take over half an hour. Continue?");
                if (MessageBox.Show(message, "Daytona Reborn", MessageBoxButtons.OKCancel) != DialogResult.OK) return 0;
                Install(rom);
            }
            return 0;
        }
        catch (Exception e)
        {
            MessageBox.Show(e.Message, "Daytona Reborn", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }

    private static void Install(string rom)
    {
        string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Daytona Reborn", "0.13");
        Directory.CreateDirectory(root);
        string run = Path.Combine(root, "setup-" + Guid.NewGuid().ToString("N").Substring(0, 12));
        Directory.CreateDirectory(run);
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("source.zip"))
        using (var zip = new ZipArchive(stream, ZipArchiveMode.Read))
            zip.ExtractToDirectory(run);

        string romDir = Directory.CreateDirectory(Path.Combine(run, "roms")).FullName;
        string ownRom = Path.Combine(romDir, "daytona" + Path.GetExtension(rom).ToLowerInvariant());
        File.Copy(rom, ownRom);
        var start = new ProcessStartInfo();
        start.FileName = Path.Combine(Environment.SystemDirectory, "WindowsPowerShell", "v1.0", "powershell.exe");
        start.WorkingDirectory = run;
        start.Arguments = "-NoLogo -NoProfile -ExecutionPolicy Bypass -File \"" + Path.Combine(run, "setup.ps1") + "\"";
        start.UseShellExecute = false;
        // setup.ps1 waits for Enter after a failure, so its message stays readable.
        start.EnvironmentVariables["DAYTONA_SETUP_PAUSE"] = "1";
        using (var process = Process.Start(start))
        {
            process.WaitForExit();
            if (process.ExitCode != 0)
                throw new InvalidOperationException(T("La préparation a échoué. Le détail est dans setup.log. Pour reprendre, double-cliquez sur setup.cmd dans ce dossier :\n", "Setup failed. Details are in setup.log. To retry, double-click setup.cmd in this folder:\n") + run);
        }
        string exe = Path.Combine(run, "build-daytona", "Release", "daytona.exe");
        if (!File.Exists(exe)) exe = Path.Combine(run, "build-daytona", "daytona.exe");
        if (!File.Exists(exe)) throw new FileNotFoundException(T("Jeu introuvable après la compilation.", "Game missing after build."), exe);
        string desktop = Environment.GetFolderPath(Environment.SpecialFolder.DesktopDirectory);
        dynamic shell = Activator.CreateInstance(Type.GetTypeFromProgID("WScript.Shell", true));
        string shortcutPath = Path.Combine(desktop, "Daytona Reborn 0.13.lnk");
        dynamic shortcut = shell.CreateShortcut(shortcutPath);
        shortcut.TargetPath = exe;
        shortcut.Arguments = "--rom \"" + ownRom + "\"";
        shortcut.WorkingDirectory = run;
        shortcut.Save();
        MessageBox.Show(T("Le jeu est prêt. Lancez le raccourci sur votre bureau.\n", "The game is ready. Open the shortcut on your desktop.\n") + shortcutPath, "Daytona Reborn");
    }
}
