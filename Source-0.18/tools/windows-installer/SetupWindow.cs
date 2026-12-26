using System;
using System.Diagnostics;
using System.Drawing;
using System.IO;
using System.Runtime.InteropServices;
using System.Windows.Forms;

// The steps of setup.ps1 while it runs: what is done, what is running, how far
// it is and for how long. Without it players took a quiet step for a freeze and
// closed the setup. setup.ps1 and setup.py keep "step;done;total" in
// setup-progress.txt; total 0 is a step of unknown length (moving bar).
internal sealed class SetupWindow : Form
{
    internal const string ProgressFile = "setup-progress.txt";
    private static readonly string[] Ids = { "tools", "vs", "fetch", "prepare", "convert", "build", "finish" };

    [DllImport("user32.dll")] private static extern bool SetProcessDPIAware();
    internal static void UseScreenDpi() { SetProcessDPIAware(); }

    private readonly string run;
    private readonly Process process;
    private readonly Func<string, string, string> t;
    private readonly string[] names;
    private readonly Label[] lines = new Label[Ids.Length];
    private readonly Label status = new Label(), clock = new Label();
    private readonly PictureBox logo = new PictureBox();
    private readonly ProgressBar bar = new ProgressBar();
    private readonly Timer timer = new Timer();
    private readonly DateTime start = DateTime.Now;
    private readonly Font normal = new Font("Segoe UI", 11f), bold = new Font("Segoe UI", 11f, FontStyle.Bold);
    private int step = -1;
    private DateTime stepStart = DateTime.Now;
    private bool asking;

    internal bool StoppedByPlayer { get; private set; }

    internal SetupWindow(string title, string run, Process process, Func<string, string, string> translate)
    {
        this.run = run;
        this.process = process;
        t = translate;
        names = new[] {
            t("Vérifier les outils", "Check the tools"),
            t("Installer les outils Microsoft", "Install the Microsoft tools"),
            t("Télécharger les composants", "Download the components"),
            t("Préparer la conversion", "Prepare the conversion"),
            t("Convertir votre ROM", "Convert your ROM"),
            t("Construire le jeu", "Build the game"),
            t("Terminer", "Finish")
        };
        SuspendLayout();
        AutoScaleDimensions = new SizeF(96f, 96f);
        AutoScaleMode = AutoScaleMode.Dpi;
        ClientSize = new Size(520, 440);
        Text = title;
        Font = normal;
        BackColor = Color.White;
        FormBorderStyle = FormBorderStyle.FixedSingle;
        MaximizeBox = false;
        StartPosition = FormStartPosition.CenterScreen;
        try // the program's own icon (rua.ico), in the title bar and large beside the steps
        {
            Icon = Icon.ExtractAssociatedIcon(Application.ExecutablePath);
            using (var source = typeof(SetupWindow).Assembly.GetManifestResourceStream("rua.ico"))
                logo.Image = LargestImage(source);
        }
        catch (Exception) { }
        logo.SetBounds(376, 24, 120, 120);
        logo.SizeMode = PictureBoxSizeMode.Zoom;
        Controls.Add(logo);

        for (int i = 0; i < Ids.Length; i++)
        {
            lines[i] = new Label { Location = new Point(24, 25 + i * 32), AutoSize = true };
            Controls.Add(lines[i]);
        }
        bar.SetBounds(24, 258, 472, 24);
        bar.MarqueeAnimationSpeed = 30;
        status.SetBounds(24, 288, 472, 28);
        clock.SetBounds(24, 316, 472, 28);
        clock.ForeColor = Color.DimGray;
        var keep = new Label { Text = t("Laissez cette fenêtre ouverte. Vous pouvez utiliser votre PC.", "Keep this window open. You can use your PC.") };
        keep.SetBounds(24, 350, 472, 28);
        var details = new Button { Text = t("Détails", "Details"), FlatStyle = FlatStyle.System };
        details.SetBounds(24, 388, 130, 34);
        details.Click += delegate { OpenLog(); };
        var stop = new Button { Text = t("Arrêter", "Stop"), FlatStyle = FlatStyle.System };
        stop.SetBounds(366, 388, 130, 34);
        stop.Click += delegate { Close(); };
        Controls.AddRange(new Control[] { bar, status, clock, keep, details, stop });
        logo.BringToFront();
        ResumeLayout(false);

        Show(0, 0, 0);
        timer.Interval = 500;
        timer.Tick += delegate { Tick(); };
        timer.Start();
    }

    // The 256-pixel image of rua.ico is a PNG, which Icon.ToBitmap garbles.
    private static Image LargestImage(Stream ico)
    {
        var all = new MemoryStream();
        ico.CopyTo(all);
        byte[] data = all.ToArray();
        int count = BitConverter.ToUInt16(data, 4);
        for (int i = 0; i < count; i++)
        {
            int entry = 6 + i * 16, size = BitConverter.ToInt32(data, entry + 8), at = BitConverter.ToInt32(data, entry + 12);
            if (data[entry] != 0 || data[at] != 0x89) continue; // 0: 256 pixels; 0x89: PNG
            using (var png = Image.FromStream(new MemoryStream(data, at, size))) return new Bitmap(png);
        }
        return null;
    }

    private void Tick()
    {
        if (process.HasExited)
        {
            if (asking) return; // the question is answered first
            timer.Stop();
            Close();
            return;
        }
        ReadProgress();
    }

    internal void ReadProgress()
    {
        int at = step, done = 0, total = 0;
        try
        {
            string text;
            using (var file = new FileStream(Path.Combine(run, ProgressFile), FileMode.Open, FileAccess.Read, FileShare.ReadWrite | FileShare.Delete))
            using (var reader = new StreamReader(file)) text = reader.ReadToEnd();
            string[] part = text.Trim().Split(';');
            int found = Array.IndexOf(Ids, part[0]);
            if (part.Length == 3 && found >= 0 && Int32.TryParse(part[1], out done) && Int32.TryParse(part[2], out total))
            {
                Show(found, done, total);
                return;
            }
        }
        catch (IOException) { } // not written yet, or being written
        catch (UnauthorizedAccessException) { }
        ShowClock();
    }

    private void Show(int at, int done, int total)
    {
        if (at != step)
        {
            step = at;
            stepStart = DateTime.Now;
            for (int i = 0; i < Ids.Length; i++)
            {
                lines[i].Text = (i < at ? "\u2714   " : i == at ? "\u25B6   " : "\u2003   ") + (i + 1) + ".  " + names[i];
                lines[i].Font = i == at ? bold : normal;
                lines[i].ForeColor = i < at ? Color.ForestGreen : i == at ? Color.Black : Color.Gray;
            }
        }
        string where = t("Étape ", "Step ") + (at + 1) + t(" sur ", " of ") + Ids.Length;
        if (Ids[at] == "build" && total > 0 && done >= total - 2)
        {
            // One very large file, then the link: over a minute with nothing to
            // count. A moving bar, not a bar stopped at 99 %.
            if (bar.Style != ProgressBarStyle.Marquee) bar.Style = ProgressBarStyle.Marquee;
            status.Text = where + "  ·  " + t("dernière partie, quelques minutes", "last part, a few minutes");
        }
        else if (total > 0)
        {
            int percent = Math.Max(0, Math.Min(100, (int)(100L * done / total)));
            if (bar.Style != ProgressBarStyle.Continuous) bar.Style = ProgressBarStyle.Continuous;
            bar.Value = percent;
            status.Text = where + "  ·  " + percent + " %";
        }
        else
        {
            if (bar.Style != ProgressBarStyle.Marquee) bar.Style = ProgressBarStyle.Marquee;
            status.Text = where + "  ·  " + (Ids[at] == "vs"
                ? t("cette étape peut durer plus d'une heure", "this step can take over an hour")
                : t("en cours", "running"));
        }
        ShowClock();
    }

    private void ShowClock()
    {
        clock.Text = t("Cette étape : ", "This step: ") + Span(DateTime.Now - stepStart) + "   ·   " +
                     t("Total : ", "Total: ") + Span(DateTime.Now - start);
    }

    private static string Span(TimeSpan s)
    {
        return s.TotalHours >= 1 ? (int)s.TotalHours + " h " + s.Minutes.ToString("00") + " min"
             : s.TotalMinutes >= 1 ? s.Minutes + " min " + s.Seconds.ToString("00") + " s" : s.Seconds + " s";
    }

    private void OpenLog()
    {
        string log = Path.Combine(run, "setup.log");
        try { if (File.Exists(log)) Process.Start("notepad.exe", "\"" + log + "\""); }
        catch (Exception) { }
    }

    protected override void OnFormClosing(FormClosingEventArgs e)
    {
        base.OnFormClosing(e);
        if (process.HasExited || e.CloseReason == CloseReason.WindowsShutDown) return;
        asking = true;
        var answer = MessageBox.Show(this,
            t("L'installation est en cours et fonctionne. L'arrêter quand même ?\n\nVous pourrez la reprendre plus tard avec la même ROM.",
              "Setup is running and working. Stop it anyway?\n\nYou can resume it later with the same ROM."),
            Text, MessageBoxButtons.YesNo, MessageBoxIcon.Question, MessageBoxDefaultButton.Button2);
        asking = false;
        if (process.HasExited) return;
        if (answer != DialogResult.Yes) { e.Cancel = true; return; }
        StoppedByPlayer = true;
        StopSetup();
    }

    // setup.ps1 and everything it started (compilers included).
    private void StopSetup()
    {
        try
        {
            var kill = new ProcessStartInfo(Path.Combine(Environment.SystemDirectory, "taskkill.exe"), "/F /T /PID " + process.Id);
            kill.UseShellExecute = false;
            kill.CreateNoWindow = true;
            using (var p = Process.Start(kill)) p.WaitForExit(15000);
        }
        catch (Exception) { }
    }

    protected override void Dispose(bool disposing)
    {
        if (disposing) { timer.Dispose(); if (logo.Image != null) logo.Image.Dispose(); normal.Dispose(); bold.Dispose(); }
        base.Dispose(disposing);
    }
}
