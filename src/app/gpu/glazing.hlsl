// Compile only into the optional D3D12 polygon shaders. The base pass
// already applied the arcade transparency test and resolved HUD/decals.
struct GlassFace {
    float4 origin, e1, e2, uv;
    uint4 material;
    float4 tint;
};
#ifdef GLASS_NIGHT
cbuffer GlassScene : register(b1,space3) {
#else
cbuffer GlassScene : register(b0,space3) {
#endif
    float4 glassLens, glassAxes[3], glassRegion;
    GlassFace glassMesh[112];
};
float skyNoise(float2 p) {
    float2 b=floor(p),f=frac(p);
    f=f*f*(3.-2.*f);
    float4 k=dot(b,float2(1.,83.))+float4(0.,1.,83.,84.);
    float4 h=frac(sin(k)*4375.79);
    return lerp(lerp(h.x,h.y,f.x),lerp(h.z,h.w,f.x),f.y);
}
float4 ps_poly(PolyOut i) : SV_Target {
    bool glass=(i.info.x&0x80000000u)!=0;
    i.info.x&=0x7fffffffu;
    float4 c=glassOriginal(i);
    [branch] if (!glass || glassRegion.w<.5) return c;
    float3 pos=float3(i.pos.xy*glassLens.xy+glassLens.zw,1.)/max(i.oz.x,.001);
    float3 norm=cross(ddx(pos),ddy(pos));
    float n2=dot(norm,norm);
    if(!(n2>1.e-22))return c;
    norm*=rsqrt(n2);
    if(dot(norm,pos)>0)norm=-norm;
    float edge=clamp((pos.x-glassRegion.x)*glassRegion.y,-1.,1.);
    // Small cylindrical curvature, stronger near the two rolled edges.
    float roll=smoothstep(.33,.99,abs(edge));
    norm=normalize(norm+float3(edge*(.06+.96*roll),-.92*roll,.18*roll));
    float3 ray=reflect(normalize(pos),norm);
    float3 dir=float3(dot(ray,glassAxes[0].xyz),dot(ray,glassAxes[1].xyz),dot(ray,glassAxes[2].xyz));
    float2 skyUV=dir.xz/(.32+abs(dir.y))*float2(2.1,3.7);
    float mist=smoothstep(.46,.76,.72*skyNoise(skyUV)+.28*skyNoise(2.6*skyUV));
#ifdef GLASS_NIGHT
    float3 sky=lerp(float3(.17,.23,.35),float3(.046,.084,.175),saturate(dir.y))+.105*mist;
#else
    float3 sky=lerp(float3(.83,.89,.96),float3(.18,.48,.86),saturate(dir.y*1.3));
    sky=lerp(sky,float3(.96,.97,1.),mist*.83);
#endif
    float best=18.;
    float3 environment=sky;
    bool car=false;
    [loop] for(uint j=0;j<(uint)glassRegion.z;++j) {
        GlassFace t=glassMesh[j];
        float3 a=cross(ray,t.e2.xyz);
        float det=dot(t.e1.xyz,a);
        if(abs(det)<1.e-6) continue;
        float3 d=pos-t.origin.xyz;
        float u=dot(d,a)/det;
        if(u<0. || u>1.)continue;
        float3 q=cross(d,t.e1.xyz);
        float v=dot(ray,q)/det;
        if(v<0. || v+u>1.)continue;
        float hit=dot(t.e2.xyz,q)/det;
        if(hit<.075 || hit>=best)continue;
        uint mode=t.material.x&3u;
        float3 sampleColor=t.tint.rgb;
        if(mode>=2u){
            float2 uv=float2(t.origin.w,t.e1.w)+t.uv.xy*u+t.uv.zw*v;
            bool cut=mode==3;
            int mip=min(int((t.material.x>>12u)&31u),hit>7.?2:1);
            uint tex=fetch_texel(t.material,mip,to_s32(uv.x*256.),to_s32(uv.y*256.),cut,float2(2.,2.));
            if(cut && tex<0x00400000u)continue;
            PolyOut surface=i; surface.info=t.material; surface.more.y=uint(t.e2.w);
            sampleColor=palette_rgb(surface,tex&255u);
        }
        best=hit;
        car=t.tint.w>.5;
#ifdef GLASS_NIGHT
        sampleColor*=float3(.35,.42,.54);
#endif
        environment=lerp(sampleColor,sky,smoothstep(9.,18.,hit));
    }
    float grazing=1.-saturate(-dot(normalize(pos),norm));
    float weight=.20+.14*grazing*grazing+.08*abs(edge);
    if(best<18.)weight+=car?.12:.075;
    c.rgb=lerp(c.rgb,environment,weight);
    return c;
}
