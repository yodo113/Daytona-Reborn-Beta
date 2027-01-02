#pragma once
#include "runtime/cherry_layout.h"
#include "runtime/geo.h"
#include "sakura_shadow.h"
#include <cstdio>
#include <limits>
#include <span>
#include <chrono>
#include <string>
#include <unordered_map>
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>


namespace app {
namespace cherry_mask_data {
static constexpr uint32_t avenue[]={
#include "allee_masques.inc"
};
}
class CherryGrove {
    using Point=rt::cherries::Point;
    using Tree=rt::cherries::Tree;
    using Poly=rt::GeoPoly;
    static constexpr float tau=6.283185307f;
    // Four upright layers preserve parallax from the driving line. Three separate
    // layers, projected along the Expert sun, preserve the shadow of distant trees.
    static constexpr Point distant_[std::size(rt::cherries::avenue)][7][4]={
#include "allee_cartes.inc"
    };
    unsigned fade_=0;
    struct Car { Point position{}; uint32_t generation{}; bool valid=false, ambiguous=false; };
    using Cars=std::array<Car,40>;
    struct Pulse {Point start, direction; double when; float strength;};
    struct Wake : Pulse {size_t tree; Pulse fading; bool carry;};
    struct Face {Point a,b,c,d; uint8_t light; std::array<Point,4> uv;};
    std::vector<Face> mesh_, coarse_;
    struct ModelEnd {size_t wood, coarse, flowers;};
    std::vector<ModelEnd> ends_;
    size_t cached_trees_=0;
    std::vector<Wake> wakes_;
    Cars last_{};
    double last_time_=-1;
    uint64_t epoch_=~uint64_t(0);
    const Poly *camera_=nullptr;
    std::vector<Poly> drawn_;
    std::vector<Point> casters_;
    std::vector<float> sector_shadow_triangles_;
    unsigned rendered_petals_=0, passes_=0, opponent_passes_=0;

    static Point camera_point(Point p,const float *m){
        return {m[9]+p.x*m[0]+p.y*m[3]+p.z*m[6], m[10]+p.x*m[1]+p.y*m[4]+p.z*m[7],
                m[11]+p.x*m[2]+p.y*m[5]+p.z*m[8]};
    }
    static Point local_point(const float *m,Point view){
        const Point d=view-Point{m[9],m[10],m[11]};
        return {dot(d,{m[0],m[1],m[2]}),dot(d,{m[3],m[4],m[5]}),dot(d,{m[6],m[7],m[8]})};
    }
    static uint16_t rgb(int r,int g,int b){return uint16_t(r|(g<<5)|(b<<10));}
    static float noise(uint32_t n){
        n^=n>>16; n*=0x7feb352du; n^=n>>15; n*=0x846ca68bu; n^=n>>16;
        return float(n>>8)*(1.f/16777216.f);
    }
    static uint32_t seed(Point p){
        return uint32_t(int32_t(std::lround(p.x*16)))*73856093u ^
               uint32_t(int32_t(std::lround(p.z*16)))*19349663u;
    }
    static bool sector_face(const Poly &p){
        return p.window==1 && !p.mobile_key.part && rt::cherries::avenue_sector(p.object_oba);
    }
    static Cars cars(const std::vector<Poly> &scene,const float *matrix,bool interpolated){
        Cars result{};
        for(const auto &p:scene){
            if(p.window!=1)continue;
            const auto k=p.mobile_key;
            size_t index=0;
            if(k.slot){
                if(!rt::is_opponent_body_part(k.part))continue;
                auto slot=rt::MobileIdentity::slot_index(k.slot);
                if(!slot)continue;
                index=1+*slot;
            }else if(k.part!=0x7d68)continue;
            if(interpolated && rt::cherries::held_chassis[index])continue;
            auto &car=result[index];
            Point pos=local_point(matrix,{p.object_matrix[9],p.object_matrix[10],p.object_matrix[11]});
            if(car.valid){
                Point delta=pos-car.position;
                if(k.generation!=car.generation || dot(delta,delta)>0.01f)car.ambiguous=true;
            }else car={pos,k.generation,true,false};
        }
        return result;
    }
    void advance(const Cars &current,double time){
        const float dt=float(time-last_time_);
        std::erase_if(wakes_,[&](const Wake &w){return time<w.when || time-w.when>1.6;});
        if(dt>0.f && dt<0.15f && last_time_>=0){
            for(size_t i=0;i<current.size();++i){
                const auto &a=last_[i],&b=current[i];
                if(!a.valid||a.ambiguous||!b.valid||b.ambiguous||a.generation!=b.generation)continue;
                Point motion=b.position-a.position;motion.y=0;
                const float distance=std::sqrt(dot(motion,motion)),speed=distance/dt;
                if(speed<2.f||speed>400.f)continue;
                const Point direction=motion*(1.f/distance);
                for(size_t j=0;j<rt::cherries::trees.size();++j){
                    const auto &tree=rt::cherries::trees[j];
                    const Point from=tree.foot-a.position;
                    const float along=dot(from,direction);
                    if(along<0 || along>=distance)continue;
                    Point closest=a.position+motion*(along/distance);
                    Point offset=tree.foot-closest;
                    if(std::abs(offset.y)>tree.height*0.7f)continue;
                    offset.y=0;
                    const float reach=tree.height*1.3f;
                    if(dot(offset,offset)>reach*reach)continue;
                    auto old=std::find_if(wakes_.begin(),wakes_.end(),[&](const Wake &w){return w.tree==j;});
                    if(old!=wakes_.end() && time-old->when<0.35)continue;
                    const Pulse next{closest,direction,time,std::clamp(speed/75.f,0.25f,1.f)};
                    const Wake wake{next,j,old!=wakes_.end()?static_cast<const Pulse &>(*old):next,old!=wakes_.end()};
                    if(old!=wakes_.end())*old=wake;
                    else if(wakes_.size()<2)wakes_.push_back(wake);
                    else continue;
                    ++passes_; if(i)++opponent_passes_;
                }
            }
        }
        if(dt!=0 || last_time_<0){last_=current;last_time_=time;}
    }

    // Work in unprojected camera space. Clip against the eye plane before
    // perspective division; the normal GPU viewport clips the screen edges.
    void face(Point a,Point b,Point c,uint16_t color,uint8_t light,bool casts, int tile=-1, std::array<Point,4> uv={}, const Point* d=nullptr){
        const unsigned count=d?4:3;
        Point verts[4]={camera_point(a,camera_->object_matrix),camera_point(b,camera_->object_matrix),
                        camera_point(c,camera_->object_matrix)};
        if(d)verts[3]=camera_point(*d,camera_->object_matrix);
        if(casts){
            casters_.insert(casters_.end(),{verts[0],verts[1],verts[2]});
            if(d)casters_.insert(casters_.end(),{verts[0],verts[2],verts[3]});
        }
        constexpr float near_z=0.1f;
        // A deformed quad may alternate front/back at all four corners.
        // This gives four intersections and two retained input corners.
        Point clipped[6],coords[6]; unsigned n=0;
        for(unsigned k=0;k<count;++k){
            unsigned last=k?k-1:count-1;
            Point v=verts[k],prev=verts[last];
            if((v.z>=near_z)!=(prev.z>=near_z)){
                float t=(near_z-prev.z)/(v.z-prev.z);
                coords[n]=uv[last]+(uv[k]-uv[last])*t;
                clipped[n++]=prev+(v-prev)*t;
            }
            if(v.z>=near_z){coords[n]=uv[k];clipped[n++]=v;}
        }
        if(n<3)return;
        if(n==6 && d){
            // Clip both halves on the original diagonal. Never draw a bridge
            // between disconnected corners. The shadow caster is already recorded.
            static bool reported=false;
            if(!reported && std::getenv("M2_GARAGE_TRACE")){
                reported=true;
                if(auto *log=std::fopen("cherry-clip.log","w")){
                    std::fprintf(log,"six corners at guest tick %llu, split on A-C, UV retained\\n",
                        (unsigned long long)rt::cherries::tick);
                    std::fclose(log);
                }
            }
            face(a,b,c,color,light,false,tile,uv);
            face(a,c,*d,color,light,false,tile,{uv[0],uv[2],uv[3],{}});
            return;
        }
        const float fx=camera_->object_focus_x,fy=camera_->object_focus_y;
        // Skip raster work for a triangle wholly beyond the widest supported
        // viewport. Its full silhouette is still available to the sun rays.
        bool left=true,right=true,above=true,below=true;
        for(unsigned k=0;k<n;++k){
            const auto v=clipped[k];
            left &= v.x*fx < -1400.f*v.z; right &= v.x*fx > 1400.f*v.z;
            below &= v.y*fy < -550.f*v.z; above &= v.y*fy > 550.f*v.z;
        }
        if(left || right || above || below)return;
        auto &p=drawn_.emplace_back();
        std::copy_n(camera_->viewport,4,p.viewport);
        std::copy_n(camera_->center,2,p.center);
        p.window=camera_->window;p.object_oba=rt::cherries::sector;
        p.object_focus_x=camera_->object_focus_x;p.object_focus_y=camera_->object_focus_y;
        p.object_z_adjust=camera_->object_z_adjust;p.num_vertices=uint8_t(n);
        p.luma=light;p.local_solid_palette=color;
        if(tile>=0){
            p.local_texture=uint8_t(241+tile);
            p.local_solid_palette=uint16_t((fade_<<8)|color);
        }
        float depth=0;
        for(unsigned k=0;k<n;++k){
            auto &v=p.v[k];v={};v.x=clipped[k].x*p.object_focus_x;v.y=clipped[k].y*p.object_focus_y;
            v.p[1]=coords[k].x*8.f;v.p[2]=coords[k].y*8.f;
            depth+=(v.p[0]=clipped[k].z);
        }
        p.z=rt::Geo::z_sort_value(depth/n,p.object_z_adjust);
    }
    struct Spray { Point base, side, tip; unsigned tile; uint8_t shade; };
    std::vector<Spray> sprays_;
    struct FlowerCaster {Point p[4];unsigned tile;};
    std::vector<FlowerCaster> flower_casters_;
    static Point unit(Point v) { return v*(1.f/std::max(.0001f,std::sqrt(dot(v,v)))); }
    static Point cross(Point a,Point b) {return {a.y*b.z-a.z*b.y,a.z*b.x-a.x*b.z,a.x*b.y-a.y*b.x};}
    static Point bezier(Point a,Point b,Point c,float t) {
        return a*((1-t)*(1-t))+b*(2*t*(1-t))+c*(t*t);
    }
    // Join the rings in the plane perpendicular to the local branch tangent.
    void make_limb(std::vector<Face> &target,Point a,Point bend,Point b,float root,float end,int sides,int steps,uint32_t k){
        Point prior[8]{};
        Point reference=std::abs(unit(b-a).x)<.82f?Point{1,0,0}:Point{0,0,1};
        for(int station=0;station<=steps;++station){
            float t=float(station)/steps;
            Point center=bezier(a,bend,b,t);
            Point axis=unit((bend-a)*(1-t)+(b-bend)*t);
            Point u=unit(cross(axis,reference)),v=cross(axis,u);
            Point ring[8];
            float r=(1-t)*root+t*end;
            for(int j=0;j<sides;++j){
                float angle=tau*j/sides+noise(k)*1.3f;
                ring[j]=center+(u*std::cos(angle)+v*std::sin(angle))*(r*(.84f+.30f*noise(k+3*j)));
            }
            if(station)for(int j=0;j<sides;++j){
                int n=(j+1)%sides, tone=int(3*noise(k+9*j));
                float u0=float(j)/sides,u1=float(j+1)/sides;
                float repeat=std::clamp(std::sqrt(dot(b-a,b-a))/(root*5.f),1.f,5.f);
                float v0=repeat*(station-1)/steps+noise(k),v1=repeat*t+noise(k);
                uint8_t light=uint8_t(95+tone*5+11*std::cos(tau*j/sides));
                target.push_back({prior[j],prior[n],ring[n],ring[j],light,{{{u0,v0,0},{u1,v0,0},{u1,v1,0},{u0,v1,0}}}});
            }
            std::copy_n(ring,sides,prior);
        }
    }
    void limb(Point a,Point bend,Point b,float root,float end,int sides,int steps,uint32_t k){
        make_limb(mesh_,a,bend,b,root,end,sides,steps,k);
        make_limb(coarse_,a,bend,b,root,end,4,2,k);
    }
    static Point on_spray(const Spray& s,float u,float v) {
        return s.base+s.side*(2*u-1)+s.tip*(1-v);
    }
    void blossom(Point base,Point tip,float width,uint32_t k){
        float angle=tau*noise(k+1);
        Point transverse=unit(cross(unit(tip),Point{std::cos(angle),.25f,std::sin(angle)}));
        Spray s{base,transverse*width,tip,k%4,uint8_t(106+noise(k+8)*32)};
        sprays_.push_back(s);
    }
    void tree(const Tree &tree,uint32_t k){
        const Point base=tree.foot, up{0,1,0};
        const float h=tree.height;
        Point inward=tree.inward,along{-inward.z,0,inward.x};
        float reach=std::clamp(tree.road_distance,.72f*h,1.60f*h);
        auto variation=[&](uint32_t n){return noise(k+n)-.5f;};
        Point fork=base+up*(h*(.29f+.12f*variation(1)))+along*(h*.13f*variation(2))+inward*(.08f*h);
        limb(base-up*(.39f*h),base+up*(h*.20f)-inward*(.10f*h),fork,.069f*h,.046f*h,7,3,k);
        for(int arm=0;arm<4;++arm){
            float sign=(arm&1)?-1.f:1.f;
            float side=sign*(arm<2?.32f:.62f);
            const bool over_road=arm<2;
            float span=over_road?reach*(1.04f+.16f*variation(20+arm)):-std::clamp(reach*.72f,.67f*h,.91f*h)*(1.f+.14f*variation(20+arm));
            Point target=base+inward*span+along*(h*(side+.25f*variation(30+arm)))+up*(h*(.78f+.28f*variation(40+arm)));
            Point joint=fork+up*(h*(.43f+.12f*variation(44+arm)))+inward*(.27f*span)+along*(h*side*.25f);
            const Point socket=fork-up*(.025f*h);
            limb(socket,joint,target,h*(arm<2?.043f:.034f),.007f*h,5,3,k+53*arm);
            for(int j=0;j<4;++j){
                uint32_t key=k+137*arm+17*j;
                float t=.28f+.19f*j;
                Point origin=bezier(fork,joint,target,t);
                const Point outward_branch=unit(inward*span+along*(side*h));
                Point dir=unit(outward_branch*(.3f+noise(key))+along*((j&1?1.f:-1.f)*(.55f+.7f*noise(key+1)))+up*(.30f+.6f*noise(key+2)));
                Point twig=origin+dir*(h*(.27f+.15f*noise(key+3)));
                // The fork and its fine lateral sprays share an alpha-tested branch image.
                Point sweep=unit(twig-origin+up*(.08f*h));
                blossom(origin,sweep*(h*(.52f+.13f*noise(key+8))),h*(.195f+.045f*noise(key+9)),key);
                if((j&1)==0){
                    Point second=unit(sweep+along*(noise(key+10)>.5f?.92f:-.92f)+up*.28f);
                    blossom(origin+(twig-origin)*.27f,second*(.42f*h),.18f*h,key+2017);
                }
            }
        }
    }

    void petals(const Tree &tree,size_t index,uint32_t key,double time,int count){
        auto wake=std::find_if(wakes_.begin(),wakes_.end(),[&](const Wake &w){return w.tree==index;});
        const float h=tree.height;
        for(int j=0;j<count;++j){
            uint32_t n=key+uint32_t(31*j);
            const float period=3.2f+noise(n+3)*1.5f;
            float age=float(std::fmod(time/period+noise(n+4),1.));
            float phase=noise(n+7)*tau;
            float angle=phase+age*(noise(n+13)-.5f)*4.f+(.16f+.18f*noise(n+14))*std::sin(phase+age*(5.f+noise(n+15)*7.f));
            float radius=h*(0.14f+0.18f*noise(n+1));
            Point p=tree.foot+Point{radius*std::cos(angle)+age*h*0.10f,h*(1-age)*0.78f,
                                  radius*std::sin(angle)+h*.07f*std::sin(phase+age*5.7f)};
            if(!sprays_.empty()){const auto& spr=sprays_[(index*24+uint32_t(noise(n+17)*24))%sprays_.size()];
                Point birth=spr.base+spr.tip*.65f;
                p=p+(birth-tree.foot-Point{radius*std::cos(phase),h*.78f,radius*std::sin(phase)})*(1-age);}
            if(wake!=wakes_.end() && (j&1)){
                const auto displacement=[&](const Pulse &pulse){
                    const float t=std::clamp(float(time-pulse.when)/1.6f,0.f,1.f);
                    const float envelope=std::sin(3.14159f*t)*pulse.strength;
                    const Point axis=pulse.direction, across{-axis.z,0,axis.x};
                    const float turn=angle+tau*t;
                    const Point swirl=pulse.start+axis*(t*h*0.52f)+across*(h*0.13f*std::cos(turn))+
                                      Point{0,h*(0.08f+0.15f*(1+std::sin(turn))),0};
                    return (swirl-p)*envelope;
                };
                Point delta=displacement(*wake);
                if(wake->carry){
                    const float mix=std::clamp(float(time-wake->when)/0.25f,0.f,1.f);
                    if(mix<1.f)delta=displacement(wake->fading)*(1.f-mix)+delta*mix;
                }
                p=p+delta;
            }
            float size=h*(0.006f+noise(n+5)*0.005f);
            Point right{std::cos(angle+age*9)*size,size*0.16f,std::sin(angle+age*9)*size};
            Point up{0,size*0.9f,0};
            face(p-right,p+right,p+up,rgb(31,23,28),222,false);
            ++rendered_petals_;
        }
    }
    // ---- Petales au sol (allee-sol, 30/11/2026) ----------------------------
    // Un tapis fixe de petits petales poses sur la route, entre les rangees de
    // cerisiers. Chaque petale suit le triangle de route visible sous lui (devers
    // compris), prend sa luminosite et son ordre de trace : il passe donc par le
    // meme ombrage solaire DXR que l'asphalte, sous le Hornet comme sous une
    // concurrente. Les pneus poussent les petales hors de deux bandes qui suivent
    // les roues ; quelques-uns s'envolent en spirale dans le sillage puis
    // retombent plus loin. Seules les cellules du tapis voisines d'une voiture
    // sont visitees. M2_EXPERT_PETALES_SOL=1 l'active.
    struct GroundPetal {Point at; float angle, size; uint32_t key;};
    struct Lift {uint32_t petal; double when; Point heading; float strength, half;};
    struct RoadTri {Point a,b,c; uint16_t z; uint8_t luma;};
    std::vector<GroundPetal> carpet_;
    std::vector<Point> shift_;
    std::vector<double> lift_when_;
    std::vector<Lift> lifts_;
    std::unordered_map<int64_t,std::vector<uint32_t>> carpet_cells_;
    std::vector<RoadTri> road_;
    std::vector<std::vector<uint32_t>> road_cells_;
    Point road_origin_{};
    Cars ground_last_{};
    double ground_time_=-1;
    uint64_t ground_epoch_=~uint64_t(0);
    size_t ground_trees_=0;
    unsigned ground_drawn_=0, ground_clipped_=0, ground_pushed_=0, ground_moving_=0;
    uint64_t ground_pushed_total_=0, ground_lifted_total_=0;
    float player_half_=0;
    static constexpr float carpet_cell=8.f, road_cell=6.f;
    static constexpr int road_grid=24;
    static float ground_setting(const char *name,float fallback){
        const char *v=std::getenv(name);return v&&*v?float(std::atof(v)):fallback;
    }
    static bool ground_on(){
        static const bool on=[]{const char *v=std::getenv("M2_EXPERT_PETALES_SOL");return v && v[0]=='1';}();
        return on;
    }
    static int64_t cell_key(int x,int z){return int64_t((uint64_t(uint32_t(x))<<32)|uint32_t(z));}
    static int cell_of(float v,float size){return int(std::floor(v/size));}
    // Index of a car in Cars for a mobile part, as cars() reads it; -1 otherwise.
    static int car_index(const Poly &p){
        const auto k=p.mobile_key;
        if(p.window!=1 || !k.part)return -1;
        if(k.slot){
            if(!rt::is_opponent_body_part(k.part))return -1;
            auto slot=rt::MobileIdentity::slot_index(k.slot);
            return slot?int(1+*slot):-1;
        }
        return k.part==0x7d68?0:-1;
    }
    void build_carpet(){
        carpet_.clear();shift_.clear();lift_when_.clear();lifts_.clear();carpet_cells_.clear();
        static const int per_tree=std::clamp(int(ground_setting("M2_EXPERT_PETALES_SOL_DENSITE",260.f)),0,1000);
        static const float band=ground_setting("M2_EXPERT_PETALES_SOL_BANDE",6.f);
        static const float scale=ground_setting("M2_EXPERT_PETALES_SOL_TAILLE",1.f);
        for(const auto &tree:rt::cherries::trees){
            const Point across=tree.inward, along{-across.z,0,across.x};
            const Point center=tree.foot+across*tree.road_distance;
            const uint32_t k=seed(tree.seed_foot())^0x5a17u;
            for(int j=0;j<per_tree;++j){
                const uint32_t n=k+uint32_t(977*j);
                float u=11.f*(2*noise(n)-1), v=band*(2*noise(n+1)-1);
                if(j&1){ // la moitie en petits amas, comme pousses par le vent
                    const uint32_t c=k+uint32_t(613*(j%6));
                    const float r=2.5f*std::sqrt(noise(n+2)), a=tau*noise(n+3);
                    u=11.f*.85f*(2*noise(c)-1)+r*std::cos(a);
                    v=band*.85f*(2*noise(c+1)-1)+r*std::sin(a);
                }
                Point at=center+along*u+across*v; at.y=tree.foot.y;
                carpet_.push_back({at,tau*noise(n+4),scale*(.45f+.3f*noise(n+5)),n});
            }
        }
        shift_.assign(carpet_.size(),Point{});
        lift_when_.assign(carpet_.size(),-1.);
        for(uint32_t i=0;i<carpet_.size();++i)
            carpet_cells_[cell_key(cell_of(carpet_[i].at.x,carpet_cell),cell_of(carpet_[i].at.z,carpet_cell))].push_back(i);
    }
    // Les triangles de route visibles cette image, en repere local, dans une
    // grille autour de l'oeil : quasi horizontaux, fixes, hors voitures.
    void gather_road(const std::vector<Poly> &scene,Point eye){
        road_.clear();
        road_cells_.resize(road_grid*road_grid);
        for(auto &c:road_cells_)c.clear();
        road_origin_={eye.x-road_grid*road_cell*.5f,0,eye.z-road_grid*road_cell*.5f};
        for(const auto &p:scene){
            // Ground cover needs a fixed support. RAM draws include transient
            // overlays and reflections that have no mobile identity.
            if(p.window!=1 || (p.object_oba & 0x01800000u)!=0x00800000u || p.object_direct ||
               p.mobile_key.part || p.num_vertices<3 || replaces(p))continue;
            if(((p.texheader[0]>>13)&3)==1 || p.object_focus_x<=0.f || p.object_focus_y<=0.f)continue;
            const unsigned n=std::min<unsigned>(p.num_vertices,8);
            Point v[8];
            for(unsigned k=0;k<n;++k)
                v[k]=local_point(camera_->object_matrix,{p.v[k].x/p.object_focus_x,p.v[k].y/p.object_focus_y,p.v[k].p[0]});
            for(unsigned k=1;k+1<n;++k){
                const Point a=v[0],b=v[k],c=v[k+1];
                const Point normal=cross(b-a,c-a);
                const float len=std::sqrt(dot(normal,normal));
                if(!(len>1e-6f) || std::abs(normal.y)<.9f*len)continue;
                const int x0=std::max(0,cell_of(std::min({a.x,b.x,c.x})-road_origin_.x,road_cell));
                const int x1=std::min(road_grid-1,cell_of(std::max({a.x,b.x,c.x})-road_origin_.x,road_cell));
                const int z0=std::max(0,cell_of(std::min({a.z,b.z,c.z})-road_origin_.z,road_cell));
                const int z1=std::min(road_grid-1,cell_of(std::max({a.z,b.z,c.z})-road_origin_.z,road_cell));
                if(x0>x1 || z0>z1)continue;
                const uint32_t index=uint32_t(road_.size());
                road_.push_back({a,b,c,p.z,p.luma});
                for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x)road_cells_[z*road_grid+x].push_back(index);
            }
        }
    }
    static float plane_height(const RoadTri &t,float x,float z){
        const Point n=cross(t.b-t.a,t.c-t.a);
        return t.a.y-(n.x*(x-t.a.x)+n.z*(z-t.a.z))/n.y;
    }
    // Le dessus de la route sous q (le plus haut, puis le plus proche dans l'ordre de trace).
    const RoadTri *road_at(Point q,float reference)const{
        const int cx=cell_of(q.x-road_origin_.x,road_cell), cz=cell_of(q.z-road_origin_.z,road_cell);
        if(cx<0 || cz<0 || cx>=road_grid || cz>=road_grid)return nullptr;
        const RoadTri *best=nullptr; float top=0;
        for(uint32_t i:road_cells_[cz*road_grid+cx]){
            const auto &t=road_[i];
            const float d=(t.b.z-t.c.z)*(t.a.x-t.c.x)+(t.c.x-t.b.x)*(t.a.z-t.c.z);
            if(std::abs(d)<1e-8f)continue;
            const float l1=((t.b.z-t.c.z)*(q.x-t.c.x)+(t.c.x-t.b.x)*(q.z-t.c.z))/d;
            const float l2=((t.c.z-t.a.z)*(q.x-t.c.x)+(t.a.x-t.c.x)*(q.z-t.c.z))/d;
            if(l1<-1e-4f || l2<-1e-4f || 1-l1-l2<-1e-4f)continue;
            const float h=l1*t.a.y+l2*t.b.y+(1-l1-l2)*t.c.y;
            if(std::abs(h-reference)>12.f)continue; // ni pont ni tunnel
            if(!best || h>top+.02f || (h>=top-.02f && t.z<best->z)){best=&t;top=h;}
        }
        return best;
    }
    Point lift_offset(const GroundPetal &g,const Lift &l,float t)const{
        const float envelope=std::sin(3.14159f*t)*l.strength;
        const Point across{-l.heading.z,0,l.heading.x};
        const float turn=g.angle+tau*t*(1.2f+noise(g.key+70));
        const float r=(.3f+.4f*noise(g.key+71))*l.half*l.strength;
        return l.heading*(t*(1.5f+2.f*noise(g.key+72))*l.half*l.strength)+
               across*(r*(std::cos(turn)-std::cos(g.angle)))+Point{0,envelope*l.half*(.6f+1.2f*noise(g.key+73)),0};
    }
    void sweep(Point from,Point to,Point heading,Point lateral,float half,float speed,double time){
        static const unsigned max_lifts=unsigned(ground_setting("M2_EXPERT_PETALES_SOL_ENVOLS",64.f));
        const float wheel=.80f*half, wake=1.5f*half, reach=wake+2.f;
        const Point s{to.x-from.x,0,to.z-from.z};
        const float len2=dot(s,s);
        const int x0=cell_of(std::min(from.x,to.x)-reach,carpet_cell), x1=cell_of(std::max(from.x,to.x)+reach,carpet_cell);
        const int z0=cell_of(std::min(from.z,to.z)-reach,carpet_cell), z1=cell_of(std::max(from.z,to.z)+reach,carpet_cell);
        for(int z=z0;z<=z1;++z)for(int x=x0;x<=x1;++x){
            const auto cell=carpet_cells_.find(cell_key(x,z));
            if(cell==carpet_cells_.end())continue;
            for(uint32_t i:cell->second){
                if(lift_when_[i]>=0)continue;
                const auto &g=carpet_[i];
                if(std::abs(g.at.y-to.y)>10.f)continue;
                const Point q=g.at+shift_[i];
                const Point d{q.x-from.x,0,q.z-from.z};
                const float t=len2>0?std::clamp(dot(d,s)/len2,0.f,1.f):0.f;
                const Point off=d-s*t;
                if(std::abs(dot(off,heading))>1e-3f)continue; // au-dela du segment : l'image voisine
                const float side=dot(off,lateral);
                if(std::abs(side)>wake)continue;
                if(speed>25.f && lifts_.size()<max_lifts && noise(g.key+50)<.22f){
                    lift_when_[i]=time;
                    lifts_.push_back({i,time,heading,std::clamp(speed/75.f,.25f,1.f),half});
                    ++ground_lifted_total_;
                    continue;
                }
                const float tyre=.22f*half+.5f*g.size; // la touffe entiere quitte la bande du pneu
                for(float sign:{-1.f,1.f}){
                    const float gap=side-sign*wheel;
                    if(std::abs(gap)>=tyre)continue;
                    const float target=sign*wheel+(gap>=0?1.f:-1.f)*tyre*(1.05f+.6f*noise(g.key+60));
                    shift_[i]=shift_[i]+lateral*(target-side)+heading*(.15f*half*noise(g.key+61));
                    ++ground_pushed_;++ground_pushed_total_;
                    break;
                }
            }
        }
    }
    void ground_update(const std::vector<Poly> &scene,const Cars &now,double time){
        if(ground_epoch_!=rt::cherries::epoch || ground_trees_!=rt::cherries::trees.size() || time<ground_time_-.5){
            build_carpet();
            ground_epoch_=rt::cherries::epoch;ground_trees_=rt::cherries::trees.size();
            ground_time_=-1;ground_pushed_total_=ground_lifted_total_=0;
        }
        // retombees : le petale garde l'ecart final de sa spirale
        std::erase_if(lifts_,[&](const Lift &l){
            if(time-l.when<1.6)return false;
            shift_[l.petal]=shift_[l.petal]+lift_offset(carpet_[l.petal],l,1.f);
            lift_when_[l.petal]=-1;
            return true;
        });
        ground_pushed_=0;ground_moving_=0;
        const float dt=float(time-ground_time_);
        if(ground_time_>=0 && dt>0.f && dt<.15f){
            struct Move {Point from,to,heading,lateral; float speed, half, trailing_extent;};
            std::array<Move,40> moves{};
            std::array<bool,40> moving{};
            for(size_t i=0;i<now.size();++i){
                const auto &a=ground_last_[i],&b=now[i];
                if(!a.valid||a.ambiguous||!b.valid||b.ambiguous||a.generation!=b.generation)continue;
                Point motion=b.position-a.position;motion.y=0;
                const float distance=std::sqrt(dot(motion,motion)),speed=distance/dt;
                if(speed<1.f||speed>400.f)continue;
                const Point heading=motion*(1.f/distance);
                moves[i]={a.position,b.position,heading,{-heading.z,0,heading.x},speed,0.f,0.f};
                moving[i]=true;
            }
            // demi-largeur de chaque caisse, mesuree sur ses sommets
            for(const auto &p:scene){
                const int i=car_index(p);
                if(i<0 || !moving[size_t(i)] || p.object_focus_x<=0.f || p.object_focus_y<=0.f)continue;
                auto &m=moves[size_t(i)];
                for(unsigned k=0;k<std::min<unsigned>(p.num_vertices,8);++k){
                    const Point v=local_point(camera_->object_matrix,{p.v[k].x/p.object_focus_x,p.v[k].y/p.object_focus_y,p.v[k].p[0]});
                    const Point offset=v-m.to;
                    m.half=std::max(m.half,std::abs(dot(offset,m.lateral)));
                    m.trailing_extent=std::max(m.trailing_extent,-dot(offset,m.heading));
                }
            }
            for(size_t i=0;i<moves.size();++i){
                if(!moving[i])continue;
                auto &m=moves[i];
                if(!(m.half>.3f))continue;
                m.half=std::min(m.half,8.f);
                if(i==0)player_half_=m.half;
                ++ground_moving_;
                // Release petals when the trailing edge clears them. Projecting the
                // current body onto its direction of travel also covers a sideways skid.
                const Point trail=m.heading*m.trailing_extent;
                sweep(m.from-trail,m.to-trail,m.heading,m.lateral,m.half,m.speed,time);
            }
        }
        if(dt!=0 || ground_time_<0){ground_last_=now;ground_time_=time;}
    }
    void draw_ground(Point eye,double time){
        static const float range=ground_setting("M2_EXPERT_PETALES_SOL_DISTANCE",45.f);
        static const unsigned cap=unsigned(ground_setting("M2_EXPERT_PETALES_SOL_MAX",1200.f));
        ground_drawn_=0;ground_clipped_=0;
        std::vector<std::pair<float,int64_t>> cells;
        const int cx=cell_of(eye.x,carpet_cell), cz=cell_of(eye.z,carpet_cell), r=int(range/carpet_cell)+1;
        for(int z=cz-r;z<=cz+r;++z)for(int x=cx-r;x<=cx+r;++x){
            const float dx=(x+.5f)*carpet_cell-eye.x, dz=(z+.5f)*carpet_cell-eye.z;
            if(dx*dx+dz*dz<(range+carpet_cell)*(range+carpet_cell))cells.emplace_back(dx*dx+dz*dz,cell_key(x,z));
        }
        std::sort(cells.begin(),cells.end());
        for(const auto &[distance,key]:cells){
            const auto cell=carpet_cells_.find(key);
            if(cell==carpet_cells_.end())continue;
            for(uint32_t i:cell->second){
                if(ground_drawn_>=cap)return;
                const auto &g=carpet_[i];
                Point q=g.at+shift_[i];
                const float dx=q.x-eye.x, dz=q.z-eye.z;
                if(dx*dx+dz*dz>range*range)continue;
                if(camera_point(q,camera_->object_matrix).z<-1.f)continue;
                const uint16_t color=noise(g.key+80)<.5f?rgb(31,24,28):rgb(30,21,26);
                if(lift_when_[i]>=0){
                    const auto lift=std::find_if(lifts_.begin(),lifts_.end(),[&](const Lift &l){return l.petal==i;});
                    if(lift==lifts_.end())continue;
                    const float t=std::clamp(float(time-lift->when)/1.6f,0.f,1.f);
                    const Point o=lift_offset(g,*lift,t);
                    q=q+Point{o.x,0,o.z};
                    const RoadTri *road=road_at(q,g.at.y);
                    if(!road)continue;
                    const Point p{q.x,plane_height(*road,q.x,q.z)+.04f+o.y,q.z};
                    const float spin=g.angle+t*9.f;
                    const float petal=.12f*g.size+.06f;
                    const Point right{std::cos(spin)*petal,petal*.3f*std::sin(t*7.f),std::sin(spin)*petal};
                    const size_t before=drawn_.size();
                    face(p-right,p+right,p+Point{0,petal*.9f,0},color,222,false);
                    if(drawn_.size()>before)++ground_drawn_; else ++ground_clipped_;
                    continue;
                }
                const RoadTri *road=road_at(q,g.at.y);
                if(!road)continue;
                const float c=std::cos(g.angle)*g.size, s=std::sin(g.angle)*g.size;
                auto corner=[&](float u,float v){
                    const float x=q.x+c*u-s*v, z=q.z+s*u+c*v;
                    return Point{x,plane_height(*road,x,z)+.04f,z};
                };
                // Une touffe : la texture ajouree des bouquets posee a plat, coin par coin sur la route.
                const Point a=corner(-1.f,-1.f),b=corner(1.f,-1.f),d=corner(1.f,1.f),e=corner(-1.f,1.f);
                const size_t before=drawn_.size();
                const uint8_t light=road->luma;
                face(a,b,d,0,light,false,int(g.key%4u),{Point{0,0,0},Point{1,0,0},Point{1,1,0},Point{0,1,0}},&e);
                // meme ordre de trace que la route sous lui : passe juste devant
                if(drawn_.size()>before){drawn_.back().z=road->z;++ground_drawn_;}else ++ground_clipped_;
            }
        }
    }
    void ground(const std::vector<Poly> &scene,const Cars &bodies,double time,Point eye){
        ground_update(scene,bodies,time);
        gather_road(scene,eye);
        draw_ground(eye,time);
        static std::FILE *trace=[](){const char *file=std::getenv("M2_EXPERT_PETALES_SOL_TRACE");return file?std::fopen(file,"w"):nullptr;}();
        if(trace){
            std::fprintf(trace,"%.0f,%.4f,%zu,%zu,%u,%zu,%u,%llu,%llu,%u,%.3f,%u\n",rt::cherries::tick,time,carpet_.size(),road_.size(),
                         ground_drawn_,lifts_.size(),ground_pushed_,(unsigned long long)ground_pushed_total_,
                         (unsigned long long)ground_lifted_total_,ground_moving_,player_half_,ground_clipped_);
            std::fflush(trace);
        }
    }
    // ---- Ombres pleines des fleurs (Claude, 01/12/2026) ---------------------
    // Le test de texel des bouquets ajoures dans les rayons coutait ~2,3 ms sur
    // 3,4 (mesures de Codex, Cout-allee-Expert.md). Ici chaque masque de
    // couverture (4 bouquets, 3 masques lointains par arbre) est decoupe une fois
    // en rectangles pleins, sur une grille G x G. Les bouquets passent alors dans
    // les rayons comme triangles opaques : memes trouees a la resolution de la
    // grille, plus aucun appel de test par rayon. M2_EXPERT_OMBRES_PLEINES=1,
    // M2_EXPERT_OMBRES_GRILLE (16), M2_EXPERT_OMBRES_SEUIL (0,5 : part de texels pleins).
    struct MaskRect {float u0,v0,u1,v1;};
    static bool solid_shadows(){
        static const bool on=[]{const char *v=std::getenv("M2_EXPERT_OMBRES_PLEINES");return v && v[0]=='1';}();
        return on;
    }
    static bool static_shadows() {
        static const bool enabled = [] {
            const char *v = std::getenv("M2_EXPERT_OMBRES_STATIQUES");
            return v && v[0] == '1';
        }();
        return enabled;
    }
    static uint32_t mask_word(unsigned tile,unsigned i){
        if(tile<4)return cherry_coverage[tile*128u+i];
        const size_t at=size_t(tile-4)*128u+i;
        return at<std::size(cherry_mask_data::avenue)?cherry_mask_data::avenue[at]:0u;
    }
    static std::vector<std::vector<MaskRect>> build_mask_rects(int grid, float share) {
            const unsigned tiles=4u+unsigned(std::size(cherry_mask_data::avenue)/128u);
            std::vector<std::vector<MaskRect>> cache(tiles);
            const int cell=std::max(1,64/grid), cells=64/cell;
            for(unsigned t=0;t<tiles;++t){
                struct Open {int x0,x1,y0;};
                std::vector<Open> open;
                for(int cy=0;cy<=cells;++cy){
                    std::vector<std::pair<int,int>> runs;
                    if(cy<cells){
                        int start=-1;
                        for(int cx=0;cx<=cells;++cx){
                            bool full=false;
                            if(cx<cells){
                                int count=0;
                                for(int y=cy*cell;y<(cy+1)*cell;++y)for(int x=cx*cell;x<(cx+1)*cell;++x)
                                    count+=(mask_word(t,unsigned(2*y+x/32))>>(x%32))&1u;
                                full=count>=std::max(1,int(std::ceil(share*cell*cell)));
                            }
                            if(full && start<0)start=cx;
                            if(!full && start>=0){runs.emplace_back(start,cx);start=-1;}
                        }
                    }
                    std::vector<Open> next;
                    for(const auto &o:open){
                        const bool kept=std::find(runs.begin(),runs.end(),std::pair<int,int>{o.x0,o.x1})!=runs.end();
                        if(kept)next.push_back(o);
                        else cache[t].push_back({float(o.x0)/cells,float(o.y0)/cells,float(o.x1)/cells,float(cy)/cells});
                    }
                    for(const auto &r:runs)
                        if(std::none_of(next.begin(),next.end(),[&](const Open &o){return o.x0==r.first && o.x1==r.second;}))
                            next.push_back({r.first,r.second,cy});
                    open=std::move(next);
                }
            }
        return cache;
    }
    static const std::vector<MaskRect> &mask_rects(unsigned tile){
        static const int grid=std::clamp(int(ground_setting("M2_EXPERT_OMBRES_GRILLE",16.f)),4,64);
        static const float share=std::clamp(ground_setting("M2_EXPERT_OMBRES_SEUIL",.5f),.05f,1.f);
        static const auto cache = build_mask_rects(grid, share);
        static const std::vector<MaskRect> none;
        return tile<cache.size()?cache[tile]:none;
    }
    template<typename Emit>
    static void emit_flower_triangles(const FlowerCaster &flower, const std::vector<MaskRect> &rects,
                                      Emit emit) {
        const auto &[p0, p1, p2, p3] = flower.p;
        auto at = [&](float u, float v) {
            return p0*((1-u)*(1-v))+p1*(u*(1-v))+p2*(u*v)+p3*((1-u)*v);
        };
        for (const auto &rect : rects) {
            const Point a = at(rect.u0, rect.v0), b = at(rect.u1, rect.v0);
            const Point c = at(rect.u1, rect.v1), d = at(rect.u0, rect.v1);
            emit(a, b, c, d);
        }
    }
    // Les bouquets ajoures deviennent des triangles opaques dans casters_.
    void solidify_flower_casters(){
        for (const auto &flower : flower_casters_) {
            emit_flower_triangles(flower, mask_rects(flower.tile), [&](Point a, Point b, Point c, Point d) {
                casters_.insert(casters_.end(),{a,b,c,a,c,d});
            });
        }
        flower_casters_.clear();
    }
    void build_sector_shadow_triangles() {
        // Full detail is persistent in the BLAS. Only its instance transform changes.
        static const auto rects = build_mask_rects(32, .5f);
        sector_shadow_triangles_.clear();
        auto emit = [&](Point a, Point b, Point c, Point d) {
            for (Point vertex : {a, b, c, a, c, d})
                sector_shadow_triangles_.insert(sector_shadow_triangles_.end(), {vertex.x, vertex.y, vertex.z});
        };
        for (const auto &face : coarse_)
            emit(face.a, face.b, face.c, face.d);
        for (const auto &spray : sprays_) {
            const FlowerCaster flower{{on_spray(spray, 0, 0), on_spray(spray, 1, 0),
                                       on_spray(spray, 1, 1), on_spray(spray, 0, 1)}, spray.tile};
            emit_flower_triangles(flower, rects[flower.tile], emit);
        }
    }
public:
#ifdef M2_CHERRY_BAKE
    void write_model(std::FILE *file)const{
        auto emit=[&](size_t id,unsigned tile,unsigned shade,Point a,Point b,Point c,Point d,const std::array<Point,4> &uv){
            std::fprintf(file,"%zu %u %u",id,tile,shade);
            unsigned i=0;
            for(Point v:{a,b,c,d}){std::fprintf(file," %.5f %.5f %.5f %.5f %.5f",v.x,v.y,v.z,uv[i].x,uv[i].y);++i;}
            std::fputc('\n',file);
        };
        ModelEnd begin{};
        for(size_t i=0;i<ends_.size();++i){
            const auto end=ends_[i];
            for(size_t j=begin.wood;j<end.wood;++j){const auto &f=mesh_[j];emit(i,4,f.light,f.a,f.b,f.c,f.d,f.uv);}
            for(size_t j=begin.flowers;j<end.flowers;++j){
                const auto &s=sprays_[j];emit(i,s.tile,s.shade,on_spray(s,0,0),on_spray(s,1,0),on_spray(s,1,1),on_spray(s,0,1),{{{0,0,0},{1,0,0},{1,1,0},{0,1,0}}});
            }
            begin=end;
        }
    }
#endif
    bool active()const{return camera_!=nullptr;}
    bool replaces(const Poly &p)const{return active() && sector_face(p)&&rt::cherries::material(p.texheader);}
    const auto &drawn()const{return drawn_;}
    const auto &flowers()const{return flower_casters_;}
    const auto &casters()const{return casters_;}
    const std::vector<float> *static_shadow_triangles() const {
        return camera_ && !sector_shadow_triangles_.empty() ? &sector_shadow_triangles_ : nullptr;
    }
    std::array<float, 12> shadow_transform(float focus_x, float focus_y) const {
        const float *m = camera_->object_matrix;
        return {m[0]*focus_x, m[3]*focus_x, m[6]*focus_x, m[9]*focus_x,
                m[1]*focus_y, m[4]*focus_y, m[7]*focus_y, m[10]*focus_y,
                m[2],         m[5],         m[8],         m[11]};
    }
    // Diagnostic du cout de l'allee (Claude, 30/11) : M2_EXPERT_ALLEE_SANS=rendu|ombres|petales
    // retire une part (le trace des arbres, leurs rayons DXR, les petales en vol) ;
    // M2_EXPERT_ALLEE_CPU=fichier ecrit tick,microsecondes de prepare par image.
    void prepare(const std::vector<Poly> &scene,const std::vector<Poly> *offscreen,
                 bool interpolated,Point view_sun={},bool use_distance_layers=false){
        static const std::string without=[]{const char *v=std::getenv("M2_EXPERT_ALLEE_SANS");return std::string(v?v:"");}();
        static std::FILE *cpu=[](){const char *file=std::getenv("M2_EXPERT_ALLEE_CPU");return file?std::fopen(file,"w"):nullptr;}();
        const auto start=std::chrono::steady_clock::now();
        skip_petals_=without=="petales";
        const bool static_geometry = static_shadows() && without != "ombres";
        prepare_body(scene,offscreen,interpolated,view_sun,use_distance_layers,static_geometry);
        if(without=="rendu")drawn_.clear();
        if(without=="ombres"){casters_.clear();flower_casters_.clear();}
        else if(!static_geometry && solid_shadows())solidify_flower_casters();
        if(cpu && camera_){
            const double us=std::chrono::duration<double,std::micro>(std::chrono::steady_clock::now()-start).count();
            std::fprintf(cpu,"%.0f,%.1f,%zu,%zu,%zu\n",rt::cherries::tick,us,drawn_.size(),casters_.size()/3,flower_casters_.size());
            std::fflush(cpu);
        }
    }
    bool skip_petals_=false;
    void prepare_body(const std::vector<Poly> &scene,const std::vector<Poly> *offscreen,
                 bool interpolated,Point view_sun,bool use_distance_layers,bool static_geometry){
        camera_=nullptr;drawn_.clear();casters_.clear();flower_casters_.clear();rendered_petals_=0;
        if(!rt::cherries::expert || rt::cherries::trees.empty())return;
        for(const auto &p:scene)if(sector_face(p)){camera_=&p;break;}
        // M2_EXPERT_REPERE_TRACE=fichier : tick, objet de secteur choisi, sa translation, et l'ecart maximal
        // entre sa matrice et celles des autres objets de secteur visibles (0 si tous partagent le repere).
        if(static std::FILE *frame=[](){const char *f=std::getenv("M2_EXPERT_REPERE_TRACE");return f?std::fopen(f,"w"):nullptr;}(); frame && camera_){
            float spread=0; uint32_t other=0;
            for(const auto &p:scene)if(sector_face(p) && p.object_oba!=camera_->object_oba){
                float d=0; for(int k=0;k<12;++k)d=std::max(d,std::abs(p.object_matrix[k]-camera_->object_matrix[k]));
                if(d>spread){spread=d;other=p.object_oba;}
            }
            const float *m=camera_->object_matrix;
            std::fprintf(frame,"%.3f,%06x,%.4f,%.4f,%.4f,%06x,%.5f\n",interpolated?rt::cherries::presentation:rt::cherries::tick,
                         camera_->object_oba,m[9],m[10],m[11],other,spread);
            std::fflush(frame);
        }
        if(!camera_ && offscreen)for(const auto &p:*offscreen)if(sector_face(p)){camera_=&p;break;}
        if(!camera_){last_time_=-1;wakes_.clear();return;}
        const double time=(interpolated?rt::cherries::presentation:rt::cherries::tick)*656.*424./16000000.;
        if(epoch_!=rt::cherries::epoch)cached_trees_=0;
        if(epoch_!=rt::cherries::epoch || time<last_time_ || time-last_time_>0.25){
            wakes_.clear();last_time_=-1;epoch_=rt::cherries::epoch;
        }
        const auto bodies=cars(scene,camera_->object_matrix,interpolated);
        advance(bodies,time);
        const size_t total=rt::cherries::trees.size();
        if(cached_trees_!=total){
            ends_.clear();mesh_.clear();coarse_.clear();sprays_.clear();
            for(const auto &instance:rt::cherries::trees){
                tree(instance,seed(instance.seed_foot()));
                ends_.push_back({mesh_.size(),coarse_.size(),sprays_.size()});
            }
            cached_trees_=total;
            if (static_geometry)
                build_sector_shadow_triangles();
        }
        const Point eye=local_point(camera_->object_matrix,{});
        constexpr Point tl{0,0,0},tr{1,0,0},br{1,1,0},bl{0,1,0};
        // Sun rays use the same static wood and perforated flower silhouettes at every range.
        // Only the raster bark changes tessellation in the distance.
        // Diagnostic du 01/12 (arbres qui « se deplacent ») : M2_EXPERT_SANS_COUCHES=1 garde le modele
        // detaille a toute distance, sans les quatre plans lointains ni le fondu 112-80 u.
        static const bool no_layers=[]{const char *v=std::getenv("M2_EXPERT_SANS_COUCHES");return v && v[0]=='1';}();
        const bool layered=!no_layers && use_distance_layers && total==std::size(rt::cherries::avenue);
        const Point world_sun=unit(local_point(camera_->object_matrix,view_sun)-eye);
        const bool baked_sun=dot(world_sun,unit({.41f,.813f,.414f}))>.994f;
        ModelEnd begin{};
        for(size_t i=0;i<total;++i){
            const auto &site=rt::cherries::trees[i];
            const auto end=ends_[i];
            const Point delta=site.foot-eye;
            const float distance=std::sqrt(dot(delta,delta));
            const bool near=distance<185.f;
            const bool visible=camera_point(site.foot,camera_->object_matrix).z>-2.5f*site.height;
            fade_=layered?unsigned(std::clamp((distance-80.f)/32.f,0.f,1.f)*16.f):0;
            // M2_EXPERT_OMBRES_PROCHES : au-dela, les bouquets ajoures cedent la place aux trois
            // masques projetes de l'arbre dans les rayons (moins de tests de texel). 88 par defaut.
            static const float near_shadows=[]{const char *v=std::getenv("M2_EXPERT_OMBRES_PROCHES");return v&&*v?float(std::atof(v)):88.f;}();
            const bool actual_shadows=!static_geometry && (!layered || !baked_sun || distance<near_shadows);
            if(!static_geometry && !actual_shadows){
                for(unsigned layer=4;layer<7;++layer){
                    FlowerCaster shadow{};shadow.tile=4u+unsigned(i)*3u+layer-4u;
                    for(unsigned k=0;k<4;++k)shadow.p[k]=camera_point(distant_[i][layer][k],camera_->object_matrix);
                    flower_casters_.push_back(shadow);
                }
            }
            if(visible && fade_){
                for(unsigned layer=0;layer<4;++layer){
                    const auto &q=distant_[i][layer];
                    face(q[0],q[1],q[2],uint16_t(i*4+layer),127,false,5,{tl,tr,br,bl},&q[3]);
                }
            }
            if(actual_shadows)for(size_t j=begin.coarse;j<end.coarse;++j){
                const auto &f=coarse_[j];
                const Point a=camera_point(f.a,camera_->object_matrix),b=camera_point(f.b,camera_->object_matrix),
                            c=camera_point(f.c,camera_->object_matrix),d=camera_point(f.d,camera_->object_matrix);
                casters_.insert(casters_.end(),{a,b,c,a,c,d});
            }
            if(visible && fade_<16){
                const auto &wood=near?mesh_:coarse_;
                for(size_t j=near?begin.wood:begin.coarse;j<(near?end.wood:end.coarse);++j){
                    const auto &f=wood[j];
                    if(dot(cross(f.b-f.a,f.d-f.a),eye-f.a)<=0.f)continue;
                    face(f.a,f.b,f.c,0,f.light,false,4,f.uv,&f.d);
                }
            }
            if(actual_shadows || (visible && fade_<16))for(size_t j=begin.flowers;j<end.flowers;++j){
                const auto &s=sprays_[j];
                Point a=on_spray(s,0,0),b=on_spray(s,1,0),c=on_spray(s,1,1),d=on_spray(s,0,1);
                if(actual_shadows)flower_casters_.push_back({{camera_point(a,camera_->object_matrix),camera_point(b,camera_->object_matrix),
                                            camera_point(c,camera_->object_matrix),camera_point(d,camera_->object_matrix)},s.tile});
                if(visible && fade_<16)face(a,b,c,0,s.shade,false,s.tile,{tl,tr,br,bl},&d);
            }
            begin=end;
        }
        fade_=0;
        // Allocate petals to the nearest trees first. Distant trees retain all their flowers.
        std::vector<std::pair<float,size_t>> nearby;
        for(size_t i=0;i<total;++i){
            const auto delta=rt::cherries::trees[i].foot-eye;
            const float distance=dot(delta,delta);
            if(distance<145.f*145.f)nearby.emplace_back(distance,i);
        }
        std::sort(nearby.begin(),nearby.end());
        unsigned remaining=skip_petals_?0u:288u;
        for(const auto &[distance,i]:nearby){
            const auto &site=rt::cherries::trees[i];
            int count=std::min(remaining,rt::cherries::density()==2?18u:8u);
            petals(site,i,seed(site.seed_foot()),time,count);
            remaining-=count;
            if(!remaining)break;
        }
        if(ground_on())ground(scene,bodies,time,eye);
        static std::FILE *survey=[](){const char *file=std::getenv("M2_EXPERT_AVENUE_SURVEY");return file?std::fopen(file,"w"):nullptr;}();
        static int last_survey=-1;
        const int board_frame=int(rt::cherries::tick);
        if(survey && board_frame>=8350 && board_frame<=8800 && board_frame%8==0 && last_survey!=board_frame){
            last_survey=board_frame;
            unsigned removed=0,other=0;
            for(const auto &p:scene)if(p.window==1 && !p.mobile_key.part && rt::cherries::material(p.texheader)){
                if(replaces(p))++removed;else ++other;
            }
            const Point sun=unit(local_point(camera_->object_matrix,view_sun)-eye);
            const auto &player=bodies[0];
            Point roof=player.position;
            for(const auto &p:scene)if(p.window==1 && !p.mobile_key.slot && p.mobile_key.part==0x7d68)
                for(unsigned j=0;j<p.num_vertices;++j){
                    const auto &v=p.v[j];
                    const auto q=local_point(camera_->object_matrix,{v.x/p.object_focus_x,v.y/p.object_focus_y,v.p[0]});
                    if(q.y>roof.y)roof=q;
                }
            std::fprintf(survey,"%d,%zu,%.2f,%.2f,%u,%u,%zu,%zu,%zu,%u,%u,%d,%.3f,%.3f,%.3f,%.4f,%.4f,%.4f,%zu,%u\n",board_frame,total,
                         eye.x,eye.z,removed,other,drawn_.size(),casters_.size()/3,flower_casters_.size(),passes_,opponent_passes_,
                         int(player.valid && !player.ambiguous),roof.x,roof.y,roof.z,sun.x,sun.y,sun.z,nearby.size(),rendered_petals_);
        }
        static std::FILE *log=[](){const char *file=std::getenv("M2_EXPERT_CHERRY_TRACE");return file?std::fopen(file,"w"):nullptr;}();
        if(log){std::fprintf(log,"%.4f,%zu,%zu,%zu,%u,%zu,%u,%u\n",time,total,drawn_.size(),casters_.size()/3,
                             rendered_petals_,wakes_.size(),passes_,opponent_passes_);}
    }
};
}
