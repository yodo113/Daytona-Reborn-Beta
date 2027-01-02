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
partial class Assist : Window {
 static SolidColorBrush Col(string s){return (SolidColorBrush)new BrushConverter().ConvertFromString("#"+s);}
 static string ink="0A1C40",white="F6FAFF",blue="133568",gold="FFDB41",muted="BFD2F3",green="65F1CE";
 ScrollViewer view;WrapPanel Nav=new WrapPanel(); StackPanel List=new StackPanel();
 TextBlock Hw,Status;int tab,suggest;bool active,scanning;string file,readyHash,baseHash,gpu="";
 int lang;Health health;bool loaded{get{return health!=null;}} string T(string key){return Lex.Table[key][lang];}
 readonly bool demo;
 TextBlock Text(string t,double size,string color,bool bold=false){return new TextBlock{Text=t,FontSize=size,TextWrapping=TextWrapping.Wrap,Foreground=Col(color),FontWeight=bold?FontWeights.Bold:FontWeights.Normal,VerticalAlignment=VerticalAlignment.Center};}
 Button Btn(string t,Action fn,bool bright=false){
 var b=new Button{Content=t,MinHeight=36,MinWidth=106,FontSize=14,FontWeight=FontWeights.SemiBold,Cursor=System.Windows.Input.Cursors.Hand,Foreground=Col(bright?ink:white),Background=Col(bright?gold:blue),Padding=new Thickness(15,7,15,7),Margin=new Thickness(0,0,8,0),BorderThickness=new Thickness(0)};
 var tpl=new ControlTemplate(typeof(Button));var box=new FrameworkElementFactory(typeof(Border));box.SetValue(Border.CornerRadiusProperty,new CornerRadius(7));box.SetValue(Border.BackgroundProperty,new TemplateBindingExtension(Control.BackgroundProperty));box.SetValue(Border.PaddingProperty,new TemplateBindingExtension(Control.PaddingProperty));var c=new FrameworkElementFactory(typeof(ContentPresenter));c.SetValue(FrameworkElement.HorizontalAlignmentProperty,HorizontalAlignment.Center);c.SetValue(FrameworkElement.VerticalAlignmentProperty,VerticalAlignment.Center);box.AppendChild(c);tpl.VisualTree=box;b.Template=tpl;
 b.MouseEnter+=(s,e)=>b.Background=Col(bright?"FFEE96":"2355A3");b.MouseLeave+=(s,e)=>b.Background=Col(bright?gold:blue);
 b.IsKeyboardFocusedChanged+=(s,e)=>b.Background=Col(b.IsKeyboardFocused?(bright?"FFF5BE":"315EAB"):(bright?gold:blue));
 b.Click+=(s,e)=>Guard(fn);return b;
 }
 void Guard(Action fn){try{if(!demo)fn();}catch(Exception e){Msg(T("failed")+" · "+e.GetType().Name,true);}}
 void Msg(string s,bool bad=false){Status.Text=s;Status.Foreground=Col(bad?"FFB597":green);}
 static void Put(DockPanel p,UIElement c,Dock d){DockPanel.SetDock(c,d);p.Children.Add(c);}
 void Row(string title,string desc,string state,Button act=null,bool warn=false){
 var row=new DockPanel{LastChildFill=true};
 if(act!=null){act.VerticalAlignment=VerticalAlignment.Center;Put(row,act,Dock.Right);}
 if(state!=""){var st=Text(state,13,warn?gold:green,true);st.Width=132;st.TextAlignment=TextAlignment.Right;st.Margin=new Thickness(10,0,14,0);Put(row,st,Dock.Right);}
 var stack=new StackPanel{VerticalAlignment=VerticalAlignment.Center};
 stack.Children.Add(Text(title,16,white,true));var d=Text(desc,13.5,muted);d.Margin=new Thickness(0,3,0,0);stack.Children.Add(d);row.Children.Add(stack);
 List.Children.Add(new Border{Child=row,CornerRadius=new CornerRadius(9),Background=Col("102748"),Padding=new Thickness(15,9,7,9),BorderBrush=Col("244573"),BorderThickness=new Thickness(1),Margin=new Thickness(0,0,0,7)});
 }
 void Heading(string t){var h=Text(t,12,"91BCFF",true);h.Margin=new Thickness(1,6,0,8);List.Children.Add(h);}

 static Image Flag(string code){
 var g=new DrawingGroup();using(var dc=g.Open()){
 Action<string,double,double,double,double> rect=(color,x,y,w,h)=>dc.DrawRectangle(Col(color),null,new Rect(x,y,w,h));
 Action<string,double,double,double> dot=(color,x,y,r)=>dc.DrawEllipse(Col(color),null,new Point(x,y),r,r);
 Action<string,string,string> rows=(x,y,z)=>{rect(x,0,0,30,20);rect(y,0,6.66,30,6.68);rect(z,0,13.33,30,6.67);};
 string paper="FFFFFF",red="CF2338",black="161A24";
 rect(paper,0,0,30,20);
 switch(code){
 case "fr":case "it":rect(code=="fr"?"003E9A":"009345",0,0,10,20);rect(red,20,0,10,20);break;
 case "de":rows(black,"DE0000","FFCE00");break;
 case "ru":rows(paper,"0039A6","D52B1E");break;
 case "es":rect("B81523",0,0,30,20);rect("FFC400",0,5,30,10);break;
 case "ar":rows("00732F",paper,black);rect("F51C21",0,0,7.5,20);break;
 case "en":
 for(int i=0;i<13;i+=2)rect("B22234",0,20.0*i/13,30,20.0/13);
 rect("32366E",0,0,13,10.77);
 for(int i=0;i<5;i++)for(int j=0;j<5-i%2;j++)dot(paper,1.4+2.55*j+i%2*1.24,1.3+i*2,.55);break;
 case "pt":
 rect("009739",0,0,30,20);dc.DrawGeometry(Col("FEDD00"),null,Geometry.Parse("M2.2,10 L15,1.6 27.8,10 15,18.4 Z"));
 dot("002776",15,10,5);dc.DrawGeometry(null,new Pen(Brushes.White,1),Geometry.Parse("M10.4,9 Q15,8 19.6,11.5"));break;
 case "ja":dot("BC002D",15,10,6);break;
 case "zh":
 rect("DE2910",0,0,30,20);dc.DrawGeometry(Col("FFDE00"),null,Geometry.Parse("M5,2 L5.8,4.2 8,4.2 6.2,5.5 6.9,7.7 5,6.3 3.1,7.7 3.8,5.5 2,4.2 4.2,4.2 Z"));
 dot("FFDE00",10,2,.9);dot("FFDE00",12,4,.9);dot("FFDE00",12,7,.9);dot("FFDE00",10,9,.9);break;
 case "ko":
 dc.PushTransform(new RotateTransform(33.69,15,10));dot("0047A0",15,10,5);
 dc.DrawGeometry(Col(red),null,Geometry.Parse("M10,10 A5,5 0 0 1 20,10 Z"));dot(red,12.5,10,2.5);dot("0047A0",17.5,10,2.5);dc.Pop();
 int[] bars={7,2,5,0};for(int i=0;i<4;i++){
 dc.PushTransform(new RotateTransform(new double[]{-146.31,-33.69,146.31,33.69}[i],15,10));
 for(int b=0;b<3;b++){double u=22.2+b*1.28;rect(black,u,7.5,.88,5);if((bars[i]&(1<<b))==0)rect(paper,u,9.5,.88,1);}
 dc.Pop();}break;
 }
 }
 g.Freeze();return new Image{Source=new DrawingImage(g),Width=24,Height=16,Stretch=Stretch.Fill,Margin=new Thickness(0,0,5,0)};
 }

 readonly string[] Tabs={"start","compat","gfx","drivers"};
 readonly string[] ToolNames={"CMake + CTest","Git","Ninja","Python","Microsoft Visual C++ x64","vswhere"};
 readonly string[] Roles={"cmake","git","ninja","python","dll","locate"};
 readonly string[] Sources={"https://cmake.org/","https://gitforwindows.org/","https://github.com/ninja-build/ninja","https://www.python.org/","https://learn.microsoft.com/cpp/windows/latest-supported-vc-redist","https://github.com/microsoft/vswhere"};
 const string CapsWeb="https://vulkan.gpuinfo.org/download.php",CapsGit="https://github.com/SaschaWillems/VulkanCapsViewer";
 public Assist(bool mock=false){
 demo=mock;FontFamily=new FontFamily("Segoe UI");Background=Col("081733");Width=Math.Min(1130,SystemParameters.WorkArea.Width-15);Height=Math.Min(865,SystemParameters.WorkArea.Height-15);
 MinHeight=438;MinWidth=630;WindowStartupLocation=WindowStartupLocation.CenterScreen;
 Build(mock?0:Lex.Read(Lex.Setting));if(!demo)Loaded+=(s,e)=>Scan();
 }

 ComboBox chooser;
 string preference=Lex.Setting;
 class Locale {public string Name{get;set;} public ImageSource Symbol{get;set;} public override string ToString(){return Name;}}
 const string PickerXaml=@"<ControlTemplate TargetType='ComboBox' xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation' xmlns:x='http://schemas.microsoft.com/winfx/2006/xaml'>
 <Grid>
 <ToggleButton x:Name='OpenButton' Focusable='False' ClickMode='Press' IsChecked='{Binding IsDropDownOpen,RelativeSource={RelativeSource TemplatedParent},Mode=TwoWay}'>
 <ToggleButton.Template><ControlTemplate TargetType='ToggleButton'>
 <Border x:Name='Surface' CornerRadius='7' Background='#E3EDFC' BorderBrush='#91A7CE' BorderThickness='1'>
 <Path Margin='0,0,13,0' VerticalAlignment='Center' HorizontalAlignment='Right' Fill='#112850' Data='M0,0 L10,0 5,6 Z'/>
 </Border>
 <ControlTemplate.Triggers>
 <Trigger Property='IsMouseOver' Value='True'><Setter TargetName='Surface' Property='Background' Value='#D1E3FF'/></Trigger>
 <Trigger Property='IsChecked' Value='True'><Setter TargetName='Surface' Property='Background' Value='#FFDD46'/></Trigger>
 </ControlTemplate.Triggers></ControlTemplate></ToggleButton.Template>
 </ToggleButton>
 <ContentPresenter Margin='11,0,30,0' VerticalAlignment='Center' IsHitTestVisible='False' Content='{TemplateBinding SelectionBoxItem}' ContentTemplate='{TemplateBinding SelectionBoxItemTemplate}'/>
 <Popup x:Name='PART_Popup' Placement='Bottom' VerticalOffset='4' AllowsTransparency='True' Focusable='False' IsOpen='{Binding IsDropDownOpen,RelativeSource={RelativeSource TemplatedParent},Mode=TwoWay}'>
 <Border x:Name='PopBody' CornerRadius='7' Background='#F6FAFF' BorderBrush='#7995C0' BorderThickness='1' Padding='4' Width='{TemplateBinding ActualWidth}' MaxHeight='{TemplateBinding MaxDropDownHeight}'>
 <ScrollViewer VerticalScrollBarVisibility='Auto' HorizontalScrollBarVisibility='Disabled' CanContentScroll='True'>
 <ItemsPresenter KeyboardNavigation.DirectionalNavigation='Contained'/>
 </ScrollViewer></Border></Popup>
 </Grid>
 <ControlTemplate.Triggers><Trigger Property='IsKeyboardFocusWithin' Value='True'><Setter TargetName='OpenButton' Property='Effect'><Setter.Value><DropShadowEffect ShadowDepth='0' BlurRadius='5' Color='#426FC8'/></Setter.Value></Setter></Trigger></ControlTemplate.Triggers>
 </ControlTemplate>";
 const string EntryXaml=@"<DataTemplate xmlns='http://schemas.microsoft.com/winfx/2006/xaml/presentation'>
 <StackPanel Orientation='Horizontal' FlowDirection='LeftToRight' Height='25'>
 <Image Source='{Binding Symbol}' Stretch='Fill' Width='26' Height='17' Margin='0,0,9,0'/>
 <TextBlock Text='{Binding Name}' Foreground='#0A1C40' FontSize='14' FontWeight='SemiBold' VerticalAlignment='Center'/>
 </StackPanel></DataTemplate>";
 static readonly DataTemplate Entry=(DataTemplate)System.Windows.Markup.XamlReader.Parse(EntryXaml);
 static readonly ControlTemplate Picker=(ControlTemplate)System.Windows.Markup.XamlReader.Parse(PickerXaml);
 ComboBox Selector(){
 var c=new ComboBox{Template=Picker,ItemTemplate=Entry,Width=174,Height=37,MaxDropDownHeight=Math.Min(420,SystemParameters.WorkArea.Height-95),FlowDirection=FlowDirection.LeftToRight,Cursor=System.Windows.Input.Cursors.Hand,ToolTip=T("choice"),IsTextSearchEnabled=true};
 var style=new Style(typeof(ComboBoxItem));style.Setters.Add(new Setter(Control.PaddingProperty,new Thickness(7,3,7,3)));c.ItemContainerStyle=style;
 for(int i=0;i<Lex.Codes.Length;i++)c.Items.Add(new Locale{Name=Lex.Table["name"][i],Symbol=Flag(Lex.Codes[i]).Source});
 c.SelectedIndex=lang;
 System.Windows.Automation.AutomationProperties.SetName(c,T("choice")+" · "+T("name"));
 c.SelectionChanged+=(s,e)=>Dispatcher.BeginInvoke(new Action(()=>{
 if(chooser!=c||c.SelectedIndex<0||c.SelectedIndex==lang)return;
 bool focus=c.IsKeyboardFocusWithin;c.IsDropDownOpen=false;double offset=view.VerticalOffset;
 Choose(c.SelectedIndex);view.ScrollToVerticalOffset(offset);if(focus)chooser.Focus();
 }));
 return c;
 }
 void Choose(int i){Build(i);if(demo&&preference==Lex.Setting)return;try{Lex.Save(preference,i);}catch{Msg(T("failed")+" · language.txt",true);}}
 void Build(int language){
 lang=language;Core.Language=Lex.Codes[lang];Title="Daytona Reborn  ·  "+T("help");
 Nav=new WrapPanel();List=new StackPanel();
 var root=new DockPanel{Background=Col("081733"),FlowDirection=lang==10?FlowDirection.RightToLeft:FlowDirection.LeftToRight};
 var bar=new DockPanel{FlowDirection=FlowDirection.LeftToRight};
 chooser=Selector();Put(bar,chooser,Dock.Right);
 var heading=new StackPanel{VerticalAlignment=VerticalAlignment.Center,Margin=new Thickness(0,0,9,0)};
 var head=Text("DAYTONA  REBORN     /     "+T("help").ToUpperInvariant(),18,ink,true);head.FontStyle=FontStyles.Italic;heading.Children.Add(head);
 heading.Children.Add(Text(T("edition"),12,"485E86",true));bar.Children.Add(heading);
 Put(root,new Border{Background=Col(white),Padding=new Thickness(23,9,23,9),BorderBrush=Col(gold),BorderThickness=new Thickness(0,0,0,4),Child=bar},Dock.Top);
 Hw=Text(T("privacy"),13,muted,true);Hw.Margin=new Thickness(24,12,16,12);Put(root,Hw,Dock.Top);
 Nav.Margin=new Thickness(22,0,12,6);Put(root,Nav,Dock.Top);
 Status=Text("",13.5,green,true);
 var foot=new DockPanel();Put(foot,Btn(T("scan"),Scan),Dock.Right);Status.Margin=new Thickness(0,2,8,2);foot.Children.Add(Status);
 Put(root,new Border{Child=foot,Background=Col("0C2041"),Padding=new Thickness(23,9,12,9)},Dock.Bottom);
 view=new ScrollViewer{Content=List,VerticalScrollBarVisibility=ScrollBarVisibility.Auto,Margin=new Thickness(22,0,14,5)};
 root.Children.Add(view);Content=root;Draw();StatusNow();
 }
 void StatusNow(){
 if(probing){Msg(T("doing"));return;}
 if(active){Msg(T("run"));return;}
 if(!loaded||scanning){Msg(T("busy"));return;}
 if(readyHash!=null){Msg(T("review"));return;}
 if(health.Missing!=""){Msg(T("missing")+" · "+health.Missing,true);return;}
 Msg(onlineUsed ? T("reports") : dxRequested ? "D3d12info   ·   "+T(support!=null&&support.HasDX?"ok":"check") : T("ready")+"   ·   "+T("privacy"));
 }
 void Note(string s){var p=Text(s,13.5,muted);p.Margin=new Thickness(1,3,1,8);List.Children.Add(p);}
 void Draw(){
 Nav.Children.Clear();List.Children.Clear();
 if(loaded){
 gpu=String.Join(" • ",health.Cards.Select(c=>c.Model));suggest=Core.Recommend(gpu,health.Ram);
 Hw.Text=health.Cpu+"    /    "+(health.Ram>0?health.Ram+" GB":"—")+"    /    "+(gpu==""?"GPU —":gpu)+"    /    Windows "+health.Build+"    /    "+T("display")+" "+health.Screens;
 }
 for(int i=0;i<Tabs.Length;i++){int n=i;var b=Btn(T(Tabs[n]),()=>{tab=n;Draw();view.ScrollToTop();if(n==2&&!demo&&loaded&&!scanning&&!hdrReading)RefreshHdr();},tab==i);b.Margin=new Thickness(0,0,7,4);Nav.Children.Add(b);}
 if(tab==0){
 Banner(true);
 Heading(T("safe").ToUpperInvariant()+"    /    \u200E960 × 540   ·   SDR\u200E");
 Row("Direct3D 12",T("safeD"),T("separate"),Btn(T("try"),()=>Launch(0),true));
 Row("Vulkan",T("alt")+" "+T("safeD"),T("separate"),Btn(T("try"),()=>Launch(4)));
 Heading(T("presets").ToUpperInvariant());
 string[] mode={"safe","low","mid","high"};
 for(int m=1;m<=3;m++){int n=m;Row(T(mode[m]),T(mode[m]+"D"),suggest==m?T("suggest"):"",Btn(T("try"),()=>Launch(n),suggest==m));}
 Heading(T("video").ToUpperInvariant());
 var r=new WrapPanel();var apply=Btn(T("apply"),()=>Apply(false),true);apply.IsEnabled=readyHash!=null&&!active;apply.Opacity=apply.IsEnabled?1:.45;r.Children.Add(apply);
 var undo=Btn(T("restore"),()=>Apply(true));undo.IsEnabled=Backup()!=null&&!active;undo.Opacity=undo.IsEnabled?1:.5;r.Children.Add(undo);
 r.Children.Add(Btn(T("normal"),Normal));r.Children.Add(Btn(T("updates"),Updates));foreach(Button b in r.Children)b.Margin=new Thickness(0,0,7,5);List.Children.Add(r);
 Note(T("isolate")+" "+T("default"));
 }else if(!loaded){Note(T("busy"));}
 else if(tab==1)Compatibility();
 else if(tab==2)GraphicsPage();
 else Drivers();
 }

 void Updates(){
    if(active||Core.Busy()){Msg(T("run"),true);return;}
    if(!Core.Match(Core.Checker,Core.Reference("Daytona-CheckUpdate.exe"))){
        Msg(T("check")+"   ·   Daytona-CheckUpdate.exe",true);return;
    }
    using(Process.Start(new ProcessStartInfo(Core.Checker,Lex.Codes[lang]){
        UseShellExecute=false,WorkingDirectory=Core.Release})){}
 }
 void Compatibility(){
 Row("Daytona Reborn",T("updates"),"",Btn(T("updates"),Updates));
 if(hdr!=null)Row("HDR   ·   "+(hdr.Live?T("hdrCount")+"   ·   "+hdr.Confirmed:T("hdrNoData")),
    T("hdrSaved")+"   ·   "+HdrValue(hdr.Saved),"",Btn(T("gfx"),()=>{tab=2;Draw();view.ScrollToTop();RefreshHdr();}),hdr.Confirmed>1);
 DrawDV();
 Troubleshoot();
 Heading(T("local").ToUpperInvariant());
 bool valid=Core.Healthy(health.Files);
 Row("Daytona Reborn   ·   SHA-256",T("files")+"   "+health.Files,valid?"✓":T("check"),Btn(T("report"),Report),!valid);
 Tool(4);
 for(int i=0;i<3;i++){bool ok=health.Library[i];Row(new[]{"Direct3D 12","DXGI","Vulkan"}[i],"System32\\"+Health.Modules[i]+"   ·   x64",T(ok?"ok":"missing"),null,!ok);}
 Row("ROM   ·   "+Path.GetFileName(Core.Zip),T("display")+" "+health.Screens+"   ·   "+T("two"),T(health.Zip?"ok":"missing"),null,!health.Zip);
 Note(T("only"));
 Heading(T("tools").ToUpperInvariant());
 foreach(int i in new[]{0,1,2,3,5})Tool(i);
 Community();
 }
 void Community(){
 Heading(T("community").ToUpperInvariant());
 Row("Vulkan Hardware Capability Viewer",T("caps"),T("experimental"),Btn(T("manual"),()=>Visit(CapsWeb,"Vulkan Hardware Capability Viewer\n"+CapsGit+"\n"+T("untested")+"\n"+T("warning"))),true);
 Note(T("criteria"));
 }
 void Tool(int n){
 bool ok=health.Present[n];string role=n==4?(ok?T("dll"):health.Missing):T(Roles[n]);
 if(n==5)role+="  ·  vswhere.exe";
 var b=Btn(T(ok?"details":"install"),()=>Package(n),!ok&&n==4);
 Row(ToolNames[n],role,T(ok?"ok":"check"),b,!ok);
 }
 HdrSnapshot hdr;
 bool hdrReading;
 bool HasNv(){return health!=null && health.Cards.Any(c=>c.Model.IndexOf("NVIDIA",StringComparison.OrdinalIgnoreCase)>=0);}
 string HdrValue(bool? value){return T(value==true?"hdrOn":value==false?"hdrOff":"check");}
 void DrawHdr(){
    var s=hdr;
    if(s==null){Note(T("busy"));return;}
    var refresh=Btn(T("scan"),RefreshHdr);
    refresh.IsEnabled=!scanning&&!hdrReading;
    var count=s.Live?T("hdrCount")+"   ·   "+s.Confirmed:T("hdrNoData");
    bool alert=s.Confirmed>1;
    Row(count,T("hdrGuide"),hdrReading?T("busy"):s.CheckedAt.ToString("HH:mm:ss"),refresh,alert);
    var displays=s.Displays.Count>0?String.Join("    ",s.Displays):T("check");
    Row("Windows HDR   ·   "+displays,"Auto HDR   ·   "+HdrValue(s.Auto)+"   ·   "+T("hdrPolicy"),"");
    string live=s.Live?"HDR10   ·   "+HdrValue(s.Native):T("hdrNoData");
    if(s.Live && HasNv()){
        string target=s.HasMagpie && s.Rtx.HasValue?(s.ViaMagpie?" (Magpie)":" (Daytona)"):"";
        live+="     /     RTX HDR"+target+"   ·   "+HdrValue(s.Rtx);
    }
    if(s.Forced)live+="\n"+T("hdrForced");
    var btn=!active && !s.Live && s.Fingerprint!=null && s.Saved==true ? Btn(T("hdrCut"),DisableHdr) : null;
    Row("Daytona   ·   "+T("hdrSaved")+"   ·   "+HdrValue(s.Saved),live,"",btn,alert||s.Forced);
    if(alert)Note(T("warnHdr"));
 }
 void RefreshHdr(){
    if(hdrReading||scanning)return;
    bool nv=HasNv();
    hdrReading=true;Draw();
    Task.Run(()=>{
        var snap=HdrSnapshot.Read(Core.MainIni,nv);
        Dispatcher.BeginInvoke(new Action(()=>{hdr=snap;hdrReading=false;Draw();StatusNow();}));
    });
 }
 void DisableHdr(){
    if(active||scanning||hdrReading||Core.Busy()){Msg(T("run"),true);return;}
    if(hdr==null||hdr.Fingerprint==null||hdr.Saved!=true)return;
    string expected=hdr.Fingerprint;
    if(!Confirm(T("hdrCut")+" ?\n\n"+T("hdrConfirm")+"\n\n"+Core.MainIni))return;
    try{HdrSnapshot.Disable(Core.MainIni,expected);}
    catch(IOException){Msg(T("changed"),true);return;}
    readyHash=null;
    hdr=HdrSnapshot.Read(Core.MainIni,false);
    Draw();Msg(T("done")+"   ·   HDR10   ·   "+HdrValue(hdr.Saved));
 }
 void GraphicsPage(){
 Heading(T("gfx").ToUpperInvariant()+"    /    "+T("edition"));
 DrawHdr();
 Row(T("frame"),T("mid")+"   ·   "+T("high"),T("built"));
 Row("RTX Dynamic Vibrance",T("adjust")+" "+T("filter")+" "+T("warnNv"),gpu.IndexOf("nvidia",StringComparison.OrdinalIgnoreCase)>=0?T("check"):"—",null,true);
 Row("DLSS 3 / 4   ·   Frame Generation ×2",T("fg"),T("separate"),null,true);
 Row("DLSS   ·   Super Resolution / Neural Rendering",T("sr"),T("separate"),null,true);
 Row("AMD FSR   /   Intel XeSS",T("need"),T("no"),null,true);
 Note(T("only"));Community();
 }
 void Drivers(){
 Heading(T("driver").ToUpperInvariant()+"   /   Windows "+health.Build);
 if(health.Cards.Count==0)Note(T("unknown"));
 bool hybrid=health.Laptop||health.Cards.Count>1;if(hybrid)Note(T("oem"));
 foreach(var c in health.Cards){
 var rec=c.Record(health.Build);string site=c.Vendor();
 bool match=rec!=null&&!hybrid;
 Row(c.Model+"   ·   "+c.Version,T(match?"keep":"unknown"),T(match?"tested":"check"),site==null?null:Btn(T("vendor"),()=>Visit(site,T("access"))),!match);
 }
 Heading(T("history").ToUpperInvariant());
 var log=Health.Log(file??Core.MainIni);
 Row("daytona.log    /    "+T(file==null?"normal":"separate"),log.Length==0?T("nothing"):log,log.Contains("⚠")?T("check"):"",Btn(T("read"),LogReport),log.Contains("⚠"));
 Note(T("compare"));
 Heading(T("ref").ToUpperInvariant());
 foreach(var r in Card.Evidence)Row(r[0]+"   /   Windows "+r[1]+"   ·   "+r[2]+"  ("+r[3]+")",r[4]+"   ·   "+r[6]+"   ·   "+r[5]+"   ·   0.18.3",T("tested"));
 Note(T("access"));Community();
 }
 void LogReport(){
 string raw=Health.Log(file??Core.MainIni);
 Notice(T("render")+"\n\n"+Health.LogPath(file??Core.MainIni)+"\n\n"+(raw.Length==0?T("nothing"):raw)+"\n"+Evidence()+"\n\n"+T("compare")+"\n\n"+T("filter"));
 Draw();
 }
 void Visit(string url,string message){
 if(url==null||!(url==CapsWeb||url==Support.PMWeb||url==Support.DXWeb||url==Support.VCWeb||(tickets!=null && tickets.Any(n=>n>0&&url==Support.Project+"/issues/"+n))||health.Cards.Any(x=>x.Vendor()==url)))return;
 if(Confirm(message+"\n\n"+url+"\n\n"+T("external")))Process.Start(new ProcessStartInfo(url){UseShellExecute=true});
 }
 string Backup(){try{return Core.LastBackup(Core.MainIni);}catch{return null;}}
 void Scan(){
 if(scanning||active||probing||hdrReading){StatusNow();return;}scanning=true;StatusNow();
 Task.Run(()=>{try{var snapshot=Health.Read();var findings=Support.Read();var color=HdrSnapshot.Read(Core.MainIni,snapshot.Cards.Any(c=>c.Model.IndexOf("NVIDIA",StringComparison.OrdinalIgnoreCase)>=0));int nv=DriverDv.Read(snapshot);Dispatcher.BeginInvoke(new Action(()=>{support=findings;health=snapshot;hdr=color;dvState=nv;dxResults=vkResults=null;query=null;tickets=null;times=null;onlineUsed=dxRequested=false;scanning=false;Draw();StatusNow();}));}
 catch(Exception ex){Dispatcher.BeginInvoke(new Action(()=>{scanning=false;Msg(T("failed")+" · "+ex.GetType().Name,true);}));}});
 }
 bool Dialog(string msg,bool ask){
 if(demo)return false;
 var dialog=new Window{Owner=this,Title="Daytona Reborn   ·   "+T(ask?"warn":"details"),Background=Col("081733"),WindowStartupLocation=WindowStartupLocation.CenterOwner,Width=Math.Min(580,ActualWidth-24),SizeToContent=SizeToContent.Height,ResizeMode=ResizeMode.NoResize,ShowInTaskbar=false,FlowDirection=lang==10?FlowDirection.RightToLeft:FlowDirection.LeftToRight};
 var box=new DockPanel{Margin=new Thickness(20)};var buttons=new WrapPanel{Margin=new Thickness(0,16,0,0)};
 var close=Btn(T(ask?"cancel":"done"),()=>dialog.DialogResult=false);if(!ask)close.Content="OK";
 close.IsCancel=true;close.IsDefault=true;buttons.Children.Add(close);
 if(ask)buttons.Children.Add(Btn(T("yes"),()=>dialog.DialogResult=true,true));
 Put(box,buttons,Dock.Bottom);
 box.Children.Add(new ScrollViewer{Content=Text(msg,15,white),VerticalScrollBarVisibility=ScrollBarVisibility.Auto,MaxHeight=Math.Min(475,SystemParameters.WorkArea.Height-164)});
 dialog.Content=box;dialog.Loaded+=(s,e)=>close.Focus();return dialog.ShowDialog()==true;
 }
 bool Confirm(string msg){return Dialog(msg,true);}
 void Notice(string s){Dialog(s,false);}
 void Report(){
 Notice(Hw.Text+"\n\nSHA-256   ·   "+health.Files+"\n\n"+String.Join("\n",Core.VC.Select(x=>x+"   "+T(health.Missing.Contains(x)?"check":"ok")))+"\n\n"+T("only")+"\n"+T("privacy"));
 }
 void Package(int n){
 if(active||scanning||!loaded||probing){StatusNow();return;}
 string note=ToolNames[n]+"\n"+(n==4?Core.VcMissing():T(Roles[n]))+"\n\n"+T("source")+"   ·   "+Sources[n]+"\nWinGet   ·   "+Core.Tools[n];
 if(n==2||n==5)note+="\n\n"+T("criteria")+"\n"+T("untested");
 if(Core.Present(n)){Notice(note+"\n\n"+T("ok"));return;}
 if(!File.Exists(Core.WinGet)){if(n==4){Visit(Support.VCWeb,note+"\n\n"+T("access"));return;}Notice("WinGet   ·   "+T("missing")+"\n\n"+note);return;}
 if(Core.Busy()){Msg(T("run"),true);return;}
 if(!Confirm(note+"\n\n"+T("warning")+"\n\n"+T("install")+"   "+Core.Tools[n]))return;
 if(Core.Busy()||Core.Present(n)){Scan();return;}
 var psi=new ProcessStartInfo(Core.WinGet,Core.Package(n)){UseShellExecute=false,WorkingDirectory=Environment.SystemDirectory};
 var p=Process.Start(psi);active=true;Msg("WinGet  ·  "+Core.Tools[n]+"…");
 Task.Run(()=>{using(p){p.WaitForExit();int code=p.ExitCode;
 Dispatcher.BeginInvoke(new Action(()=>{active=false;
 if(code==0)Scan();else{Draw();Msg(T("check")+"   ·   WinGet "+code,true);}
 }));}});
 }

 void Launch(int m){
 if(active||Core.Busy()){Msg(T("run"),true);return;}
 if(Core.VcMissing()!=""){tab=1;Draw();Msg("Visual C++ x64   ·   "+T("check"),true);return;}
 if(readyHash!=null&&!Confirm(T("retry")))return;
 string previous,trial;try{previous=File.Exists(Core.MainIni)?Core.Hash(Core.MainIni):null;}catch{previous=null;}
 var psi=Core.Prepare(m,false,out trial);
 var p=Process.Start(psi);file=trial;query=null;tickets=null;times=null;baseHash=previous;
 active=true;readyHash=null;Draw();Msg(T("separate")+"   ·   "+T("isolate"));
 Task.Run(()=>{using(p){p.WaitForExit();var code=p.ExitCode;Dispatcher.BeginInvoke(new Action(()=>Guard(()=>{
 active=false;string data=Health.Log(file);bool video=data.Contains("Direct3D 12")||data.Contains("Vulkan");
 if(code==0&&video&&baseHash!=null&&File.Exists(file))readyHash=Core.Hash(file);
 Draw();Msg(baseHash==null?T("changed"):readyHash!=null?T("review"):T("check")+"   ·   "+T("drivers")+"   /   daytona.log   "+data,readyHash==null);
 })));}});
 }
 void Normal(){
 if(scanning||probing||!loaded){StatusNow();return;}
 if(active||Core.Busy()){Msg(T("run"),true);return;}
 if(!Core.Match(Core.Game,Core.Expected)||!File.Exists(Core.Zip)){Msg(T("check")+"   ·   "+T("compat"),true);return;}
 int current=DriverDv.Read(health);
 if(current!=dvState){dvState=current;Draw();Msg(T("changed"),true);return;}
 string image=DriverDv.SelectGame(current);
 if(current==12&&image!=DriverDv.Game){Msg(T("dvConflict"),true);return;}
 var psi=new ProcessStartInfo(image,"--direct-solo --rom \""+Core.Zip+"\""){UseShellExecute=false,WorkingDirectory=Core.Release};
 using(Process.Start(psi)){}Msg(T("normal"));
 }
 void Apply(bool restore){
 if(active||hdrReading||Core.Busy()){Msg(T("run"),true);return;}
 string src=restore?Backup():file;
 if(src==null||!File.Exists(src)||!File.Exists(Core.MainIni)){Msg(T("changed"),true);return;}
 string old=Core.Hash(Core.MainIni),now=Core.Hash(src);
 if(!restore&&(readyHash!=now||baseHash!=old)){Msg(T("changed"),true);return;}
 string summary=String.Join("   ·   ",Core.ReadIni(src).Where(l=>l.StartsWith("gpu=")||l.StartsWith("fullscreen=")||l.StartsWith("hdr10=")||l.StartsWith("interpolate=")||l.StartsWith("night_mode=")));
 if(!Confirm(T(restore?"restore":"apply")+"\n\n"+summary+"\n\n"+T("confirm")+" "+T("sound")))return;
 if(Core.Busy()||old!=Core.Hash(Core.MainIni)||now!=Core.Hash(src)){Msg(T("changed"),true);return;}
 try{Core.ReplaceVideo(Core.MainIni,src,restore);}catch(IOException){Msg(T("changed"),true);return;}
 readyHash=null;hdr=HdrSnapshot.Read(Core.MainIni,false);Draw();Msg(T("done")+"   ·   "+T("sound"));
 }
 [STAThread] static int Main(){
 try{
 RenderOptions.ProcessRenderMode=System.Windows.Interop.RenderMode.SoftwareOnly;
 var app=new Application();
 var w=new Assist();app.DispatcherUnhandledException+=(s,e)=>{e.Handled=true;w.Msg(w.T("failed")+"   ·   "+e.Exception.GetType().Name,true);};
 return app.Run(w);
 }catch(Exception e){File.WriteAllText(Path.Combine(Core.Home,"erreur-assistance.txt"),e.ToString());return 1;}
 }
}
