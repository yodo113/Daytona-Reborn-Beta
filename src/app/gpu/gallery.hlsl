// Original arcade cloud colour is already in the glint pass. Attenuate it under
// cover BEFORE blending the reflected gallery, not just in the second reflection.
float3 roadFrame(float3 q) {
    return float3(dot(q.xz,float2(.8660254,.5)),q.y,dot(q.xz,float2(.5,-.8660254)));
}
float tunnelCoverage(float3 q) {
    return smoothstep(-192.,-158.,q.z)*(1.-smoothstep(208.,235.,q.z))*
        (1.-smoothstep(11.,19.,abs(q.x-212.)))*smoothstep(70.,90.,q.y);
}
float3 galleryCeiling(float3 pos,float3 world,float3 dir,float3 ceiling,float hit,float limit,
                      float3 local,out float3 emitted) {
    float3 q=roadFrame(world);
    emitted=0.;
    // The plane fills holes where the arcade front camera has already culled
    // the ceiling behind the driver. Keep the actual vaulted geometry when hit.
    float t=hit>.5?limit:clamp(cab[2].w/max(.32,dir.y),2.,17.);
    float3 station=roadFrame(world+dir*t);
    float pitch=abs(frac(station.z/19.+.5)-.5)*19.;
    float across=min(abs(station.x-204.2),abs(station.x-217.4));
    float broad=exp2(-pitch*pitch*.027);
    float bank=1.-smoothstep(6.,19.,abs(station.x-217.));
    float3 ambient=float3(.47,.41,.34)+float3(.87,.56,.28)*broad*(.48+.52*bank);
    float3 base=lerp(float3(.28,.25,.23),ceiling,hit*.75);
#ifdef GLASS_NIGHT
    float lens=(1.-smoothstep(.15,.68,across))*(1.-smoothstep(1.58,2.45,pitch));
    emitted=float3(1.,.73,.38)*(.53*lens+.11*exp2(-across*across*.50)*broad);
    return base*ambient;
#else
    return base*(.85+.18*broad);
#endif
}
