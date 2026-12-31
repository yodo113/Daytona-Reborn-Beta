// Daytona Reborn optional per-game driver profile. NVAPI public DRS entry points, RTX DV IDs
// checked against Open NVIDIA App, SettingCatalog.cs 62d2da9ace35.
#include <windows.h>
#include <nvapi.h>
#include <nvapi_interface.h>
#include <filesystem>
#include <iostream>
#include <iomanip>
#include <stdexcept>
#include <cstring>
#include <string>
namespace fs=std::filesystem;
using namespace std;
constexpr wchar_t image[]=L"daytona-reborn-dv-0184.exe";
constexpr wchar_t name[]=L"Daytona Reborn 0.18.4 DV";
constexpr NvU32 enable=0x00980880, intensity=0x00ABAB22, boost=0x00ABAB13;
HMODULE dll;
template<class T> T lookup(const char *n){
 auto qi=(void*(__cdecl*)(unsigned))GetProcAddress(dll,"nvapi_QueryInterface");
 if(qi) for(auto &r:nvapi_interface_table) if(!strcmp(r.func,n)) if(void *p=qi(r.id)) return reinterpret_cast<T>(p);
 throw runtime_error(string("Missing ")+n);
}
#define FN(N) lookup<decltype(&NvAPI_##N)>("NvAPI_" #N)
void check(NvAPI_Status s,const char* site){
 if(s!=NVAPI_OK){cerr<<site<<" error "<<int(s)<<endl;throw runtime_error("NVAPI");}
}
#define OK(N,...) check(FN(N)(__VA_ARGS__),#N)
void require(bool b, const char *msg){ if(!b) throw runtime_error(msg); }
void copyW(NvAPI_UnicodeString &out,const wchar_t *s){
 static_assert(sizeof(out[0])==sizeof(wchar_t));
 require(wcslen(s)<sizeof(out)/2,"length"); memcpy(out,s,2*(wcslen(s)+1));
}
// Same extended DRS signatures as OpenNvidia.Core/Nvapi/NvapiDrs.cs, optional.
using GetRow=NvAPI_Status (__cdecl*)(NvDRSSessionHandle,NvDRSProfileHandle,NvU32,NVDRS_SETTING*,NvU32*);
using SetRow=NvAPI_Status (__cdecl*)(NvDRSSessionHandle,NvDRSProfileHandle,NVDRS_SETTING*,NvU32,NvU32);
template<typename T>T rowApi(unsigned id){
 auto qi=(void*(__cdecl*)(unsigned))GetProcAddress(dll,"nvapi_QueryInterface");
 auto p=qi?qi(id):nullptr;require(p!=nullptr,"unsupported DRS interface");return (T)p;
}
struct Driver{
 Driver(){dll=LoadLibraryExW(L"nvapi64.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);require(dll!=nullptr,"NVIDIA API unavailable");OK(Initialize);}
 ~Driver(){FN(Unload)();FreeLibrary(dll);}
};
struct Session{
 NvDRSSessionHandle s{};
 NvDRSProfileHandle global{},base{},mine{};
 Session(){
  OK(DRS_CreateSession,&s);
  OK(DRS_LoadSettings,s);OK(DRS_GetCurrentGlobalProfile,s,&global);OK(DRS_GetBaseProfile,s,&base);
  NvAPI_UnicodeString u{};copyW(u,name);
  auto status=FN(DRS_FindProfileByName)(s,u,&mine);
  if(status==NVAPI_PROFILE_NOT_FOUND)mine=nullptr;
  else check(status,"find profile");
  auto a=app(image);
  require(a==mine,"unexpected owner of executable/profile");
  if(mine)validate();
 }
 ~Session(){FN(DRS_DestroySession)(s);}
 NvDRSProfileHandle app(const wchar_t* file){
  NvDRSProfileHandle h{};NVDRS_APPLICATION a{};a.version=NVDRS_APPLICATION_VER;
  NvAPI_UnicodeString u{};copyW(u,file);
  auto rc=FN(DRS_FindApplicationByName)(s,u,&h,&a);
  if(rc==NVAPI_EXECUTABLE_NOT_FOUND)return nullptr;
  check(rc,"FindApplicationByName");return h;
 }
 NVDRS_PROFILE info(NvDRSProfileHandle h){
  NVDRS_PROFILE x{};x.version=NVDRS_PROFILE_VER;OK(DRS_GetProfileInfo,s,h,&x);return x;
 }
 void validate(){
  require(mine&&mine!=global&&mine!=base,"unsafe target");
  auto x=info(mine);
  require(!x.isPredefined&&x.numOfApps==1&&!_wcsicmp((wchar_t*)x.profileName,name),"mismatched profile");
  NvU32 n=1;NVDRS_APPLICATION a{};a.version=NVDRS_APPLICATION_VER;
  OK(DRS_EnumApplications,s,mine,0,&n,&a);
  require(n==1&&!a.isPredefined&&!a.launcher[0]&&!a.fileInFolder[0]&&!a.commandLine[0]&&!_wcsicmp((wchar_t*)a.appName,image),"unexpected association");
 }
 int read(NvDRSProfileHandle h,NvU32 k,bool print=false){
  NVDRS_SETTING a{};a.version=NVDRS_SETTING_VER;
  NvU32 r=0; auto rc=rowApi<GetRow>(0xEA99498D)(s,h,k,&a,&r);
  if(rc==NVAPI_SETTING_NOT_FOUND){if(print)cout<<" -";return -1;}
  check(rc,"read setting");
  require(a.settingId==k && a.settingType==NVDRS_DWORD_TYPE,"wrong setting");
  if(print)cout<<" "<<a.u32CurrentValue<<"@"<<(int)a.settingLocation;
  return a.u32CurrentValue;
 }
 void create(){
  require(!mine,"already exists");
  NVDRS_PROFILE x{};x.version=NVDRS_PROFILE_VER;copyW(x.profileName,name);
  OK(DRS_CreateProfile,s,&x,&mine);
  require(mine&&mine!=base&&mine!=global,"target not local");
  NVDRS_APPLICATION a{};a.version=NVDRS_APPLICATION_VER;copyW(a.appName,image);
  OK(DRS_CreateApplication,s,mine,&a);
  validate();
 }
 void set(NvU32 k,NvU32 val){
  validate();require(k==enable&&val<=1,"DV only");
  NVDRS_SETTING a{};a.version=NVDRS_SETTING_VER;a.settingId=k;a.settingType=NVDRS_DWORD_TYPE;a.u32CurrentValue=val;
  check(rowApi<SetRow>(0x8A2CF5F5)(s,mine,&a,0,0),"SetSetting");require(read(mine,k)==val,"pending value mismatch");
 }
};
// State codes 10/11/12 are returned after a fresh read. Omit all driver dumps.
int main(int argc,char **argv)try{
 Driver d;
 string cmd=argc==2?argv[1]:"status";
 if(argc!=2) return 2;
 auto state=[](Session& q)->int{
  if(!q.mine)return 10;
  q.validate();
  int v=q.read(q.mine,enable);
  require(v==0 || v==1,"unexpected value");
  return 11+v;
 };
 int safe[3]{};
 {
  Session q;
  int old=state(q);
  if(cmd=="status")return old;
  int i=0;for(auto k:{enable,intensity,boost})safe[i++]=q.read(q.global,k);
  if(cmd=="install"){
   require(old==10,"profile already present"); q.create();q.set(enable,1);
  }else if(cmd=="on" || cmd=="off"){
   require(old==(cmd=="on"?11:12),"state changed"); q.set(enable,cmd=="on");
  }else if(cmd=="remove"){
   require(old==11,"disable before removal");
   q.validate();
   require(q.info(q.mine).numOfSettings==1,"profile additionally customized");
   NVDRS_SETTING a{};a.version=NVDRS_SETTING_VER;NvU32 r=0;
   check(rowApi<GetRow>(0xEA99498D)(q.s,q.mine,enable,&a,&r),"read");
   require(a.settingLocation==NVDRS_CURRENT_PROFILE_LOCATION && !a.isCurrentPredefined,"not owned");
   OK(DRS_DeleteProfile,q.s,q.mine);
  }else return 2;
  OK(DRS_SaveSettings,q.s);
 }
 Session v;
 int i=0;for(auto k:{enable,intensity,boost})require(safe[i++]==v.read(v.global,k),"global changed");
 int result=state(v);
 require(result==(cmd=="remove"?10:cmd=="off"?11:12),"read-back mismatch");
 return result;
}catch(...){return 2;}
