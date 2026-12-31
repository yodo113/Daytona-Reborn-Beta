using System;
using System.IO;
using System.Linq;
using System.Text;
using System.Text.RegularExpressions;
using Octokit;
using PeNet;
static class SupportProbe {
 const string Repo="yodo113/Daytona-Reborn-Beta";
 static int Lookup(string token){
 string[] known={"SDL_CreateGPUTexture","Vulkan","SDL_CreateGPUShader","SDL_CreateGPUGraphicsPipeline","swapchain","ctest","split screen","Micro stutter","Update","Ray Tracing","Dynamic Vibrance","black screen","shadow"};
 if(!known.Contains(token))return 3;
 var client=new GitHubClient(new ProductHeaderValue("Daytona-Reborn-Support","0.18.4-preview"));
 var q=new SearchIssuesRequest("\""+token+"\" repo:"+Repo+" is:issue in:title,body,comments"){PerPage=5};
 var matches=client.Search.SearchIssues(q).GetAwaiter().GetResult();
 foreach(var hit in matches.Items){
 if(hit.Number<=0||!string.Equals(hit.HtmlUrl,"https://github.com/"+Repo+"/issues/"+hit.Number,StringComparison.OrdinalIgnoreCase))continue;
 Console.WriteLine(hit.Number);
 }
 return 0;
 }
 static int Inspect(string file){
 if(Path.GetFileName(file)!="daytona.exe"||!File.Exists(file)||new FileInfo(file).Length>350000000)return 4;
 var pe=new PeFile(file);
 if(!pe.Is64Bit||pe.ImportedFunctions==null)return 5;
 foreach(var name in pe.ImportedFunctions.Select(x=>x.DLL).Distinct(StringComparer.OrdinalIgnoreCase))
 if(Regex.IsMatch(name,@"^[A-Za-z0-9_+.-]+\.dll$",RegexOptions.IgnoreCase))Console.WriteLine("IN "+name);
 if(pe.ImageDelayImportDescriptor!=null)Console.WriteLine("DELAY_TABLE");
 return 0;
 }
 static int Main(string[] args){
 try{Console.OutputEncoding=new UTF8Encoding(false);
 if(args.Length!=2)return 2;
 if(args[0]=="--imports")return Inspect(args[1]);
 if(args[0]=="--issues")return Lookup(args[1]);
 return 3;}catch(Exception e){Console.Error.WriteLine(e.GetType().Name);return 6;}
 }
}
