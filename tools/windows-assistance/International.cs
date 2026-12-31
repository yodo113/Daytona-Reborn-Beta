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

static class Lex {
 public static readonly string[] Codes="en fr de es pt it ru zh ja ko ar".Split(' ');
 public static readonly string Setting=Path.Combine(Environment.GetFolderPath(Environment.SpecialFolder.LocalApplicationData),@"Daytona Reborn\Assistance\language.txt");
 public static readonly Dictionary<string,string[]> Table=new Dictionary<string,string[]>();
 public static IEnumerable<string[]> Data(string name){
 using(var f=new StreamReader(Assembly.GetExecutingAssembly().GetManifestResourceStream(name),Encoding.UTF8)){
 string s;while((s=f.ReadLine())!=null)if(s.Trim().Length>0)yield return s.Split('|');}}
 static Lex(){foreach(var row in Data("locales.txt")){
 if(row.Length!=Codes.Length+1||row.Any(x=>String.IsNullOrWhiteSpace(x)))throw new InvalidDataException(row[0]);
 Table.Add(row[0],row.Skip(1).ToArray());}}
 public static int Read(string file){
 try{if(new FileInfo(file).Length>32)return 0;return Math.Max(0,Array.IndexOf(Codes,File.ReadAllText(file).Trim()));}catch{return 0;}}
 public static void Save(string file,int index){
 Directory.CreateDirectory(Path.GetDirectoryName(file));
 string tmp=file+"."+Guid.NewGuid().ToString("N")+".tmp";
 try{File.WriteAllText(tmp,Codes[index],new UTF8Encoding(false));if(File.Exists(file))File.Replace(tmp,file,null);else File.Move(tmp,file);}
 finally{if(File.Exists(tmp))File.Delete(tmp);}}
}
class Card {
 public string Model,Version;
 public static readonly string[][] Evidence=Lex.Data("drivers.tsv").ToArray();
 public static List<Card> Scan(){
 var cards=new List<Card>();
 try{using(var query=new ManagementObjectSearcher("SELECT Name,DriverVersion FROM Win32_VideoController"))
 using(var results=query.Get())foreach(ManagementObject item in results){
 cards.Add(new Card{Model=Convert.ToString(item["Name"]).Trim(),Version=Convert.ToString(item["DriverVersion"]).Trim()});}}catch{}
 return cards;
 }
 public string Vendor(){
 string s=Model.ToUpperInvariant();
 if(s.Contains("NVIDIA"))return "https://www.nvidia.com/en-us/drivers/";
 if(s.Contains("AMD")||s.Contains("RADEON"))return "https://www.amd.com/en/support/download/drivers.html";
 if(s.Contains("INTEL"))return "https://www.intel.com/content/www/us/en/download-center/home.html";
 return null;}
 public string[] Record(string build){return Evidence.FirstOrDefault(r=>r.Length==7&&Model.Equals(r[0],StringComparison.OrdinalIgnoreCase)&&r[1]==build&&r[2]==Version);}
}
class Health {
 public string Cpu,Build,Files,Missing;
 public bool[] Present,Library;
 public bool Laptop,Zip;
 public double Ram;
 public int Screens;
 public List<Card> Cards;
 public static readonly string[] Modules={"d3d12.dll","dxgi.dll","vulkan-1.dll"};
 static string Wmi(string q,string k){var s=Core.Device(q,k);return s=="Non détecté"||s==""?"—":s;}
 public static Health Read(){
 return new Health{Cpu=Wmi("SELECT Name FROM Win32_Processor","Name"),Build=Wmi("SELECT BuildNumber FROM Win32_OperatingSystem","BuildNumber"),
 Laptop=Wmi("SELECT PCSystemType FROM Win32_ComputerSystem","PCSystemType")=="2",Ram=Core.RAM(),Screens=WF.Screen.AllScreens.Length,
 Cards=Card.Scan(),Zip=File.Exists(Core.Zip),Files=Core.Integrity(),Missing=Core.VcMissing(),
 Present=Enumerable.Range(0,Core.Tools.Length).Select(Core.Present).ToArray(),Library=Modules.Select(x=>Core.X64(Path.Combine(Environment.SystemDirectory,x))).ToArray()};}
 public static string LogPath(string ini){return Path.Combine(Path.GetDirectoryName(ini),"daytona.log");}
 public static string Summary(string s){
 var signals=new List<string>();
 foreach(string line in s.ToLowerInvariant().Split('\n')){
 if(line.Contains("gpu driver direct3d12"))signals.Add("Direct3D 12");
 if(line.Contains("gpu driver vulkan"))signals.Add("Vulkan");
 if(line.Contains("dxr scene unavailable:"))signals.Add("⚠ DXR");
 if(line.Contains("sdl_creategpushader:")||line.Contains("no supported shader format")||line.Contains("shader compilation failed")||line.Contains("sdl_creategpushader failed"))signals.Add("⚠ Shader");
 if(line.Contains("sdl_creategpugraphicspipeline:")||line.Contains("shadow pipelines:")||line.Contains("sdl_creategpugraphicspipeline failed"))signals.Add("⚠ Pipeline");
 if(line.Contains("sdl_creategputexture:")||line.Contains("sdl_creategputexture failed"))signals.Add("⚠ Texture / upload");
 if((line.Contains("swapchain")||line.Contains("present")||line.Contains("submit"))&&(line.Contains("failed")||line.Contains("error")||line.Contains("swapchain:")||line.Contains("daytona: submit:")))signals.Add("⚠ Swapchain / Present");
 if(line.Contains("sdl_gpu setup:")||line.Contains("sdl_creategpudevice failed"))signals.Add("⚠ SDL GPU");
 }
 return String.Join("   ·   ",signals.Distinct());}
 public static bool[] Flags(string text){
 bool hdr=false,shadow=false,glass=false;
 foreach(string row in text.ToLowerInvariant().Split('\n')){
 if(row.Contains("active output "))hdr=row.Contains("active output hdr10_st2084");
 if(row.Contains("restoring sdr"))hdr=false;
 if(row.Contains("dxr scene on ("))shadow=row.Contains("shadows on");
 if(row.Contains("dxr scene unavailable:"))shadow=false;
 if(row.Contains("rear glass pipeline ready ("))glass=true;
 }
 return new[]{hdr,shadow,glass};
 }
 public static string Log(string file){return Info(file,false);}
 public static string Details(string file){return Info(file,true);}
 static string Info(string file,bool detail){
 try{using(var f=new FileStream(LogPath(file),FileMode.Open,FileAccess.Read,FileShare.ReadWrite|FileShare.Delete)){
 using(var r=new StreamReader(f)){var a=new char[524288];int n=r.ReadBlock(a,0,a.Length);var s=new string(a,0,n);
 if(!r.EndOfStream){f.Seek(-524288,SeekOrigin.End);r.DiscardBufferedData();s+="\n"+r.ReadToEnd();}
 if(detail){var flags=Flags(s);return String.Join("   ·   ",new[]{"HDR10","DXR","Rear glass"}.Where((x,i)=>flags[i]));}
 return Summary(s);}}}catch(FileNotFoundException){return "";}catch(DirectoryNotFoundException){return "";}catch{return "⚠ daytona.log";}}
}
