using System;
using System.Diagnostics;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using System.Runtime.InteropServices;
using System.Collections.Generic;
using Microsoft.Win32;

// Read only. The display signal and the global Auto HDR preference are not
// evidence of extra HDR conversions. Never turn a missing reading into "off".
internal sealed class HdrSnapshot {
    public readonly List<string> Displays=new List<string>();
    public bool? Auto, Saved, Native, Rtx;
    public bool Live, Forced, ViaMagpie, HasMagpie;
    public DateTime CheckedAt;
    public string Fingerprint;
    public int Confirmed {get{return Live ? (Native==true?1:0)+(Rtx==true?1:0) : 0;}}

    [StructLayout(LayoutKind.Explicit,Size=72)]
    struct DisplayPath {
        [FieldOffset(0)] public uint sourceLo;
        [FieldOffset(4)] public int sourceHi;
        [FieldOffset(8)] public uint source;
        [FieldOffset(20)] public uint targetLo;
        [FieldOffset(24)] public int targetHi;
        [FieldOffset(28)] public uint target;
    }
    [StructLayout(LayoutKind.Sequential,Pack=4)]
    struct Header {public uint type,size,lo; public int hi; public uint id;}
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct Device {public Header head; [MarshalAs(UnmanagedType.ByValTStr,SizeConst=32)]public string name;}
    [StructLayout(LayoutKind.Sequential,CharSet=CharSet.Unicode)]
    struct Target {
        public Header head;
        public uint flags,technology,edid,connector;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=64)]public string friendly;
        [MarshalAs(UnmanagedType.ByValTStr,SizeConst=128)]public string path;
    }
    [DllImport("user32.dll",EntryPoint="DisplayConfigGetDeviceInfo")] static extern int ReadTarget(ref Target device);
    [StructLayout(LayoutKind.Sequential)]
    struct Color {public Header head;public uint flags,encoding,bits,mode;}
    [DllImport("user32.dll")] static extern int GetDisplayConfigBufferSizes(uint flags,out uint n,out uint m);
    [DllImport("user32.dll")] static extern int QueryDisplayConfig(uint flags,ref uint n,[Out] DisplayPath[] paths,ref uint m,[Out] byte[] modes,IntPtr topology);
    [DllImport("user32.dll",EntryPoint="DisplayConfigGetDeviceInfo")] static extern int ReadColor(ref Color color);
    [DllImport("user32.dll",EntryPoint="DisplayConfigGetDeviceInfo")] static extern int ReadName(ref Device device);

    public static bool? ActiveMode(uint mode) {
        if(mode==2)return true; // DISPLAYCONFIG_ADVANCED_COLOR_MODE_HDR
        if(mode==0 || mode==1)return false; // SDR or wide color gamut only
        return null;
    }
    public static bool? AutoPolicy(string text) {
        var matches=Regex.Matches(text??"", @"(?:^|;)\s*AutoHDREnable\s*=\s*([01])\s*(?=;|$)", RegexOptions.IgnoreCase);
        if(matches.Count!=1)return null;
        return matches[0].Groups[1].Value=="1";
    }
    void ScanScreens(){
        const uint active=2;
        for(int i=0;i<3;i++) {
            uint n,m;
            if(GetDisplayConfigBufferSizes(active,out n,out m)!=0 || n==0 || n>512 || m>4096)return;
            var paths=new DisplayPath[n];
            int result=QueryDisplayConfig(active,ref n,paths,ref m,new byte[64*m],IntPtr.Zero);
            if(result==122)continue; // screen attached or disconnected during the query
            if(result!=0)return;
            for(int j=0;j<n;j++) {
                var p=paths[j];
                var name=new Device{head=new Header{type=1,size=84,lo=p.sourceLo,hi=p.sourceHi,id=p.source}};
                var color=new Color{head=new Header{type=15,size=36,lo=p.targetLo,hi=p.targetHi,id=p.target}};
                string id=ReadName(ref name)==0 ? name.name.Replace(@"\\.\","") : "#"+(j+1);
                var target=new Target{head=new Header{type=2,size=(uint)Marshal.SizeOf(typeof(Target)),lo=p.targetLo,hi=p.targetHi,id=p.target}};
                if(ReadTarget(ref target)==0 && !String.IsNullOrWhiteSpace(target.friendly))id=target.friendly;
                bool? hdr=null;
                if(ReadColor(ref color)==0)hdr=ActiveMode(color.mode);
                else {
                    // Older systems expose advanced color rather than the exact
                    // mode. Only a disabled advanced pipeline is unambiguous.
                    color.head.type=9;color.head.size=32;
                    if(ReadColor(ref color)==0 && (color.flags&2)==0)hdr=false;
                }
                Displays.Add(id+" · "+(hdr==true?"HDR":hdr==false?"SDR":"?"));
            }
            return;
        }
    }
    public static bool? SavedValue(IEnumerable<string> lines) {
        string last=lines.LastOrDefault(l=>l.StartsWith("hdr10=",StringComparison.Ordinal));
        if(last=="hdr10=0")return false;
        if(last=="hdr10=1")return true;
        return null;
    }
    public static bool? Output(string log) {
        bool? output=null;
        foreach(string line in log.Split('\n')){
            if(line.Contains("active output HDR10_ST2084"))output=true;
            if(line.Contains("active output SDR")||line.Contains("restoring SDR")||
               line.Contains("SDR (Direct3D 12 needed)"))output=false;
        }
        return output;
    }
    static string ReadLog(string path){
        using(var f=new FileStream(path,FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete))
        using(var reader=new StreamReader(f)) {
            // An incomplete log could omit the most recent output transition.
            if(f.Length>8*1024*1024)return "";
            return reader.ReadToEnd();
        }
    }
    public static int Session(string log) {
        var mark=Regex.Match(log,@"(?m)^daytona: hdr-profile pid=(\d+) saved=[01] cli=[01]\r?$");
        int pid;
        return mark.Success && Int32.TryParse(mark.Groups[1].Value,out pid)?pid:0;
    }
    // The NVIDIA overlay can attach to the portable presenter rather than
    // the game. Only use a PID from this run and the matching local binary.
    public static int Presenter(string log) {
        int pid=0;
        foreach(Match m in Regex.Matches(log,@"(?m)^daytona: Magpie (?:pid=(\d+) |request=|exited|unavailable)")){
            if(!Int32.TryParse(m.Groups[1].Value,out pid))pid=0;
        }
        return pid;
    }
    static int AttachedPresenter(string log,Process game){
        int id=Presenter(log);
        if(id>0)try{
            using(var p=Process.GetProcessById(id)){
                string path=Path.Combine(Core.Release,@"Magpie-Daytona\Magpie.exe");
                if(p.StartTime>=game.StartTime && String.Equals(p.MainModule.FileName,path,StringComparison.OrdinalIgnoreCase) && !p.HasExited)
                    return id;
            }
        }catch{}
        return 0;
    }
    static bool? ReadNvidia(int pid){
        const string key="scripts/nvidia_vibrance.py";
        string script=Path.Combine(Core.Root,key);
        string python=Core.Find("python.exe");
        if(python=="" || !Core.Match(script,Core.Reference(key)))return null;
        var info=new ProcessStartInfo(python,"-I -B \""+script+"\" hdr-status "+pid){
            UseShellExecute=false,CreateNoWindow=true,WorkingDirectory=Core.Root};
        using(var child=Process.Start(info)){
            if(child==null)return null;
            if(!child.WaitForExit(16000)){child.Kill();return null;}
            if(child.ExitCode==40)return true;
            if(child.ExitCode==41)return false;
            return null;
        }
    }
    public static HdrSnapshot Read(string ini,bool hasNvidia) {
        var s=new HdrSnapshot();
        try{s.ScanScreens();}catch{}
        try{using(var k=Registry.CurrentUser.OpenSubKey(@"Software\Microsoft\DirectX\UserGpuPreferences"))
            if(k!=null)s.Auto=AutoPolicy(k.GetValue("DirectXUserGlobalSettings") as string);
        }catch{}
        try{
            Core.ReadIni(ini); // reject oversized or redirected profiles before hashing
            string hash=Core.Hash(ini);
            s.Saved=SavedValue(Core.ReadIni(ini));
            if(hash==Core.Hash(ini))s.Fingerprint=hash;
            else s.Saved=null;
        }catch{}
        try{
            var path=Health.LogPath(ini);
            string raw=ReadLog(path);
            int id=Session(raw);
            if(id>0)using(var p=Process.GetProcessById(id)){
                string exe=p.MainModule.FileName;
                if((String.Equals(exe,Core.Game,StringComparison.OrdinalIgnoreCase) ||
                    String.Equals(exe,DriverDv.Game,StringComparison.OrdinalIgnoreCase)) &&
                    File.GetLastWriteTimeUtc(path)>=p.StartTime.ToUniversalTime().AddSeconds(-1)){
                    bool? nv=null;
                    int app=AttachedPresenter(raw,p);
                    bool viaMagpie=false;
                    if(hasNvidia)try{
                        if(app>0)nv=ReadNvidia(app);
                        viaMagpie=nv.HasValue;
                        if(!viaMagpie)nv=ReadNvidia(id);
                    }catch{}
                    raw=ReadLog(path);
                    if(!p.HasExited && Session(raw)==id){
                        s.Live=true;
                        s.Forced=Regex.IsMatch(raw,@"(?m)^daytona: hdr-profile pid=\d+ saved=[01] cli=1\r?$");
                        int current=AttachedPresenter(raw,p);
                        s.HasMagpie=current>0;
                        s.Native=Output(raw);
                        if(current==app){s.Rtx=nv;s.ViaMagpie=viaMagpie;}
                    }
                }
            }
        }catch{}
        s.CheckedAt=DateTime.Now;
        return s;
    }

    // The user requested only a native HDR change. Keep unrelated settings
    // byte-for-byte, including language, bindings and line endings.
    public static void Disable(string ini,string expected){
        if(expected==null || Core.Busy() || Core.Hash(ini)!=expected || SavedValue(Core.ReadIni(ini))!=true)
            throw new IOException("Profile changed");
        var utf8=new UTF8Encoding(false,true);
        string text=utf8.GetString(File.ReadAllBytes(ini));
        string next=Regex.Replace(text,@"(?m)^(?:\uFEFF)?hdr10=1(?=\r?$)",m=>m.Value.Substring(0,m.Value.Length-1)+"0");
        if(text==next)throw new IOException("HDR setting not found");
        var tmp=ini+"."+Guid.NewGuid().ToString("N")+".tmp";
        var bak=ini+".avant-outils-"+DateTime.UtcNow.ToString("yyyyMMdd-HHmmss-fffffff")+".bak";
        try{
            File.WriteAllBytes(tmp,utf8.GetBytes(next));
            if(Core.Busy() || Core.Hash(ini)!=expected)throw new IOException("Profile changed");
            File.Replace(tmp,ini,bak);
        }finally{if(File.Exists(tmp))File.Delete(tmp);}
    }
}
