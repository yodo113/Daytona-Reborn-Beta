// Camera-space reflection probe. Built only for the player's existing glass overlay.
// The triangle budget bounds the upload, even with a full pack of opponents.
struct GlassFace {
    float origin[4], edge1[4], edge2[4], uv[4];
    uint32_t info[4];
    float tint[4];
};
struct GlassScene {
    float lens[4], axis[3][4], region[4], cabin[4][4];
    float lights[32][8];
    GlassFace face[112];
    garage::WindowFit fit;
};
static_assert(sizeof(GlassScene)==144+1024+112*96+48);
#include "mirror_light.h"
// In shade the game switches the glint material on the existing rear pane.
// Keep the original material and admit both surfaces to the same reflection pass.
inline bool rear_material(const rt::GeoPoly &p) {
    if(garage::window_surface(p)) return true;
    return p.object_oba==4 && p.window==1 &&
          ((p.texheader[0]==0x4409 && p.texheader[2]==0x1b98) ||
           (p.texheader[0]==0x47c9 && p.texheader[2]==0xc0c && p.texheader[3]==0x4680));
}
inline void gather_glass(GlassScene &s,const std::vector<rt::GeoPoly> &polys,const rt::Video &video,
                         int w,int h,int pw,int ph,int cabin_amount,const std::vector<rt::GeoPoly> &fixtures,
                         const garage::WindowFit &fit) {
    if (pw<=0 || ph<=0) return;
    const int track=rt::Geo::scenery_course();
    // Imported layouts share the same Model 2 world transform as the starting grid.
    // Use a majority vote over static, textured faces (never use a car or the HUD).
    auto fixed = [](const rt::GeoPoly &p) {
        return p.window==1 && p.source_num_vertices>=3 && !p.object_direct &&
            (p.object_oba & 0x01800000u)==0x00800000u && !p.mobile_key.part &&
            !p.local_texture && p.object_focus_x>1 && p.object_focus_y>1 &&
            ((p.texheader[0]>>13)&3)>=2 && !rt::Geo::hud_overlay_address(p.object_oba);
    };
    const rt::GeoPoly *world=nullptr;
    auto same_view = [&](const rt::GeoPoly &p) {
        return world && std::equal(world->object_matrix,world->object_matrix+12,p.object_matrix);
    };
    if(track>=3) {
        int count=0;
        for (const auto &p:polys) if(fixed(p)) {
            if(!count) world=&p;
            count+=same_view(p)?1:-1;
        }
        if(!world) return;
        int hits=0;
        for (const auto &p:polys) if (fixed(p) && same_view(p) && ++hits>=8) break;
        if(hits<8) return;
    }
    const auto *basis=track>=3?world:track==2?nightona::expert::camera(polys):
                      track==1?nightona::canyon::camera(polys):nightona::course_camera(polys);
    const rt::GeoPoly *pane=nullptr;
    float left=1.e6f,right=-1.e6f;
    for(const auto &p:polys) {
        if(p.window!=1 || p.num_vertices<3 || p.object_focus_x<1 || p.object_focus_y<1)continue;

        if(!rear_material(p))continue;
        pane=&p;
        for(int k=0;k<p.num_vertices;++k) {
            const auto &v=p.v[k];
            if(v.p[0]<.05f)return;
            float x=v.x/p.object_focus_x;
            left=std::min(left,x); right=std::max(right,x);
        }
    }
    if(!pane || !basis) return;
    const bool custom=garage::window_surface(*pane);
    if(!custom && right-left<.18f) return;
    const auto &mem=video.gpu_mem();
    if(!mem.palram)return;
    s.lens[0]=float(w)/pw/pane->object_focus_x;
    s.lens[1]=-float(h)/ph/pane->object_focus_y;
    s.lens[2]=-float(video.crtc_x()+(w-rt::Video::W)/2+pane->center[0])/pane->object_focus_x;
    s.lens[3]=float(384-pane->center[1]+video.crtc_y())/pane->object_focus_y;
    for(int j=0;j<3;++j)std::copy_n(basis->object_matrix+j*3,3,s.axis[j]);
    s.region[0]=(left+right)*.5f; s.region[1]=2.f/std::max(.001f,right-left); s.region[3]=1;
    // Only the original car has to infer whether its dynamic material is a
    // rear overlay. Garage glass already has explicit surface identities.
    if(custom || cabin_amount>0) {
        const auto *m=pane->object_matrix;
        bool rigid=custom || (m[8]>.45f && m[10]<.12f && m[11]>2.1f);
        for(int j=0;j<3;++j) {
            float len=0;
            for(int k=0;k<3;++k) {
                s.cabin[j][k]=m[3*j+k];
                len+=m[3*j+k]*m[3*j+k];
            }
            rigid=rigid && std::abs(len-1.f)<.016f;
            s.cabin[3][j]=m[9+j];
        }
        if(custom) {
            if(!rigid) { s.region[3]=0; return; }
            s.fit=fit;
            s.cabin[3][3]=float(cabin_amount)*.01f;
        }else if(rigid) {
            const auto &v=pane->v[0];
            const float z=(v.x/pane->object_focus_x-m[9])*m[6]+(v.y/pane->object_focus_y-m[10])*m[7]+(v.p[0]-m[11])*m[8];
            if(z< -1.12f && z> -1.94f) s.cabin[3][3]=float(cabin_amount)*.01f;
        }
    }
    if(track==2 && nightona::requested())glass_lights(s,fixtures,*basis);
    s.cabin[1][3]=float(track+1);
    s.cabin[2][3]=6.f;
    const auto *view=basis->object_matrix;
    for(int j=0;j<3;++j)s.axis[j][3]=-(view[9]*view[j*3]+view[10]*view[j*3+1]+view[11]*view[j*3+2]);
    struct Pick { float distance; const rt::GeoPoly *p; };
    Pick selected[64]; int n=0;
    for (const auto &p:polys) {
        if(p.window!=pane->window || p.num_vertices<3 || p.local_texture || p.object_focus_x<1 || p.object_focus_y<1) continue;
        bool car=p.mobile_key.slot && p.mobile_key.part && !painted_vehicle_shadow(p);
        bool terrain=track>=3?(fixed(p) && same_view(p)):track==2?(p.object_oba>=0xa10000 && p.object_oba<0xa70000):
                     track==1?nightona::canyon::terrain(p):(p.object_oba>=0x800000 && p.object_oba<0x818000);
        if(!car && (p.mobile_key.part || !terrain))continue;
        const int mode=(p.texheader[0]>>13)&3;
        const bool vault=track==1 && nightona::canyon::material(p)==27;
        if(mode==1 || (!car && !vault && mode<2))continue;
        float d=10000,lo=1.e6f,hi=-1.e6f;
        for(int k=0;k<p.num_vertices;++k){
            const auto &v=p.v[k];
            float x=v.x/p.object_focus_x,y=v.y/p.object_focus_y,z=v.p[0]-2.5f;
            float altitude=x*s.axis[1][0]+y*s.axis[1][1]+z*s.axis[1][2];
            lo=std::min(lo,altitude);hi=std::max(hi,altitude);
            d=std::min(d,x*x+y*y+z*z);
        }
        if(d>(vault?900.f:324.f) || (!car && !vault && hi-lo<.35f && lo<1.65f))continue;
        // Keep some room for the nearest barriers even when a car fills the view.
        float score=vault?d*.12f:d+(car?4.f:0.f);
        if(n==64 && score>=selected[63].distance)continue;
        int j=std::min(n,63);
        while(j>0 && selected[j-1].distance>score){selected[j]=selected[j-1];--j;}
        selected[j]={score,&p}; if(n<64)++n;
    }
    int used=0;
    for(int j=0;j<n && used<112;++j) {
        const auto &p=*selected[j].p;
        uint16_t c=p.local_solid_palette?p.local_solid_palette:le16(mem.palram,m2gpu::polygon_palette_index(p.texheader[3]));
        auto m=m2gpu::pack_polygon_material(p.texheader[0],p.texheader[1],p.texheader[2],p.luma,p.texlod,0,c);
        for(int k=1;k+1<p.num_vertices && used<112;++k) {
            auto &t=s.face[used++];
            auto point=[&](float *a,const rt::GeoVertex &v){
                a[0]=v.x/p.object_focus_x; a[1]=v.y/p.object_focus_y; a[2]=v.p[0];
            };
            point(t.origin,p.v[0]);point(t.edge1,p.v[k]);point(t.edge2,p.v[k+1]);
            for(int a=0;a<3;++a){t.edge1[a]-=t.origin[a];t.edge2[a]-=t.origin[a];}
            t.origin[3]=p.v[0].p[1]/8.f;t.edge1[3]=p.v[0].p[2]/8.f;t.edge2[3]=float(c&32767);
            for(int a=0;a<2;++a) {
                t.uv[a]=(p.v[k].p[1+a]-p.v[0].p[1+a])/8.f;
                t.uv[a+2]=(p.v[k+1].p[1+a]-p.v[0].p[1+a])/8.f;
            }
            for(int a=0;a<4;++a)t.info[a]=m.info[a];
            for(int a=0;a<3;++a)t.tint[a]=float((c>>(5*a))&31)/31.f;
            t.tint[3]=(track==1 && nightona::canyon::material(p)==27)?-1.f:(p.mobile_key.slot?1.f:0.f);
        }
    }
    s.region[2]=float(used);
    static const bool trace=std::getenv("RUA_GLASS_PROBE")!=nullptr;
    if(trace) {
        static unsigned seq=0;
        if(seq++%60==0) std::printf("Rear glass: layout %d, cage %.2f, mesh %d, shade %d\n",
                                track+1,double(s.cabin[3][3]),used,int(pane->texheader[0]==0x47c9));
    }
}
