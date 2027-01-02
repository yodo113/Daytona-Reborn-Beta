#pragma once
#include <chrono>
namespace magic_light {
using namespace app;
using Scene=std::vector<rt::GeoPoly>;
inline bool owner(const rt::GeoPoly& p) {
 return p.window==1&&!p.mobile_key.slot&&p.mobile_key.part==0x7d68&&p.object_focus_x>1;
}
inline bool panel(const rt::GeoPoly& p){
 return owner(p) && p.local_texture>=31 && p.local_texture<=94 && p.local_solid_palette==1+garage::Body;
}
struct Plane { float n[3]{},area{},xyz[3]{}; };
inline Plane getPlane(const rt::GeoPoly& p){
 Plane r{};
 if(p.source_num_vertices<3||p.source_num_vertices>4)return r;
 const auto& v=p.source_v;
 for(int i=0;i<p.source_num_vertices;i++){
   int next=(i+1)%p.source_num_vertices;
   for(int j=0;j<3;j++){
     const int a=(j+1)%3,b=(j+2)%3;
     r.xyz[j]+=v[i][j];
     r.n[j]+=v[i][a]*v[next][b]-v[i][b]*v[next][a];
   }
 }
 float length=std::sqrt(r.n[0]*r.n[0]+r.n[1]*r.n[1]+r.n[2]*r.n[2]);
 if(!(length>1e-5f))return {};
 r.area=length*.5f;
 for(int j=0;j<3;j++){r.xyz[j]/=p.source_num_vertices;r.n[j]/=length;}
 return r;
}
#include "transfer.h"
