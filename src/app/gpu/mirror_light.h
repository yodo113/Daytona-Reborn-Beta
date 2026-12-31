// Lens segments in view space. The first budget is reserved for fixed light
// sources, then the actual bridge strips. Ignore sky geometry and unlit posts.
inline void glass_lights(GlassScene& scene, const std::vector<rt::GeoPoly>& fixtures,
                         const rt::GeoPoly& cam) {
    auto const *m=cam.object_matrix;
    auto local=[&](float x,float y,float z) {
        return nightona::Point{m[9]+m[0]*x+m[3]*y+m[6]*z,
                               m[10]+m[1]*x+m[4]*y+m[7]*z,
                               m[11]+m[2]*x+m[5]*y+m[8]*z};
    };
    int n=0;
    auto add=[&](nightona::Point a,nightona::Point b,float radius,float tag) {
        if(n>=32)return;
        auto &s=scene.lights[n++];
        s[0]=a.x;s[1]=a.y;s[2]=a.z;s[3]=radius;
        s[4]=b.x;s[5]=b.y;s[6]=b.z;s[7]=tag;
    };
    for(auto &l:nightona::expert::lamps) {
        auto p=local(l.x,l.y,l.z);
        float dx=p.x,dy=p.y,dz=p.z-2.6f;
        if(dx*dx+dy*dy+dz*dz>65.f*65.f||p.y<.2f)continue;
        add(p,p,1.05f,l.warm>.5f?1.f:2.f);
    }
    for (auto &p:fixtures) {
        if(p.num_vertices!=4 || p.object_focus_x<1 || p.object_focus_y<1)continue;
        auto k=p.local_solid_palette;
        bool cable=k==nightona::expert::cable_lens;
        if(!cable && k!=nightona::lamp_bulb && (k<0x76e1||k>0x76e4))continue;
        auto mid=[&](int i,int j) {
            auto &u=p.v[i],&v=p.v[j];
            return nightona::Point{(u.x+v.x)*.5f/p.object_focus_x,(u.y+v.y)*.5f/p.object_focus_y,(u.p[0]+v.p[0])*.5f};
        };
        auto a=mid(0,3), b=mid(1,2);
        if(std::min(a.z,b.z)>69.f || std::max(a.y,b.y)<.05f)continue;
        add(a,b,cable?.098f:(k==nightona::lamp_bulb?.68f:.30f),cable?3.f:(k==0x76e3?2.f:1.f));
    }
    scene.cabin[0][3]=float(n);
}
