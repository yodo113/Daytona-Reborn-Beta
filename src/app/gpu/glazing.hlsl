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
    float4 glassLens, glassAxes[3], glassRegion, cab[4];
    float4 mirrorLights[64];
    GlassFace glassMesh[112];
    float4 rearFit, frontFit, roofFit;
};
float skyNoise(float2 p) {
    float2 b=floor(p),f=frac(p);
    f=f*f*(3.-2.*f);
    float4 k=dot(b,float2(1.,83.))+float4(0.,1.,83.,84.);
    float4 h=frac(sin(k)*4375.79);
    return lerp(lerp(h.x,h.y,f.x),lerp(h.z,h.w,f.x),f.y);
}
#include "interior.hlsl"
#include "gallery.hlsl"
#ifdef GLASS_NIGHT
#include "mirror_light.hlsl"
#endif
// Front rays see the dashboard, a recessed seat and the front cage hoop.
// Coordinates are fitted to the windscreen edges of each model, not the
// rear window of the original car. Positive Z points towards the hood.
float3 windshieldInterior(float3 p, float3 v, float3 tint, float strength) {
    float side=(.64-sign(v.x)*p.x)/max(.0001,abs(v.x));
    float dash=(p.y-.84)/max(.0001,-v.y);
    float back=(p.z+.43)/max(.0001,-v.z);
    float limit=max(.001,min(min(dash,back),side));
    float3 q=p+limit*v;
    float3 panel=float3(.041,.058,.085);
    if(dash<min(side,back)) {
        panel+=.053+.037*saturate(q.z);
        panel+=.045*(1.-smoothstep(.002,.015,abs(q.z-.45)));
    }else if(back<side) {
        float seat=(1.-smoothstep(.112,.15,abs(abs(q.x)-.29))) *
            (1.-smoothstep(1.05,1.10,q.y));
        panel+=seat*float3(.045,.055,.074);
    }else panel+=float3(.035,.04,.052);
    BarHit h;
    h.t=limit;h.coverage=0.;h.light=0.;
    float aa=.003;
    pipeHit(p,v,float3(-.49,1.19,.056),float3(.49,1.19,.056),.024,aa,h);
    [unroll] for(int k=-1;k<=1;k+=2) {
        pipeHit(p,v,float3(k*.48,1.19,.056),float3(k*.60,.80,.59),.025,aa,h);
        pipeHit(p,v,float3(k*.48,1.19,.056),float3(k*.47,1.16,-.41),.02,aa,h);
    }
    float3 view=lerp(panel,float3(.57,.64,.72)*h.light,h.coverage*strength);
#ifdef GLASS_NIGHT
    view*=.54;
#endif
    return saturate(.34*tint+.81*view);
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
    float3 offset=pos-cab[3].xyz;
    float3 local=float3(dot(offset,cab[0].xyz),dot(offset,cab[1].xyz),dot(offset,cab[2].xyz));
    bool fitted=rearFit.x>0. || frontFit.x>0.;
    bool front=fitted && local.z>0.5*(roofFit.x+roofFit.y);
    float4 pane=front ? frontFit : rearFit;
    float edge=clamp((pos.x-glassRegion.x)*glassRegion.y,-1.,1.);
    if (fitted) {
        // Curvature stays fixed to the rolled edges as the camera circles
        // the car or clips one edge of the window.
        float h=saturate((local.y-pane.y)/max(.01,pane.z-pane.y));
        float radius=lerp(pane.x,front?roofFit.w:roofFit.z,h);
        edge=clamp(local.x/max(.1,radius),-1.,1.);
        norm=normalize(norm+cab[0].xyz*edge*(.028+.16*edge*edge));
    }else{
        float roll=smoothstep(.33,.99,abs(edge));
        norm=normalize(norm+float3(edge*(.06+.96*roll),-.92*roll,.18*roll));
    }
    float3 lensNormal=norm;
    if(cab[1].w==2. && cab[3].w>.001) {
        float slope=clamp((dot(pos-cab[3].xyz,cab[1].xyz)-1.06)*1.26,-.23,.23);
        lensNormal=normalize(norm+slope*cab[1].xyz+.34*edge*cab[0].xyz);
    }
    float3 ray=reflect(normalize(pos),lensNormal);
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
    bool car=false, vault=false;
    float3 bare=0.;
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
        vault=t.tint.w<-.5;
        bare=sampleColor;
#ifdef GLASS_NIGHT
        sampleColor*=float3(.35,.42,.54);
#endif
        environment=lerp(sampleColor,sky,smoothstep(9.,18.,hit));
    }
    float grazing=1.-saturate(-dot(normalize(pos),norm));
    float weight=.20+.14*grazing*grazing+.08*abs(edge);
    if(best<18.)weight+=car?.12:.075;
    float3 shine=0.;
    float3 world=float3(dot(pos,glassAxes[0].xyz)+glassAxes[0].w,
                        dot(pos,glassAxes[1].xyz)+glassAxes[1].w,
                        dot(pos,glassAxes[2].xyz)+glassAxes[2].w);
    if(cab[1].w==2.) {
        float cover=tunnelCoverage(roadFrame(world));
        if(cover>0. || vault) {
            float3 emit=0.;
            float3 roof=galleryCeiling(pos,world,dir,bare,vault?1.:0.,best,local,emit);
            float fade=max(cover,vault?.85:0.);
            if(!car && (vault || best>=17.99 || dir.y>.6)) {
                environment=lerp(environment,roof,fade);
                shine=emit*fade;
            }
            c.rgb=lerp(c.rgb,float3(.105,.11,.13)+.39*roof,fade);
            weight=lerp(weight,.57,fade);
        }
    }
#ifdef GLASS_NIGHT
    if(cab[1].w==3. && cab[3].w>.001 && local.z< -1.1)shine+=bridgeShine(pos,norm,local,best);
    if (car) {
        // Keep existing bright paint, headlamp and red lens texels. No screen-space sprites.
        float white=smoothstep(.74,.96,min(bare.r,min(bare.g,bare.b)));
        float red=smoothstep(.55,.90,bare.r)*saturate(bare.r-max(bare.g,bare.b));
        shine+=bare*(.24*white+.16*red)*(1.-smoothstep(3.,12.,best));
    }
#endif
    [branch] if (fitted) {
        float3 rayCar=float3(dot(pos,cab[0].xyz),dot(pos,cab[1].xyz),dot(pos,cab[2].xyz));
        float dz=front ? pane.w-roofFit.y : roofFit.x-pane.w;
        float3 scale=float3((front?.69:.62)/max(.1,pane.x),
                            .33/max(.08,pane.z-pane.y),(front?.69:.55)/max(.08,dz));
        float3 origin=(local-float3(0.,pane.y,pane.w))*scale+float3(0.,.93,front?.83:-1.73);
        float3 sight=normalize(rayCar*scale);
        // Retain some of the console tint below the reflected scenery.
        // Mesh UVs are from this car, including each curved outer panel.
        float3 tint=float3(.09,.145,.225)+.27*saturate(c.rgb);
        float strength=saturate(cab[3].w);
        if(front) {
            c.rgb=windshieldInterior(origin,sight,tint,strength);
        } else {
            c.rgb=tint;
            if(sight.z>.001 && strength>.001)
                c.rgb=lerp(tint,interior(origin,sight,tint),strength);
        }
        weight=saturate(weight+.115+.13*grazing*grazing);
    } else if (cab[3].w>.001) {
        float3 origin=local;
        float3 sight=normalize(float3(dot(pos,cab[0].xyz),dot(pos,cab[1].xyz),dot(pos,cab[2].xyz)));
        if(origin.z< -1.1 && sight.z>.1) {
            c.rgb=lerp(c.rgb,interior(origin,sight,c.rgb),saturate(cab[3].w));
            weight*=1.03;
        }
    }
    // Transmission through the rear pane only. Midpoint keeps the old appearance.
    // Tint attenuates the interior before adding reflections and lamps.
    float opacity=front ? .5 : saturate((glassRegion.w-1.)*.01);
    float clearAmount=saturate(1.-2.*opacity);
    float darkAmount=saturate(2.*opacity-1.);
    c.rgb=lerp(c.rgb, saturate(c.rgb*1.24), clearAmount);
    c.rgb=lerp(c.rgb, float3(.024,.04,.061), darkAmount);
    weight*=1.-.72*clearAmount;
    c.rgb=lerp(c.rgb,environment,weight);
    c.rgb+=(1.-saturate(c.rgb))*shine;
    return c;
}
