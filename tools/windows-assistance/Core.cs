using System;
using System.IO;
using System.Text;
using System.Linq;
using System.Collections.Generic;
using System.Diagnostics;
using System.Management;
using System.Reflection;
using System.Security.Cryptography;
using System.Threading.Tasks;
using System.Windows;
using System.Windows.Controls;
using System.Windows.Media;
using System.Windows.Media.Imaging;
using System.Windows.Threading;
using Path = System.IO.Path;
using WF = System.Windows.Forms;
class Core {
 public static string Language="en";
 public static readonly string Home=Path.GetDirectoryName(typeof(Core).Assembly.Location);
 public static readonly string Root=Path.GetFullPath(Path.Combine(Home,@"..\.."));
 static readonly string Build=Path.Combine(Root,"build-daytona");
 public static readonly string Release=File.Exists(Path.Combine(Build,"daytona.exe")) &&
     !File.Exists(Path.Combine(Build,@"Release\daytona.exe")) ? Build : Path.Combine(Build,"Release");
 public static readonly string Game=Path.Combine(Release,"daytona.exe");
 public static readonly string Pref=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ApplicationData),"daytona-recomp");
 public static readonly string MainIni=Path.Combine(Pref,@"daytona-pc-solo\launcher.ini");
 public static string Zip {get{
    string zip=Path.Combine(Root,@"roms\daytona.zip");
    string seven=Path.Combine(Root,@"roms\daytona.7z");
    return File.Exists(zip)||!File.Exists(seven)?zip:seven;
 }}
 public static readonly string WinGet=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),@"Microsoft\WindowsApps\winget.exe");
 public static string Expected {get{return Reference("daytona.exe");}}
 public static readonly string[] VC={"MSVCP140.dll","MSVCP140_2.dll","VCRUNTIME140.dll","VCRUNTIME140_1.dll"};
 public static readonly string[] Names={"Sans échec","Léger","Équilibré","Élevé","Sans échec · Vulkan"};
 public static readonly string[] Desc={"Fenêtre 960 × 540 · Jour, SDR, sans lissage ni ombres. Vos réglages vidéo sont ignorés.","Fenêtre 1280 × 720 · Rendu à la définition arcade, sans lissage, HDR ou ombres DXR.","Définition de la fenêtre · Lissage, décor 3D, reflets et cage. SDR, sans ombres DXR.","Plein écran · Lissage et reflets. Ombres DXR si disponibles. Choix HDR10 conservé.","Autre pilote graphique · Fenêtre 960 × 540, de jour et sans HDR."};
 static readonly string[] keys="gpu renderer magpie_mode magpie_vibrance fullscreen fullscreen_mode aspect hdr10 draw_mode supersampling draw_distance draw_distance_chosen night_mode interpolate scenery_3d glass_reflections glass_cabin glass_opacity sun_shadows sky_light cars_near_model pace_sync_display pace_smooth pace_vrr stretch_backdrop".Split(' ');
 static readonly Dictionary<string,string> allowed=new Dictionary<string,string>{
 {"gpu","vulkan direct3d12"},{"renderer","hardware software"},{"fullscreen_mode",""},{"aspect","4:3 16:9 16:10 21:9 32:9 auto"},{"supersampling","native native-direct 1 2 3 4"},{"draw_distance","-2 -1 0 1 2"},{"draw_mode","0 1 2"}};
 public static readonly string[] Tools={"Kitware.CMake","Git.Git","Ninja-build.Ninja","Python.Python.3.12","Microsoft.VCRedist.2015+.x64","Microsoft.VisualStudio.Locator"};
 public static readonly string[] Exes={"cmake.exe","git.exe","ninja.exe","python.exe"};
 public static string Hash(string f){using(var stream=File.OpenRead(f))using(var sha=SHA256.Create())return BitConverter.ToString(sha.ComputeHash(stream)).Replace("-","");}
 public static bool Match(string f,string hash){try{return Hash(f)==hash;}catch{return false;}}
 public static bool X64(string path){try{using(var bin=new BinaryReader(File.OpenRead(path))){
 if(bin.ReadUInt16()!=0x5a4d)return false;bin.BaseStream.Position=60;var offset=bin.ReadUInt32();if(offset>bin.BaseStream.Length-6)return false;
 bin.BaseStream.Position=offset;return bin.ReadUInt32()==0x4550 && bin.ReadUInt16()==0x8664;}}catch{return false;}}
 public static string MissingVC(Func<string,bool> exists){return String.Join(", ",VC.Where(x=>!exists(x)));}
 public static string VcMissing(){return MissingVC(x=>File.Exists(Path.Combine(Release,x))?X64(Path.Combine(Release,x)):X64(Path.Combine(Environment.SystemDirectory,x)));}
 public static string Find(string exe){
 string paths=Environment.GetEnvironmentVariable("PATH",EnvironmentVariableTarget.Machine)+";"+Environment.GetEnvironmentVariable("PATH",EnvironmentVariableTarget.User)+";"+Environment.GetEnvironmentVariable("PATH");
 foreach(string entry in paths.Split(';'))try{
 string d=Environment.ExpandEnvironmentVariables(entry.Trim().Trim('"'));
 if(!Path.IsPathRooted(d)||d.StartsWith(@"\\")||d.EndsWith(@"\WindowsApps",StringComparison.OrdinalIgnoreCase))continue;
 string f=Path.Combine(d,exe);if(File.Exists(f))return f;}catch{}
 return "";
 }
 public static bool Present(int n){
 if(n==5)return File.Exists(Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFilesX86),@"Microsoft Visual Studio\Installer\vswhere.exe")) || Find("vswhere.exe").Length>0;
 if(n==4)return VcMissing().Length==0;
 var path=Find(Exes[n]);if(path.Length==0)return false;
 if(n==0)return File.Exists(Path.Combine(Path.GetDirectoryName(path),"ctest.exe"));
 return true;
 }
 public static string Package(int id){if(id<0||id>=Tools.Length)throw new InvalidOperationException();return "install --exact --id "+Tools[id]+" --source winget --interactive";}
 public static string Device(string query,string key){
 try{using(var search=new ManagementObjectSearcher(query))using(var res=search.Get()){
 return string.Join("  •  ",res.Cast<ManagementObject>().Select(x=>Convert.ToString(x[key]).Trim()).Where(s=>s.Length>0).Distinct());}}catch{return "Non détecté";}
 }
 public static int Recommend(string gpu,double ram){
 var g=(gpu??"").ToLowerInvariant();
 bool low=g.Contains("uhd graphics")||g.Contains("iris")||g.Contains("hd graphics")||g.Contains("vega")||g.Contains("radeon(tm) graphics")||g.Contains("basic display");
 bool hybrid=g.Contains("•")||g.Contains("\n");
 if(ram<=8||hybrid||low||String.IsNullOrWhiteSpace(g)||g.Contains("non détecté"))return 1;
 return 2;
 }
 public static double RAM(){
 double bytes;return double.TryParse(Device("SELECT TotalPhysicalMemory FROM Win32_ComputerSystem","TotalPhysicalMemory"),out bytes)?Math.Round(bytes/1073741824):0;
 }
 public static string Machines(){
 var cpu=Device("SELECT Name FROM Win32_Processor","Name");var gpu=Device("SELECT Name FROM Win32_VideoController","Name");
 double gb=RAM();string amount=gb>0?gb+" Go":"RAM inconnue";
 int screens=WF.Screen.AllScreens.Length;
 return cpu+"   /   "+amount+"   /   "+screens+(screens==1?" écran":" écrans")+"\n"+gpu;
 }
 public static string[] ReadIni(string path){
 var f=new FileInfo(path);if(!f.Exists||f.Length>1024*1024||(f.Attributes&FileAttributes.ReparsePoint)!=0)throw new IOException("Profil absent, redirigé ou trop volumineux.");
 var a=File.ReadAllLines(path,new UTF8Encoding(false,true));if(a.Any(l=>l.Contains('\0')))throw new IOException("Profil illisible.");
 return a;}
 static string Key(string line){int i=line.IndexOf('=');return i>0?line.Substring(0,i):"";}
 static Dictionary<string,string> Values(IEnumerable<string> lines){var d=new Dictionary<string,string>();foreach(var l in lines){var k=Key(l);if(keys.Contains(k))d[k]=l.Substring(k.Length+1);}return d;}
 static string[] Combine(IEnumerable<string> lines,Dictionary<string,string> d){return lines.Where(l=>!keys.Contains(Key(l))).Concat(keys.Where(d.ContainsKey).Select(k=>k+"="+d[k])).ToArray();}
 static string B(bool v){return v?"1":"0";}
 public static string[] Profile(int mode,string[] old,bool qa){
 if(mode<0||mode>4)throw new ArgumentOutOfRangeException();
 bool safe=mode==0||mode==4, mid=mode==2||mode==3,hi=mode==3;
 var d=keys.ToDictionary(k=>k,k=>"0");
 d["magpie_mode"]="original";
 d["gpu"]=mode==4?"vulkan":"direct3d12"; d["renderer"]="hardware";d["fullscreen_mode"]="";d["aspect"]=hi?"":"16:9";
 d["fullscreen"]=B(hi); d["draw_distance_chosen"]="1"; d["draw_distance"]=hi?"2":mid?"1":"0";
 // An enhanced preset must not silently re-enable a disabled native output.
 string savedHdr;
 d["hdr10"]=B(hi && Values(old).TryGetValue("hdr10",out savedHdr) && savedHdr=="1");
 d["sun_shadows"]=d["sky_light"]=B(hi);
 d["interpolate"]=d["glass_reflections"]=d["scenery_3d"]=d["cars_near_model"]=B(mid);
 d["supersampling"]=mid?"native-direct":"1"; d["glass_cabin"]=mid?"80":"0"; d["glass_opacity"]="50";
 string[] bare={"language=fr","mute=1","volume=0","music_volume=0","skip_launcher=0","show_fps=1"};
 var output=Combine((safe||old.Length==0)?bare:old,d).Where(l=>Key(l)!="rom" && Key(l)!="rtx_dynamic_vibrance" && Key(l)!="skip_launcher" && !l.StartsWith("player_enabled=")).ToList();
 output.RemoveAll(l=>Key(l)=="language");output.Add("language="+Language);
 output.Add("rom="+Zip);output.Add("rtx_dynamic_vibrance=0");output.Add("skip_launcher=0");output.Add("player_enabled=0");
 if(qa){output.RemoveAll(l=>new[]{"mute","volume","music_volume","fullscreen"}.Contains(Key(l)));output.AddRange(new[]{"mute=1","volume=0","music_volume=0","fullscreen=0"});}
 return output.ToArray();
 }
 public static void ReplaceVideo(string dest,string source,bool restoring){
 var old=ReadIni(dest);if(!old.Any(l=>Key(l)=="rom"))throw new IOException("Profil d’origine incomplet. Modification annulée.");
 var video=Values(ReadIni(source));if(video.Count==0)throw new IOException("Aucune donnée vidéo à restaurer.");
 if(!restoring){
 if(!video.ContainsKey("gpu")||!video.ContainsKey("renderer")||!video.ContainsKey("fullscreen")||!video.ContainsKey("hdr10"))throw new IOException("Réglages vidéo incomplets.");
 foreach(var k in keys){string value;if(!video.TryGetValue(k,out value))continue;
 if(k=="fullscreen_mode"){video[k]="";continue;}
 if(k=="magpie_mode"&&(value=="original"||value=="quality"||value=="performance"))continue;
 if(k=="magpie_vibrance"||k=="glass_cabin"||k=="glass_opacity"){int n;if(int.TryParse(value,out n)&&n>=0&&n<=100)continue;}
 else if(k=="aspect"&&value=="")continue;
 else if((allowed.ContainsKey(k)?allowed[k]:"0 1").Split(' ').Contains(value))continue;
 throw new IOException("Valeur vidéo non reconnue pour "+k+". Aucun changement.");
 }}
 string tmp=dest+"."+Guid.NewGuid().ToString("N")+".tmp"; string backup=dest+".avant-outils-"+DateTime.UtcNow.ToString("yyyyMMdd-HHmmss-fffffff")+".bak";
 try{File.WriteAllLines(tmp,Combine(old,video),new UTF8Encoding(false));File.Replace(tmp,dest,backup);}finally{if(File.Exists(tmp))File.Delete(tmp);}
 }
 public static string LastBackup(string ini){return Directory.GetFiles(Path.GetDirectoryName(ini),Path.GetFileName(ini)+".avant-outils-*.bak").OrderByDescending(x=>x).FirstOrDefault();}
 public static bool Busy(){var procs=Process.GetProcessesByName("daytona").Concat(Process.GetProcessesByName(DriverDv.Alias)).ToArray();foreach(var process in procs)process.Dispose();return procs.Length>0;}
 public static ProcessStartInfo Prepare(int mode,bool qa,out string file){
 if(!Match(Game,Expected))throw new IOException("Exécutable absent ou différent de la dernière compilation. Aucune modification.");
 if(!File.Exists(Zip))throw new IOException("Archive arcade introuvable dans cette copie.");
 string id=(qa?"qa-assistance-":"assistance-")+Guid.NewGuid().ToString("N").Substring(0,14);
 string dir=Path.Combine(Pref,"daytona-"+id);Directory.CreateDirectory(dir);file=Path.Combine(dir,"launcher.ini");
 string[] old={};if(mode>0&&mode<4)try{old=ReadIni(MainIni);}catch(IOException){}catch(UnauthorizedAccessException){}catch(DecoderFallbackException){}
 File.WriteAllLines(file,Profile(mode,old,qa),new UTF8Encoding(false));
 string size=mode==0||mode==4?"960x540":mode==1?"1280x720":"1440x810";
 string args="--direct-solo --rom \""+Zip+"\" --profile "+id+" --gpu "+(mode==4?"vulkan":"direct3d12")+" --window "+size;
 var psi=new ProcessStartInfo(Game,args){WorkingDirectory=Release,UseShellExecute=false,CreateNoWindow=true};
 psi.EnvironmentVariables["M2_NIGHTONA"]="0";psi.EnvironmentVariables["M2_HOME_ATTRACT"]="0";
 psi.EnvironmentVariables.Remove("SDL_GPU_DRIVER");
 if(qa){psi.EnvironmentVariables["SDL_AUDIO_DRIVER"]="dummy";psi.EnvironmentVariables["SDL_WINDOW_ACTIVATE_WHEN_SHOWN"]="0";psi.Arguments+=" --capture-home \""+Path.Combine(dir,"accueil.bmp")+"\"";psi.RedirectStandardError=true;psi.RedirectStandardOutput=true;}
 return psi;
 }
 // A local baseline, never a vendor signature. Read only known relative names.
 public static readonly string Checker=Path.Combine(Release,"Daytona-CheckUpdate.exe");
 static Dictionary<string,string> Manifest(){
    try {
        return File.ReadAllLines(Path.Combine(Home,"installed.sha256"))
            .Select(line=>line.Split('|')).ToDictionary(p=>p[0],p=>p[1]);
    }catch{return new Dictionary<string,string>();}
 }
 public static string Reference(string name){
    string hash;
    return Manifest().TryGetValue(name,out hash)?hash:"";
 }
 public static bool Healthy(string status){return !String.IsNullOrEmpty(status) && !status.Contains("\n");}
 public static string Integrity(){
    var entries=Manifest();
    var names=new List<string>{"daytona.exe","Daytona-CheckUpdate.exe","Daytona-DualScreen.exe",
        "scripts/nvidia_vibrance.py","scripts/setup_courses.py","scripts/add_courses.py"};
    if(entries.ContainsKey("courses/reborn_courses.inc")||Directory.Exists(Path.Combine(Release,"courses"))){
        names.Add("courses/reborn_courses.inc");
        for(int i=3;i<=7;i++)foreach(var part in new[]{"program","main_data","copro_data","polygons","textures"})
            names.Add("courses/cs"+i+"/"+part+".bin");
    }
    var bad=new List<string>();
    foreach(var key in names){
        string value;
        string path=Path.Combine(key.StartsWith("scripts/")?Root:Release,key);
        if(!entries.TryGetValue(key,out value)||!Match(path,value))bad.Add(key);
    }
    return (names.Count-bad.Count)+" / "+names.Count+(bad.Count==0?"":"\n"+String.Join(", ",bad));
 }
}
