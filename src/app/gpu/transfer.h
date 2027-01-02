// Six signed lobes in object space. The arcade mesh supplies intensity
// (including its time-varying light), never texture, silhouette or UVs.
struct Samples {
 float energy[6]{}, coverage[6]{}, all{}, area{};
 void add(const Plane& p,float light){
    // Disregard inward trim and transparent duplicate lettering.
    if(!(p.area>0.f) || p.n[0]*p.xyz[0]+p.n[1]*(p.xyz[1]-.54f)+p.n[2]*p.xyz[2]<.03f)return;
    float a=std::min(p.area,.42f);
    area+=a;all+=light*a;
    for(int j=0;j<3;j++){
       float x=p.n[j]; int k=2*j+(x<0);
       float w=a*x*x*x*x;
       energy[k]+=w*light;coverage[k]+=w;
    }
 }
 bool fit(float lobes[6]) const{
    if(!(area>1.5f&&all>area))return false;
    float avg=all/area;
    for(int k=0;k<6;k++){
       // Smoothly attenuate a lobe with poor coverage from the arcade view.
       float sample=(energy[k]+.24f*avg)/(coverage[k]+.24f);
       lobes[k]=std::clamp((sample-avg)/std::max(90.f,avg),-.8f,.8f);
    }
    return true;
 }
};
struct Metrics {
 unsigned count{},changed{};
 float before{},after{},area{};
 float flanks[2][3]{};
 float maxChange{};
};
inline Metrics relight(garage::Shell& shell,const Scene& input,float strength){
 Metrics stats{};
 if(shell.current!=21 || !shell.car || strength<=0)return stats;
 Samples samples{};
 for(const auto& p:input)if(owner(p)){
    if(garage::cockpit(p))return {};
    if((p.texheader[0]&0x2000u) || p.local_texture)continue;
    samples.add(getPlane(p),float(p.luma));
 }
 float lobes[6];
 if(!samples.fit(lobes))return stats;
 struct Item{rt::GeoPoly* face;float contrast;float area;int side;};
 // Measured 113 painted panels. Fail closed on another mesh layout.
 std::array<Item,256> items;
 float weighted=0;
 for(auto& p:shell.scene)if(panel(p)){
    auto plane=getPlane(p);
    if(plane.area<=0.f)continue;
    // CCE Magic packs have opposite winding to the cabinet. Use intact
    // object coordinates after the impact deformation and before clipping.
    for(auto& n:plane.n)n=-n;
    if(plane.n[1]<-.65f && plane.xyz[1]<.28f)continue; // floor pan
    if(stats.count==items.size())return {};
    float response=0;
    for(int j=0;j<3;j++){
       float x=plane.n[j];
       response+=x*x*lobes[2*j+(x<0)];
    }
    int side=std::abs(plane.n[0])>.85f ? int(plane.n[0]<0) : -1;
    items[stats.count++]={&p,response,plane.area,side};
    weighted+=plane.area*float(p.luma)*response;
    stats.before+=plane.area*float(p.luma);stats.area+=plane.area;
 }
 if(stats.before<=0 || stats.count<20)return {};
 const float mean=weighted/stats.before;
 // Center the change on the original area-weighted brightness. Reduce all
 // gains together to keep highlights, dark panels and hue in range.
 float gain=std::clamp(strength,0.f,.8f);
 for(unsigned i=0;i<stats.count;i++){
    const auto& x=items[i];
    const float d=x.contrast-mean;
    if(d<-.0001f)gain=std::min(gain,-.31f/d);
    if(d>.0001f)gain=std::min(gain,std::min(.37f,155.f/std::max(1.f,float(x.face->luma))-1.f)/d);
 }
 for(unsigned i=0;i<stats.count;i++){
    const auto& x=items[i];
    const float initial=float(x.face->luma);
    x.face->luma=uint8_t(std::clamp(initial*(1.f+gain*(x.contrast-mean))+.5f,1.f,155.f));
    float result=float(x.face->luma);
    stats.after+=x.area*result;
    stats.changed+=initial!=result;
    stats.maxChange=std::max(stats.maxChange,std::abs(result-initial));
    if(x.side>=0){
       stats.flanks[x.side][0]+=x.area;
       stats.flanks[x.side][1]+=x.area*initial;
       stats.flanks[x.side][2]+=x.area*result;
    }
 }
 return stats;
}
inline void apply(garage::Shell& shell,const Scene& input){
 static const float strength=[](){auto p=std::getenv("RUA_MAGIC_LIGHT");return p?std::clamp(std::atoi(p),0,80)*.01f:22.f*.01f;}();
 static auto* f=[](){auto path=std::getenv("RUA_LIGHT_LOG");return path?std::fopen(path,"w"):nullptr;}();
 if(nightona::requested()||!strength)return;
 const auto t0=std::chrono::steady_clock::now();
 const auto stats=relight(shell,input,strength);
 if(f){
   const auto ns=std::chrono::duration_cast<std::chrono::nanoseconds>(std::chrono::steady_clock::now()-t0).count();
   auto side=[&](int j,int k){return stats.flanks[j][k]/std::max(.00001f,stats.flanks[j][0]);};
   float area=std::max(.00001f,stats.area);
   std::fprintf(f,"%u,%u,%u,%.4f,%.4f,%.3f,%.3f,%.3f,%.3f,%.1f,%lld\n",shell.damage_state,stats.count,stats.changed,stats.before/area,stats.after/area,side(0,1),side(1,1),side(0,2),side(1,2),stats.maxChange,static_cast<long long>(ns));
 }
}
}
