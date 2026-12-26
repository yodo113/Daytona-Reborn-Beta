#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <unordered_map>
#include <vector>
namespace terrain_edge {
using V=std::array<float,3>;
using M=std::array<float,12>;
inline V add(V a,V b){return {a[0]+b[0],a[1]+b[1],a[2]+b[2]};}
inline V sub(V a,V b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
inline V mul(V v,float f){return {v[0]*f,v[1]*f,v[2]*f};}
inline float dot(V a,V b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
inline V cross(V a,V b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline V unit(V v){float l=std::sqrt(dot(v,v));return l>1.e-6f?mul(v,1/l):V{};}
inline V view(const M& m,V v){V r;for(int k=0;k<3;k++)r[k]=m[k]*v[0]+m[k+3]*v[1]+m[k+6]*v[2]+m[k+9];return r;}
using Q=std::array<int,3>;
using EdgeKey=std::array<int,7>;
inline Q quant(V v){return {int(std::lround(v[0]*32)),int(std::lround(v[1]*32)),int(std::lround(v[2]*32))};}
inline EdgeKey key(unsigned id,V a,V b){auto x=quant(a),y=quant(b);if(y<x)std::swap(x,y);return {int(id),x[0],x[1],x[2],y[0],y[1],y[2]};}
struct Hash{template<size_t N> size_t operator()(const std::array<int,N>& a)const{size_t h=0;for(auto x:a)h^=(size_t(unsigned(x))+0x9e3779b9u+(h<<6)+(h>>2));return h;}};
struct Joint{V a{},b{},third{},topA{},topB{};unsigned obj{};bool floor=false,wall=false,paired=false;};
inline std::unordered_map<EdgeKey,Joint,Hash> joints;
inline std::unordered_map<std::array<int,13>,bool,Hash> known;
inline std::vector<Joint> pairs;
inline std::unordered_map<unsigned,M> active;
inline void add_face(unsigned obj,const std::array<V,4>& v){
    std::array<int,13> face{};face[0]=int(obj);for(int j=0;j<4;j++){auto q=quant(v[j]);std::copy(q.begin(),q.end(),face.begin()+1+3*j);}
    if(!known.try_emplace(face,true).second)return;
    V normal=unit(cross(sub(v[1],v[0]),sub(v[2],v[0])));
    if(dot(normal,normal)<.9f)return;
    bool floor=std::abs(normal[1])>.65f;
    for(int j=0;j<4;j++){
        V a=v[j],b=v[(j+1)%4],u=v[(j+3)%4],w=v[(j+2)%4];
        // A raised side shares its low edge with a flatter receiving face.
        // Require both flanks to rise; a single high corner has no top edge.
        if(!floor&&(u[1]-a[1]<.20f||w[1]-b[1]<.20f||
            (u[1]-a[1])*(u[1]-a[1])<.45f*dot(sub(u,a),sub(u,a))||
            (w[1]-b[1])*(w[1]-b[1])<.45f*dot(sub(w,b),sub(w,b))))continue;
        auto& h=joints[key(obj,a,b)];
        if(h.paired)continue;
        if(floor){h.a=a;h.b=b;h.third=(j==0||j==1)?v[j==0?2:0]:v[j==2?0:2];h.floor=true;}
        else{h.topA=u;h.topB=w;h.wall=true;}
        if(h.floor&&h.wall){h.obj=obj;h.paired=true;pairs.push_back(h);}
    }
}
template<class Polys> inline void observe(const Polys& polys){
    active.clear();
    for(auto& p:polys){
        if(p.window!=1||p.mobile_key.part||p.local_texture||p.object_direct||p.source_num_vertices!=4||((p.texheader[0]>>13)&3)!=2)continue;
        auto [it,first]=active.try_emplace(p.object_oba);if(first)std::copy_n(p.object_matrix,12,it->second.begin());
        if(!std::equal(it->second.begin(),it->second.end(),p.object_matrix))continue;
        std::array<V,4> v;for(int j=0;j<4;j++)std::copy_n(p.source_v[j],3,v[j].begin());add_face(p.object_oba,v);
    }
}
constexpr unsigned cols=32,rows=16,cap=256,words=(cols*rows+cap*2)*8;
using Packet=std::array<uint32_t,words>;
// A tile contains four groups in each direction. Draw each tile once.
struct Regions {
    static constexpr unsigned span=128;
    struct Rect { unsigned x, y, width, height; bool edge; };
    unsigned nx=0, ny=0, width=0, height=0;
    std::vector<unsigned char> mask;
    std::vector<Rect> runs;
    void reset(unsigned w,unsigned h){
        width=w;height=h;nx=(w+span-1)/span;ny=(h+span-1)/span;
        mask.assign(size_t(nx)*ny,0);runs.clear();
    }
    void mark(const std::array<std::array<float,2>,4>& perimeter){
        float ymin=float(height),ymax=0;
        for(const auto& a:perimeter){ymin=std::min(ymin,a[1]);ymax=std::max(ymax,a[1]);}
        int top=std::max(0,int(std::floor((ymin-3)/span)));
        int bottom=std::min(int(ny)-1,int(std::floor((ymax+3)/span)));
        for(int y=top;y<=bottom;y++){
            float lo=y*float(span)-3,hi=(y+1)*float(span)+3;
            float left=float(width)+10,right=-10;
            for(int i=0;i<4;i++){
                auto a=perimeter[i],b=perimeter[(i+1)%4];
                if(a[1]>b[1])std::swap(a,b);
                if(b[1]<lo||a[1]>hi)continue;
                float x0=a[0],x1=b[0];
                if(b[1]>a[1]){
                    float slope=(b[0]-a[0])/(b[1]-a[1]);
                    x0+=slope*(std::max(lo,a[1])-a[1]);x1-=slope*(b[1]-std::min(hi,b[1]));
                }
                left=std::min(left,std::min(x0,x1));right=std::max(right,std::max(x0,x1));
            }
            int x0=std::max(0,int(std::floor((left-3)/span))),x1=std::min(int(nx)-1,int(std::floor((right+3)/span)));
            if(x1>=x0)std::fill_n(mask.begin()+size_t(y)*nx+x0,x1-x0+1,1);
        }
    }
    void finish(){
        std::vector<unsigned> prev,next;
        for(unsigned y=0;y<ny;y++){
            next.clear();
            for(unsigned x=0;x<nx;){
                bool edge=mask[y*nx+x]!=0;
                unsigned end=x+1;while(end<nx && (mask[y*nx+end]!=0)==edge)end++;
                auto it=std::find_if(prev.begin(),prev.end(),[&](unsigned i){const auto& r=runs[i];return r.x==x&&r.width==end-x&&r.edge==edge;});
                if(it!=prev.end()){runs[*it].height++;next.push_back(*it);}
                else {next.push_back(unsigned(runs.size()));runs.push_back({x,y,end-x,1,edge});}
                x=end;
            }
            next.swap(prev);
        }
    }
};
inline Regions regions;

inline Packet packet;
inline void put(float* dest,V vec,float last){for(int j=0;j<3;j++)dest[j]=vec[j];dest[3]=last;}
template<class Shade> inline void prepare(const Shade& s){
    regions.reset(s.width,s.height);std::fill_n(packet.begin(),cols*rows*8,0u);unsigned used=0;
    V sun=unit({s.sun[0]/s.focus[0],s.sun[1]/s.focus[1],s.sun[2]});
    for(const Joint& j:pairs){
        auto it=active.find(j.obj);if(it==active.end()||used==cap)continue;
        const auto& m=it->second;V a=view(m,j.a),b=view(m,j.b),c=view(m,j.third),u=view(m,j.topA),v=view(m,j.topB);
        V n=unit(cross(sub(b,a),sub(c,a)));float den=dot(n,sun);if(std::abs(den)<.06f)continue;
        float hu=dot(n,sub(u,a))/den,hv=dot(n,sub(v,a))/den;if(std::min(hu,hv)<.01f)continue;
        V x=sub(u,mul(sun,hu)),y=sub(v,mul(sun,hv));V along=unit(sub(y,x)),normal=unit(cross(along,n));
        V foot=mul(add(a,b),.5f);float width=std::abs(dot(normal,sub(foot,x)));
        if(width<.09f||x[2]<1.0f||y[2]<1.0f)continue;
        if(dot(normal,sub(foot,x))>0)normal=mul(normal,-1);
        // The shadow must fall on the side containing the recipient triangle.
        V side=unit(cross(sub(b,a),n));
        if(dot(side,sub(c,a))*dot(side,sub(mul(add(x,y),.5f),a))<=0)continue;
        float loX=1.e9f,hiX=-1.e9f,loY=loX,hiY=hiX;
        float strip=std::min(0.9f,.40f*width);
        std::array<std::array<float,2>,4> hull{};unsigned corner=0;
        for(V endpoint:{x,y})for(float sign:{-1.0f,1.0f}){
            V z=add(endpoint,mul(normal,sign*(strip+.12f)));
            float sx=(s.origin[0]+s.focus[0]*z[0]/z[2])/(s.to_screen[0]*s.width);
            float sy=(s.origin[1]-s.focus[1]*z[1]/z[2])/(s.to_screen[1]*s.height);
            hull[corner++]={sx*s.width,sy*s.height};
            loX=std::min(loX,sx);hiX=std::max(hiX,sx);loY=std::min(loY,sy);hiY=std::max(hiY,sy);
        }
        if(hiX<0||loX>1||hiY<0||loY>1)continue;
        std::swap(hull[2],hull[3]);regions.mark(hull);
        const float len=dot(along,sub(y,x));
        float vals[16];put(vals,n,dot(n,a));put(vals+4,normal,dot(normal,x));put(vals+8,along,dot(along,x));
        vals[12]=len;vals[13]=strip;vals[14]=std::max(.008f,.5f*(hu+hv)*std::tan(s.sun_radius)/std::max(.1f,std::abs(den)));vals[15]=0;
        std::memcpy(packet.data()+cols*rows*8+used*16,vals,sizeof vals);unsigned id=++used;
        for(int iy=std::clamp(int(loY*rows),0,int(rows-1));iy<=std::clamp(int(hiY*rows),0,int(rows-1));iy++)
          for(int ix=std::clamp(int(loX*cols),0,int(cols-1));ix<=std::clamp(int(hiX*cols),0,int(cols-1));ix++){
            auto ids=packet.data()+(iy*cols+ix)*8;for(int k=0;k<8;k++)if(!ids[k]){ids[k]=id;break;}
          }
    }
    regions.finish();
}
}
