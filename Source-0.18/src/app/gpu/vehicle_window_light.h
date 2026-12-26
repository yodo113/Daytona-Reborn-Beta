#pragma once
#include <process.h>
#include <filesystem>
#include <fstream>
#include <array>
#include <vector>
#include <atomic>
#include <thread>
#include <numeric>
#include <algorithm>
#include <cmath>
#include <limits>
#include "runtime/geo.h"
#include "runtime/mobile_identity.h"

namespace local_sky {
using Vec=std::array<float,3>;
inline Vec sub(Vec a,Vec b){return {a[0]-b[0],a[1]-b[1],a[2]-b[2]};}
inline Vec cross(Vec a,Vec b){return {a[1]*b[2]-a[2]*b[1],a[2]*b[0]-a[0]*b[2],a[0]*b[1]-a[1]*b[0]};}
inline float dot(Vec a,Vec b){return a[0]*b[0]+a[1]*b[1]+a[2]*b[2];}
inline Vec norm(Vec a){float n=std::sqrt(dot(a,a));return n>1.e-8f?Vec{a[0]/n,a[1]/n,a[2]/n}:Vec{};}
struct Triangle {Vec a,b,c;};
struct Node {
    Vec lo{1e30f,1e30f,1e30f},hi{-1e30f,-1e30f,-1e30f};
    int begin=0,end=0,left=-1,right=-1;
};
class Field {
    std::vector<Triangle> triangles;
    std::vector<Node> nodes;
    using Openness=std::array<unsigned char,16>;

    std::array<Vec,16> directions{};
    static constexpr float spacing=1.5f;
    int build(int begin,int end) {
        Node n;n.begin=begin;n.end=end;
        for(int i=begin;i<end;i++) for(auto v:{triangles[i].a,triangles[i].b,triangles[i].c})
            for(int k=0;k<3;k++){n.lo[k]=std::min(n.lo[k],v[k]);n.hi[k]=std::max(n.hi[k],v[k]);}
        int me=int(nodes.size()); nodes.push_back(n);
        if(end-begin>8) {
            Vec extent=sub(n.hi,n.lo);int k=int(std::max_element(extent.begin(),extent.end())-extent.begin());
            int mid=(begin+end)/2;
            std::nth_element(triangles.begin()+begin,triangles.begin()+mid,triangles.begin()+end,
              [k](const Triangle&a,const Triangle&b){return a.a[k]+a.b[k]+a.c[k]<b.a[k]+b.b[k]+b.c[k];});
            int left=build(begin,mid),right=build(mid,end);nodes[me].left=left;nodes[me].right=right;
        }
        return me;
    }
    bool hit(int id,Vec p,Vec dir,float reach=1e20f) const {
        const auto& n=nodes[id];float t_min=.01f,t_max=reach;
        for(int k=0;k<3;k++){
            if(std::abs(dir[k])<1e-7f){if(p[k]<n.lo[k]||p[k]>n.hi[k])return false;continue;}
            float a=(n.lo[k]-p[k])/dir[k],b=(n.hi[k]-p[k])/dir[k];
            t_min=std::max(t_min,std::min(a,b));t_max=std::min(t_max,std::max(a,b));
            if(t_max<t_min)return false;
        }
        if(n.left>=0)return hit(n.left,p,dir,reach)||hit(n.right,p,dir,reach);
        for(int i=n.begin;i<n.end;i++){
            const auto &t=triangles[i]; Vec e=sub(t.b,t.a),f=sub(t.c,t.a),h=cross(dir,f);
            float det=dot(e,h); if(std::abs(det)<1e-8f)continue;
            Vec s=sub(p,t.a);float u=dot(s,h)/det;if(u<0||u>1)continue;
            Vec q=cross(s,e);float v=dot(dir,q)/det;
            const float dist=dot(f,q)/det;
            if(v>=0 && u+v<=1 && dist>.01f && dist<=reach)return true;
        }
        return false;
    }
#include "grille-chargee.inc"
#include "cache.inc"
public:
    std::vector<rt::Geo::SceneryObject> objects;
    void reset(const rt::Geo::FixedScenery& s, const std::filesystem::path& cache_dir) {
        packed.clear();offsets.clear();
        objects=s.objects;triangles.clear();nodes.clear();
        for(const auto &f:s.faces){
            unsigned mode=(f.texture_header[0]>>13)&3;if(mode==1||mode==3)continue;
            for(unsigned k=1;k+1<f.vertex_count;k++)
                triangles.push_back({f.vertices[0].position,f.vertices[k].position,f.vertices[k+1].position});
        }

        for(unsigned k=0;k<directions.size();k++){
            float angle=6.283185307f*k/directions.size();
            directions[k]=norm({std::cos(angle),.30f,std::sin(angle)});
        }
        std::filesystem::path path;
        uint64_t key=0;
        if(!cache_dir.empty() && !triangles.empty()){
            static_assert(sizeof(Triangle)==36);
            auto bytes=triangles.size()*sizeof(Triangle);
            key=uint64_t(SDL_murmur3_32(triangles.data(),bytes,4268422686u))<<32 |
                SDL_murmur3_32(triangles.data(),bytes,1541289837u);
            // Increment the schema when the grid layout, sampling directions or bake algorithm changes.
            path=std::filesystem::path(cache_dir)/("canyon-grid-v1-"+std::to_string(key)+".grid");
            if(read_cache(path,key))return;

        }
        if(!triangles.empty())build(0,int(triangles.size()));
        bake();
        if(!path.empty())write_cache(path,key);
    }
    float sample(Vec p,Vec normal) {
        if(nodes.empty() && offsets.empty())return 0;
        std::array<int,3> base;Vec fract;
        for(int k=0;k<3;k++){float v=p[k]/spacing;base[k]=int(std::floor(v));fract[k]=v-base[k];}
        float total=0,denom=0;
        std::array<float,16> weights{};
        for(unsigned i=0;i<16;i++){weights[i]=std::max(0.f,dot(normal,directions[i]));denom+=weights[i];}
        if(denom<.01f)return 0;
        for(int m=0;m<8;m++){
            auto cell=base;float w=1;
            for(int k=0;k<3;k++){bool high=(m&(1<<k))!=0;cell[k]+=high;w*=high?fract[k]:1-fract[k];}
            const auto& open=visibility(cell);float sky=0;
            for(unsigned i=0;i<16;i++)sky+=weights[i]*(float(open[i])/255.f);
            total+=w*sky;
        }
        return total/std::max(denom,4.f);
    }
    size_t face_count()const{return triangles.size();}
};
struct Result {unsigned player=0,rivals=0,peak=0;};
inline Result illuminate(std::vector<rt::GeoPoly>& polys,const std::array<float,12>& m,Field& field,bool apply) {
    Result r;
    for(auto &p:polys){
        bool player=p.mobile_key.part==0x7d68 && !p.mobile_key.slot;
        if(!player && !(p.mobile_key.slot && rt::is_opponent_body_part(p.mobile_key.part)))continue;
        if(p.source_num_vertices<3 || (p.texheader[0]&0x0008u) || p.object_oba<0x800000u)continue;
        auto world=[&](unsigned i){
            const float* v=p.source_v[i];Vec a;
            for(int j=0;j<3;j++)a[j]=v[0]*p.object_matrix[j]+v[1]*p.object_matrix[3+j]+v[2]*p.object_matrix[6+j]+p.object_matrix[9+j]-m[9+j];
            return Vec{dot(a,{m[0],m[1],m[2]}),dot(a,{m[3],m[4],m[5]}),dot(a,{m[6],m[7],m[8]})};
        };
        Vec a=world(0),b=world(1),c=world(2),n=norm(cross(sub(b,a),sub(c,a))),center{};
        for(unsigned i=0;i<p.source_num_vertices;i++){
            Vec w=world(i);for(int j=0;j<3;j++)center[j]+=w[j]/p.source_num_vertices;
        }
        float exposure=field.sample(center,n);
        unsigned new_luma=std::min(255u,unsigned(std::lround(p.luma*(1.f+.26f*exposure))));
        if(new_luma>p.luma){++(player?r.player:r.rivals);r.peak=std::max(r.peak,new_luma-p.luma);}
        if(apply)p.luma=uint8_t(new_luma);
    }
    return r;
}
}
