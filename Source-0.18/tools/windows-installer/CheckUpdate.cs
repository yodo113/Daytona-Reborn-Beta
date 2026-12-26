using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Net;
using System.Runtime.Serialization;
using System.Runtime.Serialization.Json;
using System.Text.RegularExpressions;
using System.Windows.Forms;

internal static class CheckUpdate
{
    private const string Repo = "yodo113/Daytona-Reborn-Beta";
    [DataContract] internal class Release {
        [DataMember] public string tag_name;
        [DataMember] public bool draft;
        [DataMember] public Asset[] assets;
    }
    [DataContract] internal class Asset {
        [DataMember] public string name;
        [DataMember] public string state;
    }

    internal static string FindUpdate(Stream json, Version installed)
    {
        var releases = (Release[])new DataContractJsonSerializer(typeof(Release[])).ReadObject(json);
        Version best = installed;
        string tag = null;
        foreach (var item in releases) {
            if (item == null || item.draft || item.assets == null) continue;
            var match = Regex.Match(item.tag_name ?? "", @"^v([0-9]+\.[0-9]+(?:\.[0-9]+)?)(?:-beta)?$");
            Version number;
            if (!match.Success || !Version.TryParse(match.Groups[1].Value, out number) || number <= best) continue;
            if (!item.assets.Any(a => a != null && a.state == "uploaded" &&
                (a.name == "Daytona-Reborn-Update-x64.exe" || a.name == "Daytona-Reborn-Setup-x64.exe"))) continue;
            best = number;
            tag = item.tag_name;
        }
        return tag;
    }

    [STAThread] private static int Main(string[] args)
    {
        bool fr = args.Length > 0 && args[0] == "fr";
        string title = "Daytona Reborn " + ReleaseVersion.Number;
        try {
            ServicePointManager.SecurityProtocol = SecurityProtocolType.Tls12;
            var request = (HttpWebRequest)WebRequest.Create("https://api.github.com/repos/" + Repo + "/releases?per_page=100");
            request.UserAgent = "Daytona-Reborn/" + ReleaseVersion.Number;
            request.Timeout = request.ReadWriteTimeout = 15000;
            string tag;
            using (var response = request.GetResponse())
            using (var stream = response.GetResponseStream())
                tag = FindUpdate(stream, new Version(ReleaseVersion.Number));
            if (tag == null) {
                MessageBox.Show(fr ? "Aucune mise à jour Windows disponible." : "No Windows update is available.", title);
            } else {
                string question = fr ? " est disponible. Ouvrir la page officielle pour télécharger la mise à jour ?" :
                                       " is available. Open the official release page to download the update?";
                if (MessageBox.Show("Daytona Reborn " + tag + question, title, MessageBoxButtons.YesNo) == DialogResult.Yes)
                    Process.Start(new ProcessStartInfo("https://github.com/" + Repo + "/releases/tag/" + tag) { UseShellExecute = true });
            }
            return 0;
        } catch (Exception) {
            MessageBox.Show(fr ? "Impossible de vérifier les mises à jour sur GitHub. Réessayez plus tard." :
                                 "Could not check GitHub for updates. Please try again later.", title);
            return 1;
        }
    }
}
