using System;
using System.Collections.Generic;
using System.Diagnostics;
using System.Globalization;
using System.IO;
using System.IO.MemoryMappedFiles;
using System.Linq;
using System.Text;
using System.Threading;
using System.Windows.Forms;

internal static class DualScreen
{
    private static string PrepareProfile(string solo, int seat) {
        string name = "dual-screen-" + seat;
        string root = Directory.GetParent(solo.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)).FullName;
        string folder = Directory.CreateDirectory(Path.Combine(root, "daytona-" + name)).FullName;
        string settings = Path.Combine(solo, "launcher.ini");
        var lines = File.ReadAllLines(settings).ToList();
        var overrides = new Dictionary<string,string> {
            {"fullscreen","0"}, {"aspect","16:9"}, {"renderer","hardware"}, {"draw_mode","0"},
            {"supersampling","native-direct"}, {"link","1"}, {"link_framesync","0"},
            {"sun_shadows","0"}, {"night_mode","0"}
        };
        if (seat == 2) { overrides["mute"]="1"; overrides["ffb_strength"]="0"; }
        lines.RemoveAll(line => {int pos=line.IndexOf('='); return pos>0 && overrides.ContainsKey(line.Substring(0,pos));});
        lines.AddRange(overrides.Select(kv => kv.Key + "=" + kv.Value));
        File.WriteAllLines(Path.Combine(folder, "launcher.ini"), lines, new UTF8Encoding(false));
        return name;
    }

    private static void Close(Process process) {
        if (process == null) return;
        try {
            if (!process.HasExited) {
                process.CloseMainWindow();
                if (!process.WaitForExit(5000)) process.Kill();
            }
        } catch (InvalidOperationException) { /* exited between checks */ }
        finally { process.Dispose(); }
    }

    [STAThread] private static int Main(string[] args) {
        string executable = Path.Combine(AppDomain.CurrentDomain.BaseDirectory, "daytona.exe");
        Process[] players = new Process[2];
        bool french = args.Length>2 && args[2]=="fr";
        try {
            if (args.Length<2 || !File.Exists(args[0]) || !File.Exists(executable))
                throw new IOException(french ? "Jeu ou ROM introuvable." : "Game or ROM not found.");
            if (Screen.AllScreens.Length < 2)
                throw new InvalidOperationException(french ? "Activez deux écrans en bureau étendu." : "Enable two displays in extended desktop mode.");
            bool acquired;
            using (var gate=new Mutex(true, @"Local\DaytonaRebornDualScreen", out acquired)) {
                if (!acquired) throw new InvalidOperationException(french ? "Une course à deux est déjà ouverte." : "A two-player race is already open.");
                string session=@"Local\DaytonaDuo-"+Guid.NewGuid().ToString("N");
                using (var cable=MemoryMappedFile.CreateNew(session, 2*(12+262144))) {
                    try {
                        for (int seat=1;seat<=2;seat++) {
                            string name=PrepareProfile(args[1],seat);
                            var start=new ProcessStartInfo(executable) {
                                WorkingDirectory=Path.GetDirectoryName(executable), UseShellExecute=false,
                                Arguments="--arcade --autostart --rom \"" + args[0] + "\" --profile "+ name +
                                    " --gpu direct3d12 --window 1280x720 --interpolate-poses"
                            };
                            string trace = Environment.GetEnvironmentVariable("DAYTONA_LOCAL_LOG");
                            if (!String.IsNullOrEmpty(trace))
                                start.EnvironmentVariables["DAYTONA_LOCAL_LOG"] = trace + "." + seat;
                            start.EnvironmentVariables["DAYTONA_LOCAL_SESSION"]=session;
                            start.EnvironmentVariables["DAYTONA_LOCAL_SEAT"]=seat.ToString(CultureInfo.InvariantCulture);
                            start.EnvironmentVariables["M2_DXR_SHADOWS"]="0";
                            start.EnvironmentVariables["M2_NIGHTONA"]="0";
                            players[seat-1]=Process.Start(start);
                        }
                        while (!players.Any(p => p.HasExited)) Thread.Sleep(200);
                        if (players.Any(p => p.HasExited && p.ExitCode != 0))
                            throw new InvalidOperationException(french ? "Un des deux postes a quitté avec une erreur." : "One of the two players exited with an error.");
                    } finally { foreach (var player in players) Close(player); }
                }
            }
            return 0;
        } catch(Exception e) {
            MessageBox.Show(e.Message, "Daytona Reborn · Dual Screen", MessageBoxButtons.OK, MessageBoxIcon.Error);
            return 1;
        }
    }
}
