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

partial class Assist {
 Support support;
 bool probing,onlineUsed,dxRequested;
 string[] dxResults,vkResults;
 string times;
 int[] tickets;
 string query,lookup;
 string LogNow(){return Health.Log(file??Core.MainIni); }
 string Evidence(){var data=Health.Details(file??Core.MainIni);return data.StartsWith("⚠")?"":data.Replace("Rear glass",T("glass")).Replace("DXR",T("cast"));}
 void Jump(int n){tab=n;Draw();view.ScrollToTop();}
 void Banner(bool home){
 if(support==null)return;
 var log=LogNow();
 bool vc=health.Missing.Length>0;
 bool mismatch=!Core.Healthy(health.Files) || !health.Zip || support.Bad.Length>0;
 bool graphics=!health.Library[0]||!health.Library[1]||!health.Library[2];
 bool logged=log.Contains("⚠");
 bool problem=vc||mismatch||graphics||logged;
 if(home&&!problem)return;
 string title="",detail="",button=T("details"); Action next=Report;
 if(vc){title="Visual C++ x64";detail=health.Missing;button=T("install");next=()=>Package(4);}
 else if(mismatch){title=!health.Zip?"ROM   ·   daytona.zip / daytona.7z":"Daytona Reborn   ·   "+health.Files.Split('\n')[0];detail=T("repair");}
 else if(graphics){
 title=String.Join(", ",Health.Modules.Where((x,i)=>!health.Library[i]));
 detail=T("repair")+" "+T("access");button=T("drivers");next=()=>Jump(3);}
 else if(logged&&log=="⚠ daytona.log"){title="daytona.log";detail=T("noData");next=LogReport;}
 else if(logged){
 title="daytona.log   ·   "+log;detail=T("compare");button=T("openTrial");
 int use=log.Contains("Direct3D 12")?4:0;
 next=()=>Launch(use);title+="   →   "+(use==4?"Vulkan":"Direct3D 12");}
 if(problem)Row(title,detail,T("check"),home?Btn(T("solve"),()=>Jump(1),true):Btn(button,next,true),true);
 }
 void RunCheck<TValue>(Func<TValue> test,Action<TValue> success,Action failed){
 if(probing||scanning){Msg(T("doing"));return;}
 probing=true;Msg(T("doing"));
 Task.Run(()=>{
 TValue val=default(TValue);bool passed=false;
 try{val=test();passed=true;}catch{}
 Dispatcher.BeginInvoke(new Action(()=>{
 probing=false;
 Guard(()=>{if(passed)success(val);else failed();
 double old=view.VerticalOffset;Draw();view.ScrollToVerticalOffset(old);
 if(!passed)Msg(T("failed")+"   ·   "+T("check"),true);
 else StatusNow();});
 }));
 });
 }
 static string[] Inspect(bool present,Func<string[]> collect){
 if(!present)return null;try{return collect();}catch{return new string[0];}}
 string GPUInfo(string[] rows,bool valid,string title){
 if(!valid)return T("notverified");
 if(rows==null)return title;
 return rows.Length==0?T("noData"):String.Join("\n",rows);
 }
 void AddDX(){
 if(probing||scanning||support==null||support.HasDX)return;
 if(!Confirm("D3d12info 3.22.0   ·   GitHub   ·   5 MB\n\n"+T("dxGet")+"\n\n"+Support.DXWeb))return;
 dxRequested=true;
 RunCheck(Support.InstallDX,ok=>{support.HasDX=ok;dxResults=null;},()=>{dxResults=null;});
 }
 void Hardware(){
 bool dx=support.HasDX,vk=support.HasVK;
 RunCheck(()=>new[]{Inspect(dx,Support.DirectX),Inspect(vk,Support.Vulkan)},r=>{
 dxResults=r[0];vkResults=r[1];
 },()=>{dxResults=vkResults=new string[0];});
 }
 void Measure(){
 int pid=Support.SingleGame();
 if(pid==0){Notice(T("pmHint"));return;}
 if(!Confirm("PresentMon\n\n"+T("pmHint")+"\n\n"+T("timing")))return;
 times=null;
 RunCheck(()=>Support.Monitor(pid,8),v=>times=v,()=>times="");
 }
 void FindIssues(){
 string term=query;
 if(probing||scanning||!Support.Allowed.Contains(term))return;
 if(!Confirm(T("sendTerm")+"\n\n"+Support.Project+"\n\n"+term))return;
 onlineUsed=true;tickets=null;lookup=term;
 RunCheck(()=>Support.Issues(term),ids=>tickets=ids,()=>tickets=new[]{-1});
 }
 void ShowImports(){
 string[] rows=support.Imports.Select(n=>(support.Bad.Contains(n)?"⚠  ":"    ")+n).ToArray();
 Notice("PeNet   ·   "+T("imports")+"   ·   "+rows.Length+"\n\n"+String.Join("\n",rows)+"\n\n"+T("only"));
 }
 void Troubleshoot(){
 if(support==null)return;
 Heading(T("solve").ToUpperInvariant());Banner(false);
 bool clean=support.Loaded && support.Bad.Length==0;
 Row("PeNet   ·   "+T("imports"),!support.Loaded?T("notverified"):clean?T("found"):String.Join(", ",support.Bad),support.Loaded?support.Imports.Length+" DLL":"—",support.Loaded?Btn(T("details"),ShowImports):null,!clean);
 var info="D3D12Info   ·   VulkanInfo";
 Row(info,T("gpuHint"),"",Btn(T("testGPU"),Hardware,true));
 if(dxResults!=null||!support.HasDX)Row("Direct3D 12",GPUInfo(dxResults,support.HasDX,""),"",!support.HasDX?(Support.HasDxFolder()?Btn(T("manual"),()=>Visit(Support.DXWeb,T("warning"))):Btn(T("install"),AddDX)):null);
 if(vkResults!=null||!support.HasVK)Row("Vulkan",GPUInfo(vkResults,support.HasVK,""),"",!support.HasVK?Btn(T("drivers"),()=>Jump(3)):null);
 string timing=times==null?T("pmHint"):times.Length==0?T("noData")+"   ·   "+T("pmHint"):times+"\n"+T("timing");
 Row("PresentMon",support.HasPM?timing:T("notverified"),"",support.HasPM?Btn(T("measure"),Measure):Btn(T("manual"),()=>Visit(Support.PMWeb,T("warning"))));
 string log=LogNow();
 string evidence=Evidence();
 if(evidence.Length>0)Note(T("render")+"   ·   "+evidence);
 if(query==null)query=support.Token(log);
 Row("daytona.log   ·   "+T("history"),log==""?T("nothing"):log,"",Btn(T("read"),LogReport));
 Heading("GITHUB   /   DAYTONA REBORN BETA   ·   OCTOKIT");
 if(support.HasProbe){
 var bar=new WrapPanel{Margin=new Thickness(0,0,0,6)};
 var box=new ComboBox{Template=(ControlTemplate)System.Windows.Markup.XamlReader.Parse(PickerXaml),Width=254,MinHeight=36,FontSize=14,IsEditable=false,ItemsSource=Support.Allowed,SelectedItem=query,Padding=new Thickness(8,6,4,5),Margin=new Thickness(0,0,10,4),FlowDirection=FlowDirection.LeftToRight};
 System.Windows.Automation.AutomationProperties.SetName(box,T("find"));
 box.SelectionChanged+=(s,e)=>{if(box.SelectedItem!=null)query=(string)box.SelectedItem;};
 bar.Children.Add(box);bar.Children.Add(Btn(T("find"),FindIssues));List.Children.Add(bar);
 if(tickets!=null){
 Note(lookup+"   ·   "+(tickets.Length==0?T("nothing"):tickets[0]<0?T("failed"):T("reports")));
 var hits=new WrapPanel();
 foreach(int hit in tickets.Where(i=>i>0)){int index=hit;hits.Children.Add(Btn("#"+index,()=>Visit(Support.Project+"/issues/"+index,T("reports"))));}
 List.Children.Add(hits);}
 }else Note(T("notverified"));
 }
}
