using System;
using System.IO;
using System.Diagnostics;
using System.Linq;
using System.Threading.Tasks;
using System.Windows.Controls;
static class DriverDv {
 public const string Alias="daytona-reborn-dv-0184";
 public static readonly string Game=Path.Combine(Core.Release,Alias+".exe");
 static readonly string Tool=Path.Combine(Core.Home,"Daytona-DV.exe");
 const string Expected="C7BB0919EF35BD5C72078843B787921616E1F71F289E22F16A06AC5BE30EEFD6";
 public static bool Fits(string model){return model!=null && model.IndexOf("NVIDIA",StringComparison.OrdinalIgnoreCase)>=0 && model.IndexOf("RTX",StringComparison.OrdinalIgnoreCase)>=0;}
 public static bool IsCopy(){return Core.Match(Game,Core.Expected) && (File.GetAttributes(Game)&FileAttributes.ReparsePoint)==0;}
 public static int Call(string verb){
  try{
   bool read=verb=="status";
   if(!read && (Core.Busy() || !new[]{"install","on","off","remove"}.Contains(verb)))return 0;
   if(!Core.Match(Tool,Expected))return 0;
   if(verb=="install"||verb=="on"){
    if(!Core.Match(Core.Game,Core.Expected))return 0;
    if(!File.Exists(Game))File.Copy(Core.Game,Game,false);
    if(!IsCopy())return 0;
   }
   if(!read && Core.Busy())return 0;
   var psi=new ProcessStartInfo(Tool,verb){WorkingDirectory=Core.Home,UseShellExecute=false,CreateNoWindow=true};
   using(var p=Process.Start(psi)){
    if(!p.WaitForExit(12000))return 0;
    return (p.ExitCode>=10 && p.ExitCode<=12)?p.ExitCode:0;
   }
  }catch{return 0;}
 }
 public static int Read(Health h){
  return File.Exists(Tool) && h!=null && h.Cards.Any(c=>Fits(c.Model)) ? Call("status") : -1;
 }
 public static string SelectGame(int code){return code==12 && IsCopy()?Game:Core.Game;}
}
partial class Assist {
 int dvState=-1;
 void DrawDV(){
  if(dvState<0)return;
  string key=dvState==10?"dvAdd":dvState==11?"dvOn":"dvOff";
  string state=dvState==10?"dvNone":dvState==11?"dvInactive":dvState==12?"dvActive":"check";
  bool ok=dvState>=10;
  Heading("NVIDIA   ·   "+T("experimental").ToUpperInvariant());
  Row(T("dvHead"),T("dvDesc"),T(state),ok?Btn(T(key),()=>ChangeDV(key),dvState==10):null,!ok);
  if(dvState==11)Row("Daytona Reborn",T("dvRemoveInfo"),"",Btn(T("dvRemove"),()=>ChangeDV("dvRemove")));
  if(!ok)Note(T("dvConflict"));
 }
 void ChangeDV(string key){
  if(active||scanning||!loaded||probing){StatusNow();return;}
  if(Core.Busy()){Msg(T("run"),true);return;}
  string cmd=key=="dvAdd"?"install":key=="dvOn"?"on":key=="dvOff"?"off":"remove";
  int before=cmd=="install"?10:cmd=="off"?12:11;
  int after=cmd=="remove"?10:cmd=="off"?11:12;
  if(dvState!=before)return;
  string detail=cmd=="remove"?T("dvRemoveInfo"):cmd=="install"?T("dvInstall"):T(key)+" · RTX Dynamic Vibrance";
  if(!Confirm(T("dvHead")+"\n\n"+detail+"\n\n"+T("dvDesc")+"\n\n"+T("warnNv")+"\n\n"+T("source")+" · NVAPI / Open NVIDIA App · 62d2da9a\n"+T("experimental")+" · "+DriverDv.Alias+".exe\n\n"+T(key)))return;
  if(Core.Busy()||scanning||active||probing)return;
  scanning=true;StatusNow();
  Task.Run(()=>{
   int result=DriverDv.Call("status")==before ? DriverDv.Call(cmd) : 0;
   int observed=DriverDv.Call("status");
   Dispatcher.BeginInvoke(new Action(()=>{
    scanning=false;dvState=observed;Draw();
    bool ok=result==after&&observed==after;
    Msg(ok?T("done")+" · RTX Dynamic Vibrance":T("dvConflict"),!ok);
   }));
  });
 }
}
