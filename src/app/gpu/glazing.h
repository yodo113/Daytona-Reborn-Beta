// Camera-space reflection probe. Built only for the player's existing glass overlay.
// The triangle budget bounds the upload, even with a full pack of opponents.
struct GlassFace {
    float origin[4], edge1[4], edge2[4], uv[4];
    uint32_t info[4];
    float tint[4];
};
struct GlassScene {
    float lens[4], axis[3][4], region[4];
    GlassFace face[112];
};
static_assert(sizeof(GlassScene)==80+112*96);
inline void gather_glass(GlassScene &s,const std::vector<rt::GeoPoly> &polys,const rt::Video &video,
                         int w,int h,int pw,int ph) {
    if (rt::Geo::scenery_course() >= 3 || pw<=0 || ph<=0) return;
    const int track=rt::Geo::scenery_course();
    const auto *basis=track==2?nightona::expert::camera(polys):
                      track==1?nightona::canyon::camera(polys):nightona::course_camera(polys);
    const rt::GeoPoly *pane=nullptr;
    float left=1.e6f,right=-1.e6f;
    for(const auto &p:polys) {
        if(p.window!=1 || p.num_vertices<3 || p.object_focus_x<1 || p.object_focus_y<1)continue;

        if(p.object_oba!=4 || p.texheader[0]!=0x4409 || p.texheader[2]!=0x1b98)continue;
        pane=&p;
        for(int k=0;k<p.num_vertices;++k) {
            const auto &v=p.v[k];
            if(v.p[0]<.05f)return;
            float x=v.x/p.object_focus_x;
            left=std::min(left,x); right=std::max(right,x);
        }
    }
    if(!pane || !basis || right-left<.18f) return;
    const auto &mem=video.gpu_mem();
    if(!mem.palram)return;
    s.lens[0]=float(w)/pw/pane->object_focus_x;
    s.lens[1]=-float(h)/ph/pane->object_focus_y;
    s.lens[2]=-float(video.crtc_x()+(w-rt::Video::W)/2+pane->center[0])/pane->object_focus_x;
    s.lens[3]=float(384-pane->center[1]+video.crtc_y())/pane->object_focus_y;
    for(int j=0;j<3;++j)std::copy_n(basis->object_matrix+j*3,3,s.axis[j]);
    s.region[0]=(left+right)*.5f; s.region[1]=2.f/(right-left); s.region[3]=1;
    struct Pick { float distance; const rt::GeoPoly *p; };
    Pick selected[64]; int n=0;
    for (const auto &p:polys) {
        if(p.window!=pane->window || p.num_vertices<3 || p.local_texture || p.object_focus_x<1 || p.object_focus_y<1) continue;
        bool car=p.mobile_key.slot && p.mobile_key.part && !painted_vehicle_shadow(p);
        bool terrain=track==2?(p.object_oba>=0xa10000 && p.object_oba<0xa70000):
                     track==1?nightona::canyon::terrain(p):(p.object_oba>=0x800000 && p.object_oba<0x818000);
        if(!car && (p.mobile_key.part || !terrain))continue;
        const int mode=(p.texheader[0]>>13)&3;
        if(mode==1 || (!car && mode<2))continue;
        float d=10000,lo=1.e6f,hi=-1.e6f;
        for(int k=0;k<p.num_vertices;++k){
            const auto &v=p.v[k];
            float x=v.x/p.object_focus_x,y=v.y/p.object_focus_y,z=v.p[0]-2.5f;
            float altitude=x*s.axis[1][0]+y*s.axis[1][1]+z*s.axis[1][2];
            lo=std::min(lo,altitude);hi=std::max(hi,altitude);
            d=std::min(d,x*x+y*y+z*z);
        }
        if(d>324 || (!car && hi-lo<.35f))continue;
        // Keep some room for the nearest barriers even when a car fills the view.
        float score=d+(car?4.f:0.f);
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
            t.tint[3]=p.mobile_key.slot?1.f:0.f;
        }
    }
    s.region[2]=float(used);
}
