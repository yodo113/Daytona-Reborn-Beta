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

using System.Text.RegularExpressions;
using System.Globalization;
using System.Web.Script.Serialization;
class Support {
 public const string Project="https://github.com/yodo113/Daytona-Reborn-Beta";
 public const string PMWeb="https://github.com/GameTechDev/PresentMon/releases";
 public const string DXWeb="https://github.com/sawickiap/D3d12info/releases/tag/v3.22.0";
 public const string VCWeb="https://learn.microsoft.com/en-us/cpp/windows/latest-supported-vc-redist";
 public static readonly string VK=Path.Combine(Environment.SystemDirectory,"vulkaninfo.exe");
 public static readonly string PM=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.ProgramFiles),@"Intel\PresentMon\PresentMonConsoleApplication\PresentMon-2.6.0-x64.exe");
 public static readonly string DX=Path.Combine(Core.Home,@"D3d12info\D3d12info.exe");
 static readonly string Helper=Path.Combine(Core.Home,@"Probe\Support-Probe.exe");
 public static readonly string[] Allowed={"SDL_CreateGPUTexture","Vulkan","SDL_CreateGPUShader","SDL_CreateGPUGraphicsPipeline","swapchain","ctest","split screen","Micro stutter","Update","Ray Tracing","Dynamic Vibrance","black screen","shadow"};
 public string[] Imports=new string[0], Bad=new string[0];
 public bool Loaded,HasDX,HasVK,HasPM,HasProbe;
 public string LastLog="";
 public static bool Verified(string dir){
 try{
 var files=Lex.Data("tools.sha256").Where(r=>r.Length==2 && r[0].StartsWith(dir+"\\",StringComparison.OrdinalIgnoreCase)).ToList();
 if(files.Count<3)return false;
 string folder=Path.Combine(Core.Home,dir);
 var actual=Directory.GetFiles(folder,"*",SearchOption.AllDirectories).Where(f=>new[]{".exe",".dll",".config"}.Contains(Path.GetExtension(f).ToLowerInvariant())).ToArray();
 return actual.Length==files.Count(t=>!t[0].EndsWith(".txt"))&&files.All(t=>Core.Match(Path.Combine(Core.Home,t[0]),t[1]));
 }catch{return false;}
 }
 const string DxDigest="24EC3D1E24451145B3E414DC904C06325D8E6BB70C5C81C19F68E9DBAE6FF8B2";
 const int DxLength=5235483;
 public static bool HasDxFolder(){return Directory.Exists(Path.GetDirectoryName(DX));}
 // Only the explicit install action reaches the network. Never execute during import.
 public static bool InstallDX(){
 var request=(System.Net.HttpWebRequest)System.Net.WebRequest.Create(
     "https://github.com/sawickiap/D3d12info/releases/download/v3.22.0/D3d12info.zip");
 request.UserAgent="Daytona-Reborn/0.18.7";
 request.Timeout=30000;request.ReadWriteTimeout=30000;
 using(var response=(System.Net.HttpWebResponse)request.GetResponse()){
 if(response.ResponseUri.Scheme!="https" || response.StatusCode!=System.Net.HttpStatusCode.OK)throw new InvalidDataException();
 using(var input=response.GetResponseStream())return ImportDX(input);
 }}
 public static bool ImportDX(Stream input){
 var data=new byte[DxLength];
 int count=0;
 while(count<data.Length){
 int n=input.Read(data,count,data.Length-count);
 if(n==0)throw new EndOfStreamException();
 count+=n;
 }
 if(input.ReadByte()!=-1)throw new InvalidDataException();
 using(var sha=SHA256.Create())
 if(BitConverter.ToString(sha.ComputeHash(data)).Replace("-","")!=DxDigest)throw new InvalidDataException();
 var target=Path.GetDirectoryName(DX);
 if(HasDxFolder())throw new IOException("Existing D3d12info directory");
 var tmp=Path.Combine(Core.Home,".dx-"+Guid.NewGuid().ToString("N"));
 Directory.CreateDirectory(tmp);
 try{
 using(var archive=new System.IO.Compression.ZipArchive(new MemoryStream(data,false),System.IO.Compression.ZipArchiveMode.Read)){
 foreach(var row in Lex.Data("tools.sha256").Where(r=>r.Length==2&&r[0].StartsWith("D3d12info\\",StringComparison.Ordinal))){
 var path=Path.GetFullPath(Path.Combine(tmp,row[0].Substring("D3d12info\\".Length)));
 if(!path.StartsWith(tmp+"\\",StringComparison.OrdinalIgnoreCase))throw new InvalidDataException();
 var entry=archive.GetEntry(row[0].Replace('\\','/'));
 if(entry==null||entry.Length>8388608)throw new InvalidDataException();
 Directory.CreateDirectory(Path.GetDirectoryName(path));
 using(var reader=entry.Open())using(var dest=File.Open(path,FileMode.CreateNew,FileAccess.Write))reader.CopyTo(dest);
 if(!Core.Match(path,row[1]))throw new InvalidDataException();
 }
 }
 Directory.Move(tmp,target);
 }finally{if(Directory.Exists(tmp))Directory.Delete(tmp,true);}
 if(!Verified("D3d12info"))throw new InvalidDataException();
 return true;
 }
 public static bool SystemTool(string tool){
 if(tool==PM)return Core.Match(PM,"B2A706BC6AD475749E3B7E3409263AA1E6906D45BDCF993F6DBC0F660188F1AF");
 if(tool==VK)return Core.Match(VK,"ABBE62AB2BDEE71B076125119557E26C22F07ED143C952696CD2F40DB3FBBB6D");
 return false;}
 static string Run(string exe,string args,int ms){
 bool trusted=exe==Helper?Verified("Probe"):exe==DX?Verified("D3d12info"):SystemTool(exe);
 if(!trusted)throw new InvalidDataException("unverified");
 var psi=new ProcessStartInfo(exe,args){WorkingDirectory=Path.GetDirectoryName(exe),UseShellExecute=false,CreateNoWindow=true,
 RedirectStandardOutput=true,RedirectStandardError=true,RedirectStandardInput=true,StandardOutputEncoding=Encoding.UTF8};
 using(var child=Process.Start(psi)){
 child.StandardInput.Close();
 var stdout=child.StandardOutput.ReadToEndAsync();var stderr=child.StandardError.ReadToEndAsync();
 if(!child.WaitForExit(ms)){try{child.Kill();child.WaitForExit(1500);}catch{}throw new TimeoutException();}
 if(!Task.WaitAll(new Task[]{stdout,stderr},2000))throw new TimeoutException();
 if(child.ExitCode!=0)throw new InvalidOperationException("exit "+child.ExitCode);
 return stdout.Result;
 }}
 static string[] Lines(string s){return s.Split(new[]{'\n','\r'},StringSplitOptions.RemoveEmptyEntries);}
 public static string[] Missing(string[] imports,Func<string,bool> found){
 return imports.Where(x=>!Regex.IsMatch(x,@"^(api|ext)-ms-",RegexOptions.IgnoreCase)&&!found(x)).ToArray();}
 static bool Dll(string name){
 string local=Path.Combine(Core.Release,name),system=Path.Combine(Environment.SystemDirectory,name);
 return Core.X64(File.Exists(local)?local:system);
 }
 public static Support Read(){
 var item=new Support();
 item.LastLog=Health.Log(Core.MainIni);
 item.HasDX=Verified("D3d12info");item.HasProbe=Verified("Probe");
 item.HasVK=SystemTool(VK);item.HasPM=SystemTool(PM);
 if(!item.HasProbe||!Core.Match(Core.Game,Core.Expected))return item;
 try{
 var rows=Lines(Run(Helper,"--imports \""+Core.Game+"\"",5000));
 item.Imports=rows.Where(x=>Regex.IsMatch(x,@"^IN [A-Za-z0-9_+.-]+\.[Dd][Ll][Ll]$")).Select(x=>x.Substring(3)).ToArray();
 item.Bad=Missing(item.Imports,Dll);item.Loaded=item.Imports.Length>0;
 }catch{}
 return item;
 }
 public string Token(string log){
 if(log.Contains("Texture"))return Allowed[0];
 if(log.Contains("Shader"))return Allowed[2];
 if(log.Contains("Pipeline"))return Allowed[3];
 if(log.Contains("Swapchain"))return Allowed[4];
 if(log.Contains("⚠ DXR"))return "Ray Tracing";
 if(log.Contains("⚠ SDL GPU"))return "black screen";
 return "Vulkan";
 }
 public static int[] Issues(string keyword){
 if(!Allowed.Contains(keyword))throw new ArgumentException();
 string data=Run(Helper,"--issues \""+keyword+"\"",12500);
 return Lines(data).Where(x=>Regex.IsMatch(x,"^[1-9][0-9]{0,7}$")).Select(int.Parse).Distinct().Take(5).ToArray();
 }
 public static string[] Vulkan(){
 var rows=Lines(Run(VK,"--summary",10000));
 var result=new List<string>();string api="",name="",driver="",type="";
 foreach(string line in rows.Concat(new[]{"GPU999:"})){
 if(Regex.IsMatch(line.Trim(),@"^GPU\d+:")){
 if(name.Length>0 && type!="PHYSICAL_DEVICE_TYPE_CPU")result.Add(name+"  ·  Vulkan "+api+"  ·  "+driver);
 api=name=driver=type="";continue;}
 var split=line.Split(new[]{'='},2);if(split.Length!=2)continue;
 string v=split[1].Trim();switch(split[0].Trim()){case "apiVersion":api=v;break;case "deviceName":name=v;break;case "driverInfo":driver=v;break;case "deviceType":type=v;break;}
 }
 return result.ToArray();
 }
 static string Item(Dictionary<string,object> record,string key,string value){
 object b,c;
 if(record.TryGetValue(key,out b)&&b is Dictionary<string,object>&&((Dictionary<string,object>)b).TryGetValue(value,out c))return Convert.ToString(c,CultureInfo.InvariantCulture);
 return "";
 }
 public static string[] DirectX(){return DxSummary(Run(DX,"--JSON --MinimizeJson --AllAdapters",15000));}
 public static string[] DxSummary(string data){
 var js=new JavaScriptSerializer{MaxJsonLength=8000000};
 var map=js.Deserialize<Dictionary<string,object>>(data);
 var result=new List<string>();
 foreach(var dev in ((System.Collections.IEnumerable)map["Adapters"]).Cast<Dictionary<string,object>>()){
 var desc=Item(dev,"DXGI_ADAPTER_DESC3","Description");
 if(desc==""||desc.IndexOf("Microsoft Basic Render",StringComparison.OrdinalIgnoreCase)>=0||Item(dev,"DXGI_ADAPTER_DESC3","VendorId")=="5140")continue;
 int sm,fl,rt;
 if(!int.TryParse(Item(dev,"D3D12_FEATURE_DATA_FEATURE_LEVELS","MaxSupportedFeatureLevel"),out fl)||fl==0)continue;
 int.TryParse(Item(dev,"D3D12_FEATURE_DATA_SHADER_MODEL","HighestShaderModel"),out sm);
 var has=int.TryParse(Item(dev,"D3D12_FEATURE_DATA_D3D12_OPTIONS5","RaytracingTier"),out rt);
 result.Add(desc+"  ·  FL "+(fl>>12)+"."+((fl>>8)&15)+"  ·  Shader Model "+(sm==0?"?":(sm>>4)+"."+(sm&15))+"  ·  DXR "+(has?(rt==0?"—":rt/10+"."+rt%10):"?"));
 }
 return result.ToArray();
 }
 public static int SingleGame(){
 var pids=new List<int>();
 foreach(var proc in Process.GetProcessesByName("daytona").Concat(Process.GetProcessesByName(DriverDv.Alias))){
 using(proc){try{if(String.Equals(proc.MainModule.FileName,Core.Game,StringComparison.OrdinalIgnoreCase)||(String.Equals(proc.MainModule.FileName,DriverDv.Game,StringComparison.OrdinalIgnoreCase)&&DriverDv.IsCopy()))pids.Add(proc.Id);}catch{}}
 }
 return pids.Count==1?pids[0]:0;
 }
 public static string PmArgs(int pid,int seconds){
 if(pid<1||seconds<1||seconds>10)throw new ArgumentException();
 return "--process_id "+pid+" --no_track_input --no_console_stats --output_stdout --v2_metrics --timed "+seconds+" --terminate_after_timed --terminate_on_proc_exit --session_name DaytonaCheck"+Guid.NewGuid().ToString("N").Substring(0,10);
 }
 public static string Monitor(int pid,int seconds){
 if(pid==0||SingleGame()!=pid||!Core.Match(Core.Game,Core.Expected))throw new InvalidOperationException();
 return Times(Run(PM,PmArgs(pid,seconds),seconds*1000+8500),pid);
 }
 public static string Times(string csv,int pid){
 var lines=Lines(csv);int index=Array.FindIndex(lines,l=>l.Contains("DisplayedTime")&&l.Contains("ProcessID"));
 if(index<0)return "";
 var cols=lines[index].Split(',').Select(x=>x.Trim()).ToList();
 int proc=cols.IndexOf("ProcessID"),chain=cols.IndexOf("SwapChainAddress"),time=cols.IndexOf("DisplayedTime");
 if(proc<0||time<0||chain<0)return "";
 var streams=new Dictionary<string,List<double>>();
 foreach(var l in lines.Skip(index+1)){
 string[] v=l.Split(',');double val;
 if(v.Length!=cols.Count||v[proc].Trim()!=pid.ToString()||!double.TryParse(v[time],NumberStyles.Float,CultureInfo.InvariantCulture,out val)||val<=0||double.IsInfinity(val)||double.IsNaN(val))continue;
 if(!streams.ContainsKey(v[chain]))streams.Add(v[chain],new List<double>());
 streams[v[chain]].Add(val);
 }
 var samples=streams.Values.OrderByDescending(s=>s.Count).FirstOrDefault();
 if(samples==null||samples.Count<10)return "";
 samples.Sort();
 return String.Format(CultureInfo.CurrentCulture,"N = {0}   ·   P50 {1:F2} ms   ·   P95 {2:F2} ms",samples.Count,samples[(int)Math.Ceiling(.5*samples.Count)-1],samples[(int)Math.Ceiling(.95*samples.Count)-1]);
 }

}
