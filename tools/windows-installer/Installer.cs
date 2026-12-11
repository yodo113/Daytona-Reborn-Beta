using System;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.Compression;
using System.Linq;
using System.Reflection;
using System.Windows.Forms;

// Daytona Reborn installer. The setup folder is kept until the game is built,
// so a stop (missing tool, refusal, network, restart) resumes later with the
// ROM already chosen. The desktop shortcut is created by setup.ps1 at the end
// of a successful build, whether started from here or from setup.cmd: an
// earlier shortcut is never touched before that.
internal static class Installer
{
    private const string Version = ReleaseVersion.Number;
    private const string Title = "Daytona Reborn " + Version;
    private const string CompleteMarker = "install-complete.txt";
    private const string ResultFile = "setup-result.txt";
    // setup.ps1 exit codes.
    private const int CodeNoWinget = 10, CodeDownload = 11, CodeRestart = 12;
    private static readonly bool French = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "fr";
    private static string T(string fr, string en) { return French ? fr : en; }

    [STAThread]
    private static int Main()
    {
        Application.EnableVisualStyles();
        try
        {
            string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Daytona Reborn", Version);
            string run = FindUnfinished(root);
            if (run != null)
            {
                var answer = MessageBox.Show(
                    T("Une installation de la version " + Version + " n'est pas terminée. La reprendre avec la ROM déjà choisie ?\n\nOui : reprendre.\nNon : recommencer avec une autre ROM.\nAnnuler : ne rien faire.",
                      "A setup of version " + Version + " is not finished. Resume it with the ROM already chosen?\n\nYes: resume.\nNo: start again with another ROM.\nCancel: do nothing."),
                    Title, MessageBoxButtons.YesNoCancel, MessageBoxIcon.Question);
                if (answer == DialogResult.Cancel) return 0;
                if (answer == DialogResult.No) run = null;
            }
            if (run == null)
            {
#if UPDATE_EXISTING
                string rom = PickInstalledRom();
#else
                string rom = PickRom();
#endif
                if (rom == null) return 0;
                run = Prepare(root, rom);
            }
            return Build(run) ? 0 : 1;
        }
        catch (Exception e)
        {
            MessageBox.Show(e.Message, Title, MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }

    private static string PickRom()
    {
        using (var picker = new OpenFileDialog())
        {
            picker.Title = T("Choisissez votre ROM Daytona USA Revision A", "Choose your Daytona USA Revision A ROM");
            picker.Filter = "Daytona USA Revision A (*.zip, *.7z)|*.zip;*.7z";
            if (picker.ShowDialog() != DialogResult.OK) return null;
            var message = T("L'installation va préparer la version " + Version + " du jeu à partir de votre ROM. Elle télécharge les outils manquants et peut prendre plus d'une demi-heure. Continuer ?",
                            "Setup will build version " + Version + " of the game from your ROM. It downloads missing tools and can take over half an hour. Continue?");
            if (MessageBox.Show(message, Title, MessageBoxButtons.OKCancel) != DialogResult.OK) return null;
            return picker.FileName;
        }
    }

    private static readonly string[] UpgradeVersions = { "0.16.4", "0.16.3", "0.16.2", "0.16.1", "0.16", "0.15" };

    private static string InstalledRom(string folder)
    {
        if (String.IsNullOrEmpty(folder)) return null;
        string marker = Path.Combine(folder, CompleteMarker);
        if (!File.Exists(marker)) return null;
        string record = File.ReadAllText(marker).Trim();
        if (!UpgradeVersions.Any(v => record.StartsWith(v + " ", StringComparison.Ordinal))) return null;
        if (!File.Exists(Path.Combine(folder, "build-daytona", "Release", "daytona.exe")) &&
            !File.Exists(Path.Combine(folder, "build-daytona", "daytona.exe"))) return null;
        return new[] {"daytona.zip", "daytona.7z"}.Select(name => Path.Combine(folder, "roms", name))
            .FirstOrDefault(File.Exists);
    }

    private static string PickInstalledRom()
    {
        string oldRoot = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Daytona Reborn");
        var matches = new string[0];
        foreach (string previous in UpgradeVersions)
        {
            string folder = Path.Combine(oldRoot, previous);
            if (!Directory.Exists(folder)) continue;
            matches = Directory.GetDirectories(folder, "setup-*").Select(InstalledRom).Where(path => path != null).ToArray();
            if (matches.Length > 0) { oldRoot = folder; break; }
        }
        string rom = matches.Length == 1 ? matches[0] : null;
        while (rom == null)
        {
            using (var picker = new FolderBrowserDialog())
            {
                picker.Description = T("Choisissez le dossier de votre installation 0.15, 0.16, 0.16.1, 0.16.2, 0.16.3 ou 0.16.4 contenant setup.ps1 et roms.",
                                       "Select your 0.15, 0.16, 0.16.1, 0.16.2, 0.16.3 or 0.16.4 installation folder containing setup.ps1 and roms.");
                picker.ShowNewFolderButton = false;
                if (Directory.Exists(oldRoot)) picker.SelectedPath = oldRoot;
                if (picker.ShowDialog() != DialogResult.OK) return null;
                rom = InstalledRom(picker.SelectedPath);
            }
            if (rom == null && MessageBox.Show(T("Installation précédente complète introuvable. Choisir un autre dossier ?",
                                                  "A complete 0.15, 0.16, 0.16.1, 0.16.2, 0.16.3 or 0.16.4 installation was not found. Choose another folder?"),
                    Title, MessageBoxButtons.YesNo) != DialogResult.Yes) return null;
        }
        string question = T("Mettre à jour cette installation vers la ", "Update this installation to ") + Version +
            "?\n\n" + Path.GetDirectoryName(Path.GetDirectoryName(rom)) + "\n\n" +
            T("Le jeu sera reconstruit avec votre ROM. Votre profil et vos sauvegardes seront réutilisés.",
              "The game will be rebuilt using your ROM. Your existing profile and saves will be reused.");
        return MessageBox.Show(question, Title, MessageBoxButtons.OKCancel) == DialogResult.OK ? rom : null;
    }

    // Most recent setup folder of this version that has its ROM but no finished build.
    private static string FindUnfinished(string root)
    {
        if (!Directory.Exists(root)) return null;
        return Directory.GetDirectories(root, "setup-*")
            .Where(d => File.Exists(Path.Combine(d, "setup.ps1")) && HasRom(d) && !File.Exists(Path.Combine(d, CompleteMarker)))
            .OrderByDescending(d => Directory.GetCreationTimeUtc(d))
            .FirstOrDefault();
    }

    private static bool HasRom(string run)
    {
        string roms = Path.Combine(run, "roms");
        return File.Exists(Path.Combine(roms, "daytona.zip")) || File.Exists(Path.Combine(roms, "daytona.7z"));
    }

    private static string Prepare(string root, string rom)
    {
        Directory.CreateDirectory(root);
        string run = Path.Combine(root, "setup-" + Guid.NewGuid().ToString("N").Substring(0, 12));
        Directory.CreateDirectory(run);
        using (var stream = Assembly.GetExecutingAssembly().GetManifestResourceStream("source.zip"))
        using (var zip = new ZipArchive(stream, ZipArchiveMode.Read))
            zip.ExtractToDirectory(run);
        string romDir = Directory.CreateDirectory(Path.Combine(run, "roms")).FullName;
        File.Copy(rom, Path.Combine(romDir, "daytona" + Path.GetExtension(rom).ToLowerInvariant()));
        return run;
    }

    private static int RunSetup(string run)
    {
        File.Delete(Path.Combine(run, ResultFile));
        var start = new ProcessStartInfo();
        start.FileName = Path.Combine(Environment.SystemDirectory, "WindowsPowerShell", "v1.0", "powershell.exe");
        start.WorkingDirectory = run;
        start.Arguments = "-NoLogo -NoProfile -ExecutionPolicy Bypass -File \"" + Path.Combine(run, "setup.ps1") + "\"";
        start.UseShellExecute = false;
        // The reason of a stop is shown here, so the console does not wait.
        start.EnvironmentVariables["DAYTONA_SETUP_PAUSE"] = "0";
        start.EnvironmentVariables["DAYTONA_VERSION"] = Version;
        using (var process = Process.Start(start))
        {
            process.WaitForExit();
            return process.ExitCode;
        }
    }

    private static string Reason(string run)
    {
        string file = Path.Combine(run, ResultFile);
        return File.Exists(file) ? File.ReadAllText(file).Trim() : "";
    }

    // Runs setup.ps1 until it succeeds, or until the player stops; then the
    // setup folder (with the ROM) is kept for a later resume.
    private static bool Build(string run)
    {
        while (true)
        {
            int code = RunSetup(run);
            if (code == 0 && File.Exists(Path.Combine(run, CompleteMarker)))
            {
                MessageBox.Show(T("Le jeu est prêt. Lancez le raccourci « " + Title + " » sur votre bureau.", "The game is ready. Open the \"" + Title + "\" shortcut on your desktop."), Title);
                return true;
            }
            string log = Path.Combine(run, "setup.log");
            if (code == CodeNoWinget)
            {
                var answer = MessageBox.Show(
                    T("Il manque WinGet (« Programme d'installation d'application », de Microsoft). Il sert à télécharger Git, CMake, Python et les outils C++.\n\nOui : ouvrir sa page officielle dans le Microsoft Store. Installez-le, puis revenez ici.\nNon : arrêter. Votre ROM reste prête ; relancez cet installateur plus tard pour reprendre.\n\nSans Microsoft Store : https://aka.ms/getwinget",
                      "WinGet (Microsoft \"App Installer\") is missing. It downloads Git, CMake, Python and the C++ tools.\n\nYes: open its official Microsoft Store page. Install it, then come back here.\nNo: stop. Your ROM stays ready; run this installer again later to resume.\n\nWithout the Microsoft Store: https://aka.ms/getwinget"),
                    Title, MessageBoxButtons.YesNo, MessageBoxIcon.Warning);
                if (answer != DialogResult.Yes) return Stopped(run);
                OpenOfficialWingetPage();
                if (MessageBox.Show(T("Quand l'installation de WinGet est terminée, cliquez OK : l'installation du jeu reprend et vérifie de nouveau les outils.",
                                      "When App Installer has finished installing, click OK: setup resumes and checks the tools again."),
                                    Title, MessageBoxButtons.OKCancel, MessageBoxIcon.Information) != DialogResult.OK)
                    return Stopped(run);
                continue;
            }
            if (code == CodeRestart)
            {
                MessageBox.Show(T("Windows doit redémarrer pour terminer l'installation d'un outil. Redémarrez, puis relancez cet installateur : il reprendra avec la même ROM.\n\n",
                                  "Windows must restart to finish installing a tool. Restart, then run this installer again: it resumes with the same ROM.\n\n") + Reason(run),
                                Title, MessageBoxButtons.OK, MessageBoxIcon.Information);
                return false;
            }
            string what = code == CodeDownload
                ? T("Le téléchargement ou l'installation d'un outil a échoué. Vérifiez la connexion Internet.", "A tool could not be downloaded or installed. Check the Internet connection.")
                : T("La préparation s'est arrêtée (code " + code + ").", "Setup stopped (exit " + code + ").");
            if (MessageBox.Show(what + "\n\n" + Reason(run) + "\n\n" + T("Détail : ", "Details: ") + log + "\n\n" + T("Réessayer maintenant ?", "Try again now?"),
                                Title, MessageBoxButtons.RetryCancel, MessageBoxIcon.Error) != DialogResult.Retry)
                return Stopped(run);
        }
    }

    private static void OpenOfficialWingetPage()
    {
        try { Process.Start("ms-windows-store://pdp/?ProductId=9NBLGGH4NNS1"); }
        catch (Exception) { Process.Start("https://aka.ms/getwinget"); }
    }

    private static bool Stopped(string run)
    {
        MessageBox.Show(T("Installation interrompue. Le jeu déjà installé, son raccourci, vos réglages et vos parties ne sont pas modifiés. Relancez cet installateur pour reprendre avec la même ROM.\n\nDossier : ",
                          "Setup stopped. The game already installed, its shortcut, your settings and saves are unchanged. Run this installer again to resume with the same ROM.\n\nFolder: ") + run,
                        Title, MessageBoxButtons.OK, MessageBoxIcon.Information);
        return false;
    }
}
