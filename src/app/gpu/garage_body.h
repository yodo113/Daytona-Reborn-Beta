#pragma once
#include "app/garage.h"
#include "car_clip.h"
#include "app/gpu/opponent_bodies.h"

namespace app::garage {
// Measure in vehicle space before any near-plane or screen clipping. No
// dependence on the arcade glint, the current distance or the visible triangles.
struct WindowFit {
    // windscreen and rear window each use half width, sill and roof heights,
    // and the outer Z at the sill. The last row holds inner Z and roof widths.
    float rear[4]{}, front[4]{}, roof[4]{};
    void measure(const std::vector<Face>& faces, float scale) {
        *this = {};
        for (unsigned end=0; end<2; ++end) {
            float *w=end ? front : rear;
            float sign=end ? 1.f : -1.f;
            w[1]=3.f;
            roof[end]=sign*4.f;
            for (const auto& f:faces) if (f.layer==(end?Windscreen:Pane)) {
                for (int i=0;i<f.n;++i) {
                    const auto& v=f.v[i];
                    w[0]=std::max(w[0],std::abs(v.x)*scale);
                    w[1]=std::min(w[1],v.y);
                    w[2]=std::max(w[2],v.y);
                    w[3]=sign*std::max(sign*w[3],sign*v.z);
                    roof[end]=sign*std::min(sign*roof[end],sign*v.z);
                }
            }
            if (w[0]<.2f || w[2]-w[1]<.08f || (w[3]-roof[end])*sign<.08f) {
                std::fill_n(w,4,0.f);
                continue;
            }
            for (const auto& f:faces) if (f.layer==(end?Windscreen:Pane)) {
                for (int i=0;i<f.n;++i) if(f.v[i].y>w[2]-.085f)
                    roof[2+end]=std::max(roof[2+end],std::abs(f.v[i].x)*scale);
            }
        }
    }
};
static_assert(sizeof(WindowFit)==48);
inline bool window_surface(const rt::GeoPoly& p) {
    return p.window==1 && p.mobile_key.part==0x7d94 && !p.mobile_key.slot &&
           p.local_texture>=31 && p.local_texture<=94 &&
           (p.local_solid_palette==1+Pane || p.local_solid_palette==1+Windscreen);
}

// Revision A emits a dedicated cockpit mesh, including the instruments and
// the visible part of the bonnet. It shares the exterior's mobile key, even
// for the few frames crossing the cockpit on the way to the road-only view.
inline bool cockpit(const rt::GeoPoly& p) {
    const auto shape=p.object_oba&0x1ffffffu;
    return p.window==1 && !p.mobile_key.slot && p.mobile_key.part==0x7d68 &&
           (shape==0x94fff9u || shape==0x9506a8u); // automatic, manual
}

// The cabinet chooses the exterior object with the four impact bits in
// order +X rear, -X rear, +X nose, -X nose. Follow the shape actually
// emitted for this frame (also in replays), including the pit repair.
// Row zero is the wreck used after a rollover. A pristine car, cockpit,
// or unknown shape is not in this damage table.
inline unsigned impact(uint32_t shape) {
    constexpr uint32_t objects[][3]={
        {0x8e9f30,0x8f8040,0xb4c374},{0x8df664,0x8ed774,0xb4ec03},
        {0x8de853,0x8ec963,0xb4de7e},{0x8e1286,0x8ef396,0xb5070d},
        {0x8dda42,0x8ebb52,0xb4d0f9},{0x8e2ea8,0x8f0fb8,0xb52217},
        {0x8e4aca,0x8f2bda,0xb53d21},{0x8e830e,0x8f641e,0xb4a86a},
        {0x8dcc31,0x8ead41,0xb47256},{0x8e3cb9,0x8f1dc9,0xb52f9c},
        {0x8e2097,0x8f01a7,0xb51492},{0x8e74fd,0x8f560d,0xb49ae5},
        {0x8e0475,0x8ee585,0xb4f988},{0x8e66ec,0x8f47fc,0xb48d60},
        {0x8e58db,0x8f39eb,0xb47fdb},{0x8e911f,0x8f722f,0xb4b5ef}
    };
    for(unsigned i=0;i<16;++i)for(auto ob:objects[i])
        if((shape&0x1ffffffu)==ob)return i?i:16;
    return 0;
}

struct Shell {
    // Keep the 30 original opponent surfaces at the beginning of the buffer.
    // The local car and its mip levels are only allocated for an explicit choice.
    static constexpr unsigned stride=43520;
    int current=0;
    bool close_view=false;
    WindowFit windows;
    unsigned damage_state=0;
    std::vector<Face> damaged;
    // Ordinary CCE shells share their topology. For a rear-only contact
    // blend just the struck quarter of the crushed shell. A full wreck or
    // Super Car uses its distinct native mesh and UVs without index remapping.
    const std::vector<Face>& exterior(uint32_t shape) {
        const unsigned state=car->damage[0].empty()?0u:impact(shape);
        if(damage_state==state)return state?damaged:car->faces;
        damage_state=state;
        if(!state){
            windows.measure(car->faces,is_dc(current)?.97f:1.f);
            return car->faces;
        }
        const auto& full=car->damage[0];
        damaged=full;
        if(state<15 && current!=count-1){
            for(size_t i=0;i<full.size();i++){
                const auto &base=car->faces[i];
                damaged[i]=base;
                for(unsigned j=0;j<base.n;j++){
                    auto& v=damaged[i].v[j];
                    const float side=std::clamp(.5f+v.x*1.5f,0.f,1.f);
                    auto bend=[&](const Vertex& b,float weight){
                        v.x+=(b.x-base.v[j].x)*weight;
                        v.y+=(b.y-base.v[j].y)*weight;
                        v.z+=(b.z-base.v[j].z)*weight;
                    };
                    float tail=std::clamp((-v.z-.85f)*1.6f,0.f,1.f);
                    bend(full[i].v[j],tail*((state&1?side:0.f)+(state&2?1.f-side:0.f)));
                    if(state&8)bend(car->damage[1][i].v[j],(state&4)?1.f-side:1.f);
                    if(state&4)bend(car->damage[2][i].v[j],(state&8)?side:1.f);
                }
            }
        }
        windows.measure(damaged,1.f);
        return damaged;
    }
    std::shared_ptr<const Model> car;
    std::vector<uint32_t> pixels;
    std::vector<rt::GeoPoly> scene;
    uint32_t bytes() const { return OpponentBodies::atlas_bytes + uint32_t(pixels.size()*4); }
    // Bake a top projection of this model's bonnet once per selection. The
    // console panels can have independent, mirrored UVs. Sample the prepared
    // paint atlas so its undercoat is identical to the exterior in all views.
    Tile bonnet() const {
        constexpr int w=256,h=128;
        Tile tile{w,h,std::vector<uint32_t>(w*h)};
        std::vector<float> height(w*h,0.f);
        const float start=std::clamp(windows.front[3],.65f,1.15f);
        auto project=[&](Vertex v) {
            v.x=(.5f+v.x/1.68f)*w-.5f;
            v.z=(v.z-start)/(2.12f-start)*h-.5f;
            return v;
        };
        for(const auto& f:car->faces) {
            if(f.layer!=Body && f.layer!=Detail) continue;
            const auto a=project(f.v[0]);
            for(unsigned j=2;j<f.n;j++) {
                const auto b=project(f.v[j-1]),c=project(f.v[j]);
                const float det=(b.x-a.x)*(c.z-a.z)-(b.z-a.z)*(c.x-a.x);
                if(std::abs(det)<1.e-5f || std::max({a.y,b.y,c.y})<.5f)continue;
                const int x0=std::max(0,int(std::ceil(std::min({a.x,b.x,c.x}))));
                const int x1=std::min(w-1,int(std::floor(std::max({a.x,b.x,c.x}))));
                const int y0=std::max(0,int(std::ceil(std::min({a.z,b.z,c.z}))));
                const int y1=std::min(h-1,int(std::floor(std::max({a.z,b.z,c.z}))));
                for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x) {
                    const float s=((x-a.x)*(c.z-a.z)-(y-a.z)*(c.x-a.x))/det;
                    const float t=((y-a.z)*(b.x-a.x)-(x-a.x)*(b.z-a.z))/det;
                    const float r=1.f-s-t;
                    if(std::min({r,s,t})<-.00001f)continue;
                    const float top=r*a.y+s*b.y+t*c.y;
                    const int k=y*w+x;
                    if(top<.48f || top<height[k])continue;
                    const int u=std::clamp(int(w*(r*a.u+s*b.u+t*c.u)),0,w-1);
                    const int v=std::clamp(int(h*(r*a.v+s*b.v+t*c.v)),0,h-1);
                    tile.pixels[k]=pixels[f.tile*stride+v*w+u] | 0xff000000u;
                    height[k]=top;
                }
            }
        }
        // Extend the fender paint into the overhang of the cockpit mesh.
        for(int y=0;y<h;++y)for(int dir:{-1,1}) {
            for(int x=w/2+dir;x>=0&&x<w;x+=dir)
                if(!height[y*w+x])tile.pixels[y*w+x]=tile.pixels[y*w+x-dir];
        }
        return tile;
    }
    void select(int choice) {
        current=choice;
        car=load(choice);
        damage_state=0;
        damaged.clear();
        pixels.clear();
        windows={};
        if(!car) return;
        windows.measure(car->faces,is_dc(choice)?.97f:1.f);
        pixels.reserve((car->tiles.size()+1)*stride);
        // The console blends its environment and decal layers over paint.
        // Bake a small undercoat in the local atlas for opaque GPU materials.
        constexpr uint32_t paint[]={0x984e25,0x3f325f,0x472478,0x672534,0x336450};
        uint32_t undercoat=is_dc(current)?paint[current-first_dc]:0;
        auto append=[&](const Tile& t) {
            for(unsigned level=0;level<4;level++) {
                const unsigned w=256>>level,h=128>>level;
                for(unsigned y=0;y<h;y++)for(unsigned x=0;x<w;x++){
                    auto texel=t.pixels[((2*y+1)*t.h/(2*h))*t.w+(2*x+1)*t.w/(2*w)];
                    if(is_dc(current)){
                        unsigned alpha=texel>>24;
                        uint32_t rgb=0;
                        for(int shift=0;shift<24;shift+=8) {
                            unsigned a=texel>>shift&255,b=undercoat>>shift&255;
                            rgb|=((alpha*a+(255-alpha)*b+127)/255)<<shift;
                        }
                        texel=(alpha<<24)|rgb;
                    }
                    pixels.push_back(texel);
                }
            }
        };
        for(const auto& t:car->tiles)append(t);
        append(bonnet());
    }
    const std::vector<rt::GeoPoly>& draw_cockpit(const std::vector<rt::GeoPoly>& source) {
        scene.clear();
        scene.reserve(source.size());
        for(const auto& p:source) {
            if(!cockpit(p)){scene.push_back(p);continue;}
            // Original hood decals have already been baked into the new paint.
            if(p.texheader[0]==0x6412 &&
               (p.texheader[2]==0x1d08 || p.texheader[2]==0x1d0c))continue;
            auto& q=scene.emplace_back(p);
            if(p.texheader[0]!=0x4400 || p.texheader[2]!=0x1a9a)continue;
            q.local_texture=uint8_t(31+car->tiles.size());
            q.local_solid_palette=1+Body;
            q.luma=uint8_t(std::min(155u,(unsigned(p.luma)*132u)/170u));
            auto uv=[](float x,float z,float& u,float& v) {
                u=8.f*(.5f+x/1.02f);
                v=8.f*(z-.60f);
            };
            for(unsigned j=0;j<q.num_vertices;++j)
                uv(q.v[j].ox,q.v[j].oz,q.v[j].p[1],q.v[j].p[2]);
            for(unsigned j=0;j<q.source_num_vertices;++j)
                uv(q.source_v[j][0],q.source_v[j][2],q.source_v[j][3],q.source_v[j][4]);
        }
        return scene;
    }
    // Substitute only the driver's exterior in the main view, after pose
    // interpolation. Keep physics, shadows, tyre rotation and opponents intact.
    const std::vector<rt::GeoPoly>& draw(const std::vector<rt::GeoPoly>& source,bool glass,
                                         bool (*is_pane)(const rt::GeoPoly&)) {
        close_view=false;
        if(!car)return source;
        const rt::GeoPoly *body=nullptr;
        unsigned light=0,samples=0;
        for(const auto& p:source){
            if(p.window!=1)continue;
            if(cockpit(p))return draw_cockpit(source);
            if(!p.mobile_key.slot && p.mobile_key.part==0x7d68 && p.object_focus_x>1) {
                body=&p;light+=p.luma;samples++;
            }
        }
        if(!body)return source;
        const auto& m=body->object_matrix;
        close_view=m[11]<10.f;
        const float ambient=std::clamp(float(light)/samples/170.f,.47f,1.04f);
        scene.clear();
        const auto& panels=exterior(body->object_oba);
        scene.reserve(source.size()+panels.size());
        for(const auto& p:source){
            if(p.window==1 && ((!p.mobile_key.slot &&
                (p.mobile_key.part==0x7d68 || p.mobile_key.part==0x7d94)) || is_pane(p))) continue;
            scene.push_back(p);
        }
        const float xscale=is_dc(current)?.97f:1.f;
        for(const auto& f:panels) {
            if(f.layer==Wheel)continue;
            const bool glint=glass && ((f.layer==Pane && windows.rear[0]>0.f) ||
                                       (f.layer==Windscreen && windows.front[0]>0.f));
            // Transparent strut overlays on the Saturn glass are superseded by
            // the adjustable cabin. The GPU paint material itself is opaque.
            if(current<first_dc && f.layer==Detail)continue;
            // Keep this model's own corners, UVs and paint. The view may not
            // contain an arcade pane at all (for example in the fly-by).
            rt::GeoPoly &p=scene.emplace_back(*body);
            p.num_vertices=p.source_num_vertices=f.n;
            p.texheader[0]=0x4400;
            p.texheader[1]=p.texheader[2]=p.texheader[3]=0;
            p.local_texture=uint8_t(31+f.tile);
            p.local_solid_palette=uint16_t(1+f.layer);
            if(glint) p.mobile_key.part=0x7d94;
            float depth=0;
            for(int i=0;i<f.n;i++){
                const auto& a=f.v[i];
                float x=a.x*xscale,y=a.y,z=a.z;
                auto& out=p.v[i];
                out.x=(x*m[0]+y*m[3]+z*m[6]+m[9])*p.object_focus_x;
                out.y=(x*m[1]+y*m[4]+z*m[7]+m[10])*p.object_focus_y;
                out.p[0]=x*m[2]+y*m[5]+z*m[8]+m[11];
                out.ox=x;out.oy=y;out.oz=z;
                out.p[1]=a.u*8;out.p[2]=a.v*8;
                auto& v=p.source_v[i];
                v[0]=x;v[1]=y;v[2]=z;v[3]=out.p[1];v[4]=out.p[2];
            }
            // Cut only the face that crosses the near plane. Keep the original
            // local vertices for the shadow mesh, including clipped corners.
            p.num_vertices=uint8_t(car_clip::clip_near(p.v,f.n));
            if(p.num_vertices<3){scene.pop_back();continue;}
            for(unsigned i=0;i<p.num_vertices;i++)depth+=p.v[i].p[0];
            float normal[3]{},len=0;
            for(int i=0;i<3;i++){
                const auto *a=p.source_v[0],*b=p.source_v[1],*c=p.source_v[2];
                int j=(i+1)%3,k=(i+2)%3;
                normal[i]=(b[j]-a[j])*(c[k]-a[k])-(b[k]-a[k])*(c[j]-a[j]);
                len+=normal[i]*normal[i];
            }
            if(len<1e-12f){scene.pop_back();continue;}
            const float up=std::abs(normal[1])/std::sqrt(len);
            p.luma=uint8_t(std::clamp((110.f+22.f*up)*ambient,1.f,155.f));
            p.z=rt::Geo::z_sort_value(depth/p.num_vertices-(f.layer==Detail?.006f:glint?.015f:0.f),p.object_z_adjust);
        }
        return scene;
    }
};
} // namespace app::garage
