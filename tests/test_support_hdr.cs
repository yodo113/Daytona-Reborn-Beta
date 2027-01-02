// Build with the assistance sources and /main:HdrChecks. Only disposable
// settings are written. Close Daytona for the profile-edit portion.
using System;
using System.IO;
using System.Linq;
using System.Text;
class HdrChecks {
    static void Check(bool result,string name) { if(!result)throw new Exception(name); }
    static void Main(){
        Check(HdrSnapshot.ActiveMode(2)==true && HdrSnapshot.ActiveMode(1)==false &&
            HdrSnapshot.ActiveMode(0)==false && HdrSnapshot.ActiveMode(7)==null,"HDR/WCG/SDR");
        Check(HdrSnapshot.AutoPolicy("SwapEffectUpgradeEnable=1;AutoHDREnable=1;")==true &&
            HdrSnapshot.AutoPolicy("AutoHDREnable=0")==false && HdrSnapshot.AutoPolicy("")==null &&
            HdrSnapshot.AutoPolicy("fooAutoHDREnable=1;")==null,"Auto HDR");
        const string mag="daytona: Magpie pid=444 input=50% fullscreen=1 grade=50\n";
        Check(HdrSnapshot.Presenter(mag)==444 && HdrSnapshot.Presenter(mag+"daytona: Magpie exited")==0 &&
            HdrSnapshot.Presenter(mag+"daytona: Magpie request=1")==0 &&
            HdrSnapshot.Presenter(mag+"daytona: Magpie pid=445 input=50%")==445,"current Magpie PID");
        var sample=new HdrSnapshot{Auto=true,Saved=true,Native=true,Rtx=true};
        Check(sample.Confirmed==0,"no live game");
        sample.Live=true;
        Check(sample.Confirmed==2,"two signals");
        sample.Rtx=null;
        Check(sample.Confirmed==1,"uncertain overlay");
        sample.Native=false;
        Check(sample.Confirmed==0,"Auto HDR policy not counted");
        Check(HdrSnapshot.Output("active output HDR10_ST2084\nactive output SDR")==false &&
            HdrSnapshot.Output("active output SDR\nactive output HDR10_ST2084")==true &&
            HdrSnapshot.Output("display HDR on")==null,"last reading");
        Check(HdrSnapshot.Session("daytona: hdr-profile pid=621 saved=0 cli=1\r\n")==621,"session");
        Check(Core.Profile(3,new[]{"hdr10=0"},false).Contains("hdr10=0"),"high respects SDR");
        Check(Core.Profile(3,new[]{"hdr10=1"},false).Contains("hdr10=1"),"high respects HDR");
        Check(Core.Profile(0,new[]{"hdr10=1"},false).Contains("hdr10=0"),"safe");
        Check(Lex.Table["hdrGuide"].Length==11,"translations");
        var s=HdrSnapshot.Read(Core.MainIni,false);
        Console.WriteLine("Screen {0}, global Auto HDR {1}, saved {2}, live {3}",String.Join(", ",s.Displays),s.Auto,s.Saved,s.Live);
        if(Core.Busy()){Console.WriteLine("Read-only checks passed, busy");return;}
        string dir=Path.Combine(Path.GetTempPath(),"daytona-check-"+Guid.NewGuid().ToString("N"));
        Directory.CreateDirectory(dir);
        try{
            string file=Path.Combine(dir,"launcher.ini");
            const string original="rom=é.local\r\nhdr10=1\r\nlanguage=fr\nhdr10=1\nvolume=0.42\nmagpie_vibrance=50\n";
            File.WriteAllText(file,original,new UTF8Encoding(false));
            try {HdrSnapshot.Disable(file,"stale");throw new Exception("stale");}catch(IOException){}
            Check(File.ReadAllText(file)==original,"do not overwrite");
            HdrSnapshot.Disable(file,Core.Hash(file));
            Check(File.ReadAllText(file)==original.Replace("hdr10=1","hdr10=0"),"only change hdr10");
            Check(File.ReadAllText(Core.LastBackup(file))==original,"backup");
            Core.ReplaceVideo(file,Core.LastBackup(file),true);
            Check(HdrSnapshot.SavedValue(Core.ReadIni(file))==true,"undo");
            Console.WriteLine("All HDR checks passed");
        }finally{Directory.Delete(dir,true);}
    }
}
