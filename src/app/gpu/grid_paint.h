// Private daytime courses. Paint sticks to the same triangles as the asphalt.
// Local coordinates are measured from each visible stripe, not the timing gate.
namespace grid_paint {
struct Mark { float x,y,z,fx,fz,half_width,skew; };
constexpr Mark starts[] = {
    {-332.f,25.059f,-27.32f, 0.f,1.f, 9.73f,0.f},        // Desert City
    {-165.82f,20.39f,-122.75f,-.855194f,-.518308f,11.08f,.009f}, // National Park
    {-6.69f,0.f,160.f,-1.f,0.f,11.19f,0.f},             // Circuit Pixie
    {240.80f,0.f,60.f,-1.f,0.f,16.26f,-.011f},          // Rin Rin Rink
    {-519.27f,41.f,150.f,1.f,0.f,13.74f,0.f},           // Mermaid Lake
};
template<class V> inline void bind(const rt::GeoPoly& poly, V* verts, int id) {
    if (id<3 || id>7 || poly.source_num_vertices<3 || poly.object_direct ||
        (poly.object_oba&0x01800000u)!=0x00800000u || poly.mobile_key.part || poly.local_texture) return;
    const auto& a=starts[id-3];
    const auto local=[&](float x,float z) {
        x-=a.x; z-=a.z;
        float u=x*a.fz-z*a.fx;
        return std::array<float,2>{x*a.fx+z*a.fz+u*a.skew,u};
    };
    float lo=1.e9f,hi=-1.e9f,left=1.e9f,right=-1.e9f;
    for(int k=0;k<poly.source_num_vertices;k++){
        const auto& v=poly.source_v[k];
        if (std::abs(v[1]-a.y)>.65f) return;
        const auto [s,u]=local(v[0],v[2]);
        lo=std::min(s,lo);hi=std::max(s,hi);
        left=std::min(u,left);right=std::max(u,right);
    }
    if (right < -a.half_width || left > a.half_width || right-left<3.f ||
        hi < (id==4 ? -7.4f : -.35f) || lo > 2.7f) return;
    // RGB is unused on these textured faces. Keep original depth, UV and shadow data.
    for(int k=0;k<poly.num_vertices;k++){
        auto [s,u]=local(poly.v[k].ox,poly.v[k].oz);
        verts[k].r=s*verts[k].ooz;
        verts[k].g=u*verts[k].ooz;
        verts[k].b=-float(id);
        verts[k].a=a.half_width;
    }
}
}

