#pragma once
// All masks are inferred from the driver's own decoded Magic 21 atlas at
// selection time. The disk file, UVs, damaged mesh and the scene stay untouched.
namespace magic_paint {
using namespace app::garage;
struct C {
 float r,g,b;
 C operator+(C a) const {return {r+a.r,g+a.g,b+a.b};}
 C operator*(float t) const {return {r*t,g*t,b*t};}
};
inline C unpack(uint32_t t){return {float(t&255),float(t>>8&255),float(t>>16&255)};}
inline uint32_t pack(C a){
 auto byte=[](float x){return uint32_t(std::clamp(x+.5f,0.f,255.f));};
 return 0xff000000u|byte(a.r)|(byte(a.g)<<8)|(byte(a.b)<<16);
}
inline float smooth(float lo,float hi,float v){
 float t=std::clamp((v-lo)/(hi-lo),0.f,1.f);return t*t*(3.f-2.f*t);
}
inline C mix(C a,C b,float t){return a*(1.f-t)+b*t;}
struct Map{int slot,x,y,w,h;};
constexpr Map roof[]={{28,0,0,32,88},{46,32,0,56,88},{6,88,0,32,88}};
constexpr Map trunk[]={{19,0,0,32,24},{39,32,0,64,24},{11,96,0,32,24},
                       {13,0,24,32,32},{48,32,24,64,32},{44,96,24,32,32}};
constexpr Map hood[]={{37,0,0,32,48},{47,32,0,56,48},{42,88,0,32,48},
                      {25,0,48,32,72},{45,32,48,56,72},{29,88,48,32,72}};
// Magic, right rear deck. The single blue-channel spike on the outside
// edge seeds a white fleck in the spline. Require original neighbourhood
// agreement before substituting paint, including in the side-logo mask.
inline uint32_t deckSample(const Tile& tile, int id, int x, int y) {
    const size_t at=size_t(y)*tile.w+x;
    const auto pixel=tile.pixels[at];
    if(id==44 && tile.w==32 && tile.h==32 && x==31 && y==13 && pixel==0xffc57b20u){
        const auto left=tile.pixels[at-1];
        if(left==0xff087b20u && left==tile.pixels[at-32] && left==tile.pixels[at+32])
            return left;
    }
    return pixel;
}

struct Ink {float black,white,red,orange,yellow;C base;};
inline Ink decode(C c,int zone){
 // Separate ink and keyline from paint, retaining the green shading sweep.
 const float chroma=c.r-c.g;
 float green=std::clamp((c.g-c.b)/116.f,0.f,1.f)*std::clamp((c.g-c.r)/63.f,0.f,1.f);
 float black=std::clamp(1.f-std::max({c.r,c.g,c.b})/250.f,0.f,1.f)*(1-green);
 float white=std::clamp((c.b-23.f)/226.f,0.f,1.f);
 const float warm=std::clamp(chroma/195.f,0.f,1.f);
 float orange=0,yellow=0,red=warm;
 if(zone==2 && c.r>90.f && c.r>c.b+30.f){
   float solid=std::clamp((c.r-c.b)/193.f,0.f,1.f);
   yellow=solid*std::clamp((c.g-143.f)/70.f,0.f,1.f);
   red=solid*std::clamp(1.f-c.g/142.f,0.f,1.f);
   orange=std::max(0.f,solid-red-yellow);
 }
 if(zone==0)black=0;
 if(zone==1)red=0;
 return {black,white,red,orange,yellow,green>.82f?c:C{54,154,32}};
}
struct Field {
 int w,h;
 std::vector<Ink> data;
 Field(int width,int height):w(width),h(height),data(w*h){}
 C at(float x,float y,int zone) const {
    int xx=int(std::floor(x)),yy=int(std::floor(y));
    float dx=x-xx,dy=y-yy;
    auto spline=[](float f,float* v){
       float a=1.f-f;
       v[0]=a*a*a/6.f;v[1]=(4.f-6.f*f*f+3.f*f*f*f)/6.f;
       v[2]=(4.f-6.f*a*a+3.f*a*a*a)/6.f;v[3]=f*f*f/6.f;
    };
    float wx[4],wy[4];spline(dx,wx);spline(dy,wy);
    Ink sum{};
    for(int i=0;i<4;i++){
       auto line=&data[std::clamp(yy+i-1,0,h-1)*w];
       for(int j=0;j<4;j++){
          const auto &s=line[std::clamp(xx+j-1,0,w-1)];float u=wx[j]*wy[i];
          sum.base=sum.base+s.base*u;
          sum.black+=s.black*u;sum.white+=s.white*u;sum.red+=s.red*u;
          sum.orange+=s.orange*u;sum.yellow+=s.yellow*u;
       }
    }
    // Recover ink contours in a common coordinate system before splitting
    // back into panels. Narrow ramps retain subpixel coverage at native size.
    if(zone==3){
       float val=smooth(.354f,.657f,sum.black);
       return {val,val,val};
    }
    C c=sum.base;
    if(zone==2){
       // A transition between two star colors must stay on the star.
       const float alpha=smooth(.29f,.60f,sum.red+sum.orange+sum.yellow);
       const float a=sum.red*sum.red,b=sum.orange*sum.orange,d=sum.yellow*sum.yellow;
       const C star=(C{213,0,32}*a+C{255,139,57}*b+C{255,213,0}*d)*(1.f/std::max(.00001f,a+b+d));
       c=mix(c,star,alpha);
    }
    float band=sum.white+.88f*(sum.black+(zone==0?sum.red:0.f));
    c=mix(c,{252,253,252},smooth(.305f,.585f,band));
    if(zone==0)c=mix(c,{213,0,31},smooth(.345f,.665f,sum.red));
    else c=mix(c,{0,0,0},smooth(.36f,.645f,sum.black));
    return c;
 }
};
inline void mips(uint32_t *p) {
 int w=256,h=128;
 for(int level=1;level<=3;level++){
  auto dst=p+w*h;
  for(int y=0;y<h;y+=2)for(int x=0;x<w;x+=2){
    auto t=p+y*w+x;
    dst[y/2*(w/2)+x/2]=pack((unpack(t[0])+unpack(t[1])+unpack(t[w])+unpack(t[w+1]))*.25f);
  }
  p=dst;w/=2;h/=2;
 }
}
template<size_t N>inline bool valid(const Model& m,const Map (&maps)[N]){
 for(auto& t:maps){
    if(m.tiles.size()<=unsigned(t.slot))return false;
    const auto& old=m.tiles[t.slot];
    if(old.w!=t.w || old.h!=t.h || old.pixels.size()!=unsigned(t.w*t.h))return false;
 }
 return true;
}
template<size_t N>inline void refine(Shell& shell,int zone,int w,int h,const Map (&maps)[N]){
 Field field(w,h);
 for(const auto& t:maps){
  const auto& tile=shell.car->tiles[t.slot];
  for(int y=0;y<t.h;y++)for(int x=0;x<t.w;x++)
    field.data[(y+t.y)*w+x+t.x]=decode(unpack(deckSample(tile,t.slot,x,y)),zone);
 }
 for(const auto& t:maps){
    auto dest=shell.pixels.data()+Shell::stride*t.slot;
    for(int y=0;y<128;y++)for(int x=0;x<256;x++){
       float u=t.x+(x+.5f)*t.w/256.f-.5f,v=t.y+(y+.5f)*t.h/128.f-.5f;
       // Preserve the bumper grille and the small factory fasteners.
       if(zone==2 && (v>102.f || v<10.f || (v<14.f && (u<16.f||u>104.f))))continue;
       dest[256*y+x]=pack(field.at(u,v,zone));
    }
    mips(dest);
 }
}
#include "trim_decal.h"
inline bool enabled(){
 static const bool active=[](){
   const char* v=std::getenv("RUA_PAINT_ACTIVE");
   return !v||*v=='1';
 }();
 return active;
}
inline bool compatible(const Shell& s){
 return s.current==21&&s.car&&s.car->tiles.size()==57&&s.pixels.size()==58*Shell::stride&&
    valid(*s.car,roof)&&valid(*s.car,hood)&&valid(*s.car,trunk)&&
    valid(*s.car,rearLetter)&&valid(*s.car,rearTrim)&&valid(*s.car,doors);
}
template<size_t N> constexpr uint64_t mask(const Map (&maps)[N]){
 uint64_t bits=0;
 for(const auto& t:maps)bits|=(uint64_t(1)<<t.slot);
 return bits;
}
constexpr uint64_t painted=mask(roof)|mask(trunk)|mask(hood)|mask(rearLetter)|mask(rearTrim)|mask(doors)|(uint64_t(1)<<57);
inline bool rebuild(Shell& s){
 if(!compatible(s))return false;
 refine(s,0,120,88,roof);
 refine(s,1,128,56,trunk);
 refine(s,2,120,120,hood);
 backAndSides(s);
 doorNumbers(s);
 auto b=s.bonnet();
 auto dest=s.pixels.data()+s.car->tiles.size()*Shell::stride;
 std::copy(b.pixels.begin(),b.pixels.end(),dest);
 mips(dest);
 return true;
}
}
