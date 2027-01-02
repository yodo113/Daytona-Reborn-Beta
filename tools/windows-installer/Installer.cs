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
    private const int CodeNoWinget = 10, CodeDownload = 11, CodeRestart = 12, CodeDisc = 13, CodeClosed = -100;
    private const string DiscChoice = "dreamcast-source.txt";
    private const string PreviousInstall = "previous-install.txt";
    private const string MusicFolder = "musiques-locales";
    private static readonly bool French = CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "fr";
    private static string T(string fr, string en) { return French ? fr : en; }
    private static string T(string fr, string en, string de)
    {
        return CultureInfo.CurrentUICulture.TwoLetterISOLanguageName == "de" ? de : T(fr, en);
    }

    [STAThread]
    private static int Main()
    {
        SetupWindow.UseScreenDpi();
        Application.EnableVisualStyles();
        try
        {
            string root = Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData), "Daytona Reborn", Version);
            string run = FindUnfinished(root);
            if (run != null)
            {
                var answer = MessageBox.Show(
                    NeedsRefresh(run)
                    ? T("Cette installation inachevée précède le correctif Windows. Reprendre avec la ROM déjà choisie dans un nouveau dossier ? Les anciens fichiers seront conservés.\n\nOui : reprendre.\nNon : choisir une autre ROM.\nAnnuler : quitter.",
                        "This unfinished install predates the Windows fix. Use the same ROM in a new folder? The previous files will be kept.\n\nYes: resume.\nNo: choose another ROM.\nCancel: exit.")
                    : T("Une installation de la version " + Version + " n'est pas terminée. La reprendre avec la ROM déjà choisie ?\n\nOui : reprendre.\nNon : recommencer avec une autre ROM.\nAnnuler : ne rien faire.",
                      "A setup of version " + Version + " is not finished. Resume it with the ROM already chosen?\n\nYes: resume.\nNo: start again with another ROM.\nCancel: do nothing."),
                    Title, MessageBoxButtons.YesNoCancel, MessageBoxIcon.Question);
                if (answer == DialogResult.Cancel) return 0;
                run = answer == DialogResult.No ? null : Resume(root, run);
            }
            if (run == null)
            {
#if UPDATE_EXISTING
                string rom = PickInstalledRom();
#else
                string rom = PickRom();
#endif
                if (rom == null) return 0;
                string disc = null;
#if UPDATE_EXISTING
                string previous = Path.GetDirectoryName(Path.GetDirectoryName(rom));
                disc = InstalledDisc(previous);
#endif
                if (disc == null && !PickDisc(out disc)) return 0;
                run = Prepare(root, rom);
                SaveDiscChoice(run, disc);
#if UPDATE_EXISTING
                File.WriteAllText(Path.Combine(run, "roms", PreviousInstall), previous);
#endif
            }
            else if (!File.Exists(Path.Combine(run, "roms", DiscChoice)) &&
                     !File.Exists(Path.Combine(run, "roms", "arcade-only.txt")))
            {
                string disc;
                if (!PickDisc(out disc)) return 0;
                SaveDiscChoice(run, disc);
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
        if (MessageBox.Show(T("Daytona USA arcade \u00b7 R\u00e9vision A (1994)\n\nUtilisez votre propre archive daytona.zip ou daytona.7z. La version Deluxe (daytona93) est diff\u00e9rente.\n\nLe disque Dreamcast, facultatif, sera propos\u00e9 ensuite.",
                              "Daytona USA arcade \u00b7 Revision A (1994)\n\nSelect your own daytona.zip or daytona.7z archive. The Deluxe set (daytona93) is different.\n\nThe optional Dreamcast disc comes next."),
                            Title, MessageBoxButtons.OKCancel, MessageBoxIcon.Information) != DialogResult.OK) return null;
        while (true)
        using (var picker = new OpenFileDialog())
        {
            picker.Title = T("Daytona USA arcade 1994 · Révision A · daytona.zip ou daytona.7z", "Daytona USA arcade 1994 · Revision A · daytona.zip or daytona.7z");
            picker.Filter = "Daytona USA 1994 Rev A (*.zip, *.7z)|*.zip;*.7z";
            if (picker.ShowDialog() != DialogResult.OK) return null;
            if (String.Equals(Path.GetFileNameWithoutExtension(picker.FileName), "daytona93", StringComparison.OrdinalIgnoreCase)) {
                MessageBox.Show(T("Daytona 93 est la version Deluxe de 1993. Choisissez la Révision A de 1994 (daytona.zip ou daytona.7z). Renommer le fichier ne suffit pas.",
                                  "Daytona 93 is the 1993 Deluxe set. Select the 1994 Revision A set (daytona.zip or daytona.7z). Renaming it will not work."),
                                Title, MessageBoxButtons.OK, MessageBoxIcon.Information);
                continue;
            }
            var message = T("L'installation va préparer la version " + Version + " du jeu à partir de votre ROM. Elle télécharge les outils manquants et peut prendre plus d'une demi-heure. Continuer ?",
                            "Setup will build version " + Version + " of the game from your ROM. It downloads missing tools and can take over half an hour. Continue?");
            if (MessageBox.Show(message, Title, MessageBoxButtons.OKCancel) != DialogResult.OK) return null;
            return picker.FileName;
        }
    }

    private static bool PickDisc(out string disc)
    {
        disc = null;
        var answer = MessageBox.Show(T(
            "Ajouter les 5 circuits Dreamcast pour jouer en solo de jour ?\n\nOui  ·  8 circuits. Choisissez votre disque Dreamcast USA MK-51037 V1.004 (.7z, .zip, .chd ou .cue avec sa piste 3). Les outils de conversion seront téléchargés. Gardez le disque accessible pendant l’installation.\n\nNon  ·  3 circuits d’origine. Aucun disque Dreamcast nécessaire.\n\nAnnuler  ·  Quitter l’installation.",
            "Add the 5 Dreamcast tracks for single-player daytime races?\n\nYes  ·  8 tracks. Select your US Dreamcast disc MK-51037 V1.004 (.7z, .zip, .chd or .cue with Track 3). Setup will download the conversion tools. Keep your disc available during setup.\n\nNo  ·  3 original tracks. No Dreamcast disc required.\n\nCancel  ·  Exit setup.",
            "Die 5 Dreamcast-Strecken für Einzelrennen bei Tag hinzufügen?\n\nJa  ·  8 Strecken. Wähle dein US-Dreamcast-Abbild MK-51037 V1.004 (.7z, .zip, .chd oder .cue mit Spur 3). Die Konvertierungsprogramme werden heruntergeladen. Das Abbild muss bis zum Ende der Installation verfügbar bleiben.\n\nNein  ·  3 Originalstrecken. Kein Dreamcast-Abbild erforderlich.\n\nAbbrechen  ·  Installation beenden."),
            Title, MessageBoxButtons.YesNoCancel, MessageBoxIcon.Question, MessageBoxDefaultButton.Button2);
        if (answer != DialogResult.Yes) return answer == DialogResult.No;
        using (var picker = new OpenFileDialog())
        {
            picker.Title = T("Disque Dreamcast USA · MK-51037 V1.004", "US Dreamcast disc · MK-51037 V1.004", "US-Dreamcast-Abbild · MK-51037 V1.004");
            picker.Filter = "Daytona USA · Dreamcast USA (*.7z, *.zip, *.chd, *.cue)|*.7z;*.zip;*.chd;*.cue";
            if (picker.ShowDialog() != DialogResult.OK) return false;
            disc = picker.FileName;
            return true;
        }
    }

    private static void SaveDiscChoice(string run, string disc)
    {
        string dir = Path.Combine(run, "roms");
        string choice = Path.Combine(dir, DiscChoice);
        string arcade = Path.Combine(dir, "arcade-only.txt");
        if (disc == null)
        {
            File.Delete(choice);
            File.WriteAllText(arcade, "3");
            return;
        }
        if (!File.Exists(disc) || !new[] { ".7z", ".cue", ".zip", ".chd" }.Contains(Path.GetExtension(disc), StringComparer.OrdinalIgnoreCase))
            throw new InvalidDataException(T("Disque Dreamcast introuvable ou incompatible.", "Missing or unsupported Dreamcast disc."));
        File.Delete(arcade);
        File.WriteAllText(choice, Path.GetFullPath(disc));
    }

    private static readonly string[] UpgradeVersions = { "0.18.6", "0.18.5", "0.18.4", "0.18.3", "0.18.2", "0.18.1", "0.18.0", "0.18", "0.17", "0.16.5", "0.16.4", "0.16.3", "0.16.2", "0.16.1", "0.16", "0.15" };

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

    // The Dreamcast disc of the installation being updated, when it is still there.
    private static string InstalledDisc(string folder)
    {
        string choice = Path.Combine(folder, "roms", DiscChoice);
        if (!File.Exists(choice)) return null;
        string disc = File.ReadAllText(choice).Trim();
        return File.Exists(disc) && new[] { ".7z", ".cue", ".zip", ".chd" }.Contains(Path.GetExtension(disc), StringComparer.OrdinalIgnoreCase) ? disc : null;
    }

    private static string GameFolder(string install)
    {
        string release = Path.Combine(install, "build-daytona", "Release");
        return File.Exists(Path.Combine(release, "daytona.exe")) ? release : Path.Combine(install, "build-daytona");
    }

    // The player's own music sits beside the game: copied from the installation
    // being updated, which is left as it was. Files already there are kept.
    private static void KeepMusic(string run)
    {
        string record = Path.Combine(run, "roms", PreviousInstall);
        if (!File.Exists(record)) return;
        string from = Path.Combine(GameFolder(File.ReadAllText(record).Trim()), MusicFolder);
        string to = Path.Combine(GameFolder(run), MusicFolder);
        try
        {
            if (!Directory.Exists(from)) return;
            foreach (string file in Directory.GetFiles(from, "*", SearchOption.AllDirectories))
            {
                string target = Path.Combine(to, file.Substring(from.Length + 1));
                if (File.Exists(target)) continue;
                Directory.CreateDirectory(Path.GetDirectoryName(target));
                File.Copy(file, target);
            }
        }
        catch (Exception e)
        {
            if (!(e is IOException) && !(e is UnauthorizedAccessException)) throw;
            MessageBox.Show(T("Le jeu est prêt, mais vos musiques n'ont pas toutes été copiées. Elles restent dans :\n\n",
                              "The game is ready, but some of your music was not copied. It is still in:\n\n") + from,
                            Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
        }
    }

    // The picker often opens on the version directory. Accept it only if
    // exactly one complete installation matches. Never guess between copies.
    private static string FindSelectedRom(string folder, out bool ambiguous)
    {
        ambiguous = false;
        if (!Directory.Exists(folder)) return null;
        try {
            var direct = InstalledRom(folder);
            if (direct != null) return direct;
            DirectoryInfo dir = new DirectoryInfo(folder);
            if (dir.Name.Equals("Release", StringComparison.OrdinalIgnoreCase)) dir = dir.Parent;
            if (dir != null && dir.Parent != null &&
                dir.Name.Equals("build-daytona", StringComparison.OrdinalIgnoreCase))
                return InstalledRom(dir.Parent.FullName);
            var matches = Directory.EnumerateDirectories(folder, "setup-*")
                .Where(path => (File.GetAttributes(path) & FileAttributes.ReparsePoint) == 0)
                .Select(InstalledRom).Where(path => path != null).Take(2).ToArray();
            ambiguous = matches.Length > 1;
            return matches.Length == 1 ? matches[0] : null;
        }
        catch (IOException) { return null; }
        catch (UnauthorizedAccessException) { return null; }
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
            bool ambiguous;
            using (var picker = new FolderBrowserDialog())
            {
                picker.Description = T("Choisissez la version installée, son dossier setup-… ou le dossier de daytona.exe.",
                                       "Select the version folder, its setup-… subfolder or the folder containing daytona.exe.");
                picker.ShowNewFolderButton = false;
                if (Directory.Exists(oldRoot)) picker.SelectedPath = oldRoot;
                if (picker.ShowDialog() != DialogResult.OK) return null;
                rom = FindSelectedRom(picker.SelectedPath, out ambiguous);
                if (ambiguous) oldRoot = picker.SelectedPath;
            }
            if (rom == null && MessageBox.Show(ambiguous
                ? T("Plusieurs installations trouvées. Sélectionner le sous-dossier setup-… voulu ?",
                    "Multiple installations found. Select a specific setup-… subfolder?")
                : T("Installation précédente complète introuvable. Choisir un autre dossier ?",
                                                  "A complete installation (0.15 through 0.18.6) was not found. Choose another folder?"),
                    Title, MessageBoxButtons.YesNo) != DialogResult.Yes) return null;
        }
        string question = T("Mettre à jour cette installation vers la ", "Update this installation to ") + Version +
            "?\n\n" + Path.GetDirectoryName(Path.GetDirectoryName(rom)) + "\n\n" +
            T("Le jeu sera reconstruit avec votre ROM. Vos réglages, vos sauvegardes et vos musiques seront gardés.",
              "The game will be rebuilt using your ROM. Your settings, saves and music will be kept.");
        return MessageBox.Show(question, Title, MessageBoxButtons.OKCancel) == DialogResult.OK ? rom : null;
    }

    // Most recent setup folder of this version that has its ROM but no finished build.
    private static string FindUnfinished(string root)
    {
        if (!Directory.Exists(root)) return null;
        foreach (string d in Directory.GetDirectories(root, "setup-*").OrderByDescending(Directory.GetCreationTimeUtc))
        {
            // A successful replacement supersedes older failed attempts.
            if (File.Exists(Path.Combine(d, CompleteMarker)))
            {
                if (!NeedsRefresh(d)) return null;
                continue;
            }
            if (File.Exists(Path.Combine(d, "setup.ps1")) && HasRom(d)) return d;
        }
        return null;
    }

    // Setup 0.17 originally resumed the old script even when relaunched
    // from a corrected installer. Only pre-fix copies need fresh sources.
    private static bool NeedsRefresh(string run)
    {
        return !File.Exists(Path.Combine(run, "assets", "windows", "utf8.manifest")) ||
               !File.Exists(Path.Combine(run, "tools", "windows-assistance", "Install.ps1"));
    }

    private static string Resume(string root, string run)
    {
        if (!NeedsRefresh(run)) return run;
        string dir = Path.Combine(run, "roms");
        string rom = new[] { "daytona.zip", "daytona.7z" }.Select(name => Path.Combine(dir, name)).First(File.Exists);
        string fresh = Prepare(root, rom);
        string choice = Path.Combine(dir, DiscChoice);
        if (File.Exists(choice))
        {
            string disc = File.ReadAllText(choice).Trim();
            if (File.Exists(disc) && new[] { ".7z", ".cue", ".zip", ".chd" }.Contains(Path.GetExtension(disc), StringComparer.OrdinalIgnoreCase))
                SaveDiscChoice(fresh, disc);
            // Otherwise the normal disc question is shown before building.
        }
        else if (File.Exists(Path.Combine(dir, "arcade-only.txt"))) SaveDiscChoice(fresh, null);
        string previous = Path.Combine(dir, PreviousInstall);
        if (File.Exists(previous)) File.Copy(previous, Path.Combine(fresh, "roms", PreviousInstall));
        return fresh;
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
        start.CreateNoWindow = true; // SetupWindow shows the steps
        // The reason of a stop is shown here, so the console does not wait.
        start.EnvironmentVariables["DAYTONA_SETUP_PAUSE"] = "0";
        start.EnvironmentVariables["DAYTONA_VERSION"] = Version;
        start.EnvironmentVariables["DAYTONA_PROGRESS"] = "1";
        File.Delete(Path.Combine(run, SetupWindow.ProgressFile));
        using (var process = Process.Start(start))
        using (var window = new SetupWindow(Title, run, process, T))
        {
            window.ShowDialog();
            if (window.StoppedByPlayer) return CodeClosed;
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
                KeepMusic(run);
                MessageBox.Show(T("Deux raccourcis sont prêts sur votre bureau.\n\n" + Title + "\n" + Title + " - Assistance et mode sans échec\n\nLe second reste accessible si le jeu ne démarre pas.",
                                  "Two desktop shortcuts are ready.\n\n" + Title + "\n" + Title + " - Support and Safe Mode\n\nOpen the second one if the game won't start.",
                                  "Zwei Verknüpfungen sind auf dem Desktop verfügbar.\n\n" + Title + "\n" + Title + " - Hilfe und abgesicherter Modus\n\nWenn das Spiel nicht startet, öffnen Sie die zweite Verknüpfung."), Title);
                return true;
            }
            if (code == CodeClosed) return Stopped(run);
            string log = Path.Combine(run, "setup.log");
            if (code == CodeDisc)
            {
                MessageBox.Show(T("L’import Dreamcast a échoué. Vérifiez le disque USA et la connexion. Vous pouvez choisir un autre fichier ou garder les 3 circuits d’origine.",
                                  "Dreamcast import failed. Check your US disc and connection. You can select another file or keep the 3 original tracks.",
                                  "Dreamcast-Import fehlgeschlagen. Prüfe das US-Abbild und die Verbindung. Du kannst eine andere Datei oder die 3 Originalstrecken wählen.")
                                + "\n\n" + log, Title, MessageBoxButtons.OK, MessageBoxIcon.Warning);
                string disc;
                if (!PickDisc(out disc)) return Stopped(run);
                SaveDiscChoice(run, disc);
                continue;
            }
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
