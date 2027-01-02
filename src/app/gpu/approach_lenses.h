#pragma once
namespace nightona {
template<size_t N>
inline void lit_approach(std::vector<rt::GeoPoly>& out,const rt::GeoPoly& cam,
                         ServiceLight& u,const Point (&path)[N],float exposure) {
    static_assert(N>=2 && N<=9);
    constexpr float spacing=20.f;
    float distance=0,next=8;
    float nearest=1.e9f;
    const auto m=cam.object_matrix;
    const float eyeX=-m[0]*m[9]-m[1]*m[10]-m[2]*m[11];
    const float eyeZ=-m[6]*m[9]-m[7]*m[10]-m[8]*m[11];
    for(size_t i=0;i<N;i++){
        auto a=path[i];
        auto q=u.path[i];
        q[0]=a.x;q[1]=a.y;q[2]=a.z;q[3]=distance;
        if(i+1==N)break;
        auto b=path[i+1];
        float dx=b.x-a.x,dz=b.z-a.z,len=std::sqrt(dx*dx+dz*dz);
        if(len<.01f)continue;
        dx/=len;dz/=len;
        float along=std::clamp((eyeX-a.x)*dx+(eyeZ-a.z)*dz,0.f,len);
        float ex=eyeX-a.x-along*dx,ez=eyeZ-a.z-along*dz;
        nearest=std::min(nearest,ex*ex+ez*ez);
        for(;next<distance+len;next+=spacing){
            float t=next-distance;
            Point base{a.x+t*dx,a.y+(b.y-a.y)*t/len,a.z+t*dz};
            auto end=path[N-1];
            float endX=base.x-end.x,endZ=base.z-end.z;
            if(endX*endX+endZ*endZ<11.f*11.f)continue;
            ServiceBay post{base,dx,dz,exposure};
            auto at=[&](float z,float y,float x){return post.at(z,y,x);};
            Point root=at(0,0,10.25f);
            if((root.x-eyeX)*(root.x-eyeX)+(root.z-eyeZ)*(root.z-eyeZ)>180.f*180.f)continue;
            // Set posts behind the outer edge, with a short cantilever inward.
            quad(out,cam,{at(-.08f,-.24f,10.25f),at(.08f,-.24f,10.25f),at(.08f,6.42f,10.25f),at(-.08f,6.42f,10.25f)},0x318b);
            quad(out,cam,{at(0,-.24f,10.17f),at(0,-.24f,10.33f),at(0,6.42f,10.33f),at(0,6.42f,10.17f)},0x2108);
            quad(out,cam,{at(0,6.27f,10.3f),at(0,6.27f,8.22f),at(0,6.42f,8.22f),at(0,6.42f,10.3f)},0x318b);
            quad(out,cam,{at(-.52f,5.91f,8.67f),at(.52f,5.91f,8.67f),at(.52f,6.38f,8.24f),at(-.52f,6.38f,8.24f)},pit_lens);
            // A single crossing section of the same bulb. Its centre and
            // depth coincide with the original lens even when seen end-on.
            const size_t countBefore=out.size();
            quad(out,cam,{at(0,5.915f,8.22f),at(0,5.915f,8.69f),
                          at(0,6.375f,8.69f),at(0,6.375f,8.22f)},pit_lens);
            if(out.size()!=countBefore) {
                // Inner glass only, the outer face already carries the rim.
                for(int k=0;k<4;++k){
                    auto &vert=out.back().v[k];
                    vert.p[1]=4.f+.56f*(vert.p[1]-4.f);
                    vert.p[2]=4.f+.56f*(vert.p[2]-4.f);
                }
            }
        }
        distance+=len;
    }
    if(nearest<190.f*190.f){
        u.lane[0]=float(N);u.lane[1]=exposure;u.lane[2]=9.9f;u.lane[3]=spacing;
    }
}
}
