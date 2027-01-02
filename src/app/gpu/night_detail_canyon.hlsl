// Lights are fixed in circuit space. Gallery stations follow the actual
// tunnel axis, so the same lamps light the floor, walls and passing cars.
float3 canyonSurface(float3 albedo,float3 p,float tag) {
    float3 illumination=float3(.245,.32,.48), emission=0.;
    int2 cell=clamp(int2(floor((p.xz+float2(1200.,720.))/120.)),int2(0,0),int2(19,11));
    uint4 packed=lightGrid[cell.y*20+cell.x];
    [loop] for (int n=0;n<16;++n) {
        uint id=(packed[n/4]>>((n%4)*8))&255;
        if (!id) break;
        float4 light=pool[id-1];
        float3 d=p-light.xyz;
        float3 scaled=d/float3(85.,30.,85.);
        float w=saturate(1.-dot(scaled,scaled));
        float3 color=lerp(float3(.57,.70,.92),float3(1.01,.59,.29),light.w);
        illumination+=color*w*w*.77;
        // Only upright scenery can carry a lens. A pool still lights the
        // asphalt through illumination, including in the banked SEGA bend.
        if (tag==26. || tag==28.) {
            float lens=saturate(1.-dot(d.xz,d.xz)/2.4-d.y*d.y/.14);
            float bounce=exp2(-dot(d,d)*.13);
            emission+=.14*bounce*color + lens*lerp(color,float3(1.27,1.14,.77),smoothstep(.40,.92,lens));
        }
    }
    float across=dot(p.xz,float2(.8660254,.5));
    float along=dot(p.xz,float2(.5,-.8660254));
    float gallery=smoothstep(-192.,-158.,along)*(1.-smoothstep(208.,235.,along))
                 *(1.-smoothstep(11.,19.,abs(across-212.)))*smoothstep(70.,90.,p.y);
    if (gallery>0.) {
        float station=abs(frac(along/19.+.5)-.5)*19.;
        float fixture=exp2(-station*station*.027);
        float bank=1.-smoothstep(6.,19.,abs(across-217.));
        float3 tunnel=float3(.47,.41,.34)+float3(.87,.56,.28)*fixture*(.48+.52*bank);
        illumination=lerp(illumination,tunnel,gallery);
        if (tag==27.) {
            float pair=min(abs(across-204.2),abs(across-217.4));
            float aa=clamp(fwidth(across),.06,.7);
            float lens=(1.-smoothstep(.23,.23+aa,pair))*(1.-smoothstep(1.7,2.25,station));
            float filament=1.-smoothstep(.025,.15+aa,pair);
            emission+=gallery*(lerp(float3(1.,.73,.38),float3(1.32,1.20,.82),filament)*lens+
                              float3(1.,.73,.38)*.18*exp2(-pair*pair*.68)*fixture);
        }
    }
    if (tag==28.) {
        float amber=smoothstep(.06,.32,albedo.r-albedo.b)*smoothstep(.025,.14,albedo.g-albedo.b);
        emission+=amber*float3(.62,.23,.035);
    }
    night_emit=emission*((tag==26. || tag==28.)?.71:1.);
    return saturate(albedo*illumination+emission);
}
