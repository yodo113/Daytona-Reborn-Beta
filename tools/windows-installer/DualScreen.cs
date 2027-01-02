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
    private static string PrepareProfile(string solo, int seat, int count, bool assigned) {
        string name = (count == 3 ? "trial-three-seat-" : "dual-screen-") + seat;
        if (assigned) name="assigned-"+name;
        // Private test profiles must also isolate the per-cabinet INI and EEPROM.
        string profile=Path.GetFileName(solo.TrimEnd(Path.DirectorySeparatorChar,Path.AltDirectorySeparatorChar));
        if (System.Text.RegularExpressions.Regex.IsMatch(profile, @"^daytona-private-[a-z0-9-]{1,32}$"))
            name=profile.Substring("daytona-".Length)+"-"+name;
        if (Environment.GetEnvironmentVariable("DAYTONA_LOCAL_TEST") == "1")
            name = "qa-" + Process.GetCurrentProcess().Id.ToString(CultureInfo.InvariantCulture) + "-" + name;
        string root = Directory.GetParent(solo.TrimEnd(Path.DirectorySeparatorChar, Path.AltDirectorySeparatorChar)).FullName;
        string folder = Directory.CreateDirectory(Path.Combine(root, "daytona-" + name)).FullName;
        string settings = Path.Combine(solo, "launcher.ini");
        var lines = File.ReadAllLines(settings).ToList();
        var overrides = new Dictionary<string,string> {
            {"fullscreen","0"}, {"aspect",""}, {"interpolate","1"}, {"renderer","hardware"}, {"draw_mode","0"},
            // Use the master frame for both layouts. Independent clocks can
            // disagree with the finish order even when both seats see it.
            {"supersampling","native-direct"}, {"link","1"}, {"link_framesync","1"},
            {"sun_shadows","0"}, {"night_mode","0"}
        };
        if (seat > 1) {
            overrides["mute"]="1";
            // A legacy launch has no exclusive device per station. Never
            // enable a second drive-board output in that configuration.
            if (!assigned) overrides["ffb_strength"]="0";
        }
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
        int count = args.Length >= 4 && args[3] == "3" ? 3 : 2;
        Process[] players = new Process[count];
        bool french = args.Length>2 && args[2]=="fr";
        try {
            if (args.Length<2 || !File.Exists(args[0]) || !File.Exists(executable))
                throw new IOException(french ? "Jeu ou ROM introuvable." : "Game or ROM not found.");
            string plan = args.Length == 5 ? args[4] : "";
            if (plan.Length > 0 && !System.Text.RegularExpressions.Regex.IsMatch(plan,
                @"^[SM](\.[0-2](K|[0-9a-f]{16})){" + count + "}$"))
                throw new InvalidOperationException(french ? "Affectations invalides." : "Invalid input assignments.");
            if (plan.StartsWith("M") ? Screen.AllScreens.Length < count :
                plan.Length == 0 && count == 2 && Screen.AllScreens.Length < 2)
                throw new InvalidOperationException(french ? "Activez deux écrans en bureau étendu." : "Enable two displays in extended desktop mode.");
            bool acquired;
            using (var gate=new Mutex(true, @"Local\DaytonaRebornDualScreen", out acquired)) {
                if (!acquired) throw new InvalidOperationException(french ? "Une course locale est déjà ouverte." : "A local race is already open.");
                string session=@"Local\DaytonaDuo-"+Guid.NewGuid().ToString("N");
                using (var cable=MemoryMappedFile.CreateNew(session, count*(16+262144)+4)) {
                    try {
                        for (int seat=1;seat<=count;seat++) {
                            string name=PrepareProfile(args[1],seat,count,plan.Length!=0);
                            var start=new ProcessStartInfo(executable) {
                                WorkingDirectory=Path.GetDirectoryName(executable), UseShellExecute=false,
                                Arguments="--arcade --autostart --rom \"" + args[0] + "\" --profile "+ name +
                                    " --gpu direct3d12 --interpolate-poses"
                            };
                            string trace = Environment.GetEnvironmentVariable("DAYTONA_LOCAL_LOG");
                            if (!String.IsNullOrEmpty(trace))
                                start.EnvironmentVariables["DAYTONA_LOCAL_LOG"] = trace + "." + seat;
                            start.EnvironmentVariables["DAYTONA_LOCAL_SESSION"]=session;
                            start.EnvironmentVariables.Remove("DAYTONA_LOCAL_PLAN");
                            if (plan.Length != 0) start.EnvironmentVariables["DAYTONA_LOCAL_PLAN"]=plan;
                            start.EnvironmentVariables["DAYTONA_LOCAL_PLAYERS"]=count.ToString(CultureInfo.InvariantCulture);
                            start.EnvironmentVariables["DAYTONA_LOCAL_SEAT"]=seat.ToString(CultureInfo.InvariantCulture);
                            start.EnvironmentVariables["M2_DXR_SHADOWS"]="0";
                            start.EnvironmentVariables["M2_NIGHTONA"]="0";
                            players[seat-1]=Process.Start(start);
                        }
                        while (!players.Any(p => p.HasExited)) Thread.Sleep(200);
                        if (players.Any(p => p.HasExited && p.ExitCode != 0))
                            throw new InvalidOperationException(french ? "Un poste a quitté la course avec une erreur." : "A player exited with an error.");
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
