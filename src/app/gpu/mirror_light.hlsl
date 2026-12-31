// A finite strip on the bridge subtends a thin curve on the rolled rear window.
// Use the closest point on the segment to the reflected view ray.
float3 bridgeShine(float3 pos,float3 normal,float3 local,float blocker) {
    float tilt=clamp((local.y-1.055)*1.52,-.25,.25);
    float3 curved=normalize(normal+tilt*cab[1].xyz+.36*local.x*cab[0].xyz);
    float3 r=reflect(normalize(pos),curved);
    float3 light=0;
    [loop] for (int j=0;j<int(cab[0].w);++j) {
        float4 u=mirrorLights[2*j], v=mirrorLights[2*j+1];
        float3 p=u.xyz-pos,d=v.xyz-u.xyz;
        float3 lat=d-r*dot(r,d);
        float t=saturate(-dot(lat,p)/max(dot(lat,lat),1.e-7));
        float3 l=p+t*d;
        float range=dot(l,r);
        if(range<.6 || range>68.) continue;
        float gate=1.-smoothstep(36.,66.,range);
        bool strip=v.w>2.5;
        float radius=u.w+range*(strip?.011:.023);
        float3 err=(l-r*range)/radius;
        float rr=dot(err,err);
        if(rr>16.)continue;
        float core=exp2(-1.38*rr);
        float fall=strip?.017:.052;
        float3 color=v.w<1.5?float3(1.,.75,.47):float3(.60,.81,1.);
        float energy=(core*(strip?.32:.56)+fall*exp2(-rr*.34))*gate;
        light+=color*energy;
    }
    return min(light,.57)*smoothstep(.0,.07,local.y-.865)*(1.-smoothstep(1.18,1.25,local.y))*
           (blocker<2.5?.12:1.);
}
