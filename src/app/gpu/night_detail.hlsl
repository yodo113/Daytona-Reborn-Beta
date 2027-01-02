#define ps_poly day_surface
#define ps_tiles_back day_backdrop
#include "magic_base.hlsl"
#undef ps_poly
#undef ps_tiles_back
// La lumiere que la surface emet elle-meme (lampes, lentilles, neons,
// fenetres allumees), sans l'eclairage recu : seule source des halos.
static float3 night_emit=0;

cbuffer TrackLighting : register(b0, space3) {
    float4 worldAxis[3];
    float4 projection;
    float4 pool[48];
    uint4 lightGrid[240];
    float enabled, seconds;
    float2 padding;
    float4 decor[224];
    uint4 decorGrid[144];
    uint4 decorRefs[56];
    float4 groundSpots[48];
    float4 pitBay, pitForward;
    float4 helmets[6], beams[6];
    float4 pitPath[9], pitLane;
};
// Penombre de Beginner (0..1, reglage night_dim) : 0 = l'eclairage d'origine.
// Cause du depart trop eclaire : quatre lumieres empilees sans budget commun
// (clair de lune, flaques des mats qui se chevauchent, faisceaux de la
// tribune, voile des faisceaux dans l'air), chacune pouvant mener au blanc.
// La penombre baisse le clair de lune et fait partager aux flaques un seul
// budget (epaule douce), puis modere faisceaux et voile : les feux ressortent.
#define nightDim saturate(padding.x)
// Local coordinates are lateral distance, height relative to the panel and
// horizontal distance along its aim. Each half of a bank has its own axis.
struct FloodBank { float2 centre; float2 facing; };
static const FloodBank stadiumLights[2]={
    {float2(24.7,-212.25),float2(.415,.910)},
    {float2(277.65,-147.15),float2(-.811,.585)}
};
float3 bankVector(float3 v,FloodBank bank) {
    return float3(dot(v.xz,float2(bank.facing.y,-bank.facing.x)),v.y,dot(v.xz,bank.facing));
}
float3 lensPosition(FloodBank bank) { return float3(bank.centre.x,27.,bank.centre.y); }
float2 aperture(float forward) { return float2(3.6,4.25)+float2(.135,.095)*forward; }

float beamProfile(float3 local) {
    float2 uv=local.xy/aperture(max(local.z,0.));
    return 1.-smoothstep(.55,1.,dot(uv,uv));
}
float3 beamPoint(float3 local,float side) {
    return float3(local.x-side*(5.5+.17*local.z),local.y+.53*local.z,local.z);
}
float grandstand_beam(float3 p,FloodBank bank) {
    float3 local=bankVector(p-lensPosition(bank),bank);
    if (local.z<=0. || local.z>=79.) return 0.;
    return (beamProfile(beamPoint(local,-1.))+beamProfile(beamPoint(local,1.)))*
           smoothstep(0.,2.,local.z)*(1.-smoothstep(55.,79.,local.z));
}

// Clip the sight line to the six planes around one projector beam. Only the
// illuminated air between the eye and the first visible surface is integrated.
void clipPlane(float value,float slope,inout float2 interval) {
    if (abs(slope)<.00001) {
        if (value<0.) interval.y=-1.;
    } else {
        float t=-value/slope;
        if (slope>0.) interval.x=max(interval.x,t);
        else interval.y=min(interval.y,t);
    }
}
float airInBeam(float3 origin,float3 dir,float limit,float side) {
    float3 o=beamPoint(origin,side);
    float3 d=float3(dir.x-side*.17*dir.z,dir.y+.53*dir.z,dir.z);
    float2 span=float2(0.,limit);
    clipPlane(o.z,d.z,span);
    clipPlane(78.-o.z,-d.z,span);
    float2 w=aperture(o.z), dw=float2(.135,.095)*d.z;
    clipPlane(w.x-o.x,dw.x-d.x,span);
    clipPlane(w.x+o.x,dw.x+d.x,span);
    clipPlane(w.y-o.y,dw.y-d.y,span);
    clipPlane(w.y+o.y,dw.y+d.y,span);
    if (span.y<=span.x) return 0.;
    float density=0.;
    [unroll] for(int j=0;j<3;++j) {
        float3 q=o+d*lerp(span.x,span.y,(float(j)+.5)/3.);
        density+=beamProfile(q)*(1.-smoothstep(48.,78.,q.z))/(1.+.035*q.z);
    }
    return min(.32,density*(span.y-span.x)*.0052);
}
float3 viewRay(float2 pixel) {
    float3 v=float3(pixel*projection.xy+projection.zw,1.);
    return float3(dot(worldAxis[0].xyz,v),dot(worldAxis[1].xyz,v),dot(worldAxis[2].xyz,v));
}
// A pair of narrow sky beams mounted on the sign's crossbar. Integrate the
// visible segment only, so the lettering, cars and landscape can occlude it.
// Searchlight sweep: each beam swings across the sky (the side the track
// sees, about 33 degrees either way) and a little in depth, the two out of
// step so they cross. phase is the beam's angle in its 2.5-second cycle. Light only; the scenery and the race are untouched.
float carouselBeam(float3 eye,float3 direction,float limit,float side,float phase) {
    float3 o=eye-float3(314.+9.*side,28.25,99.);
    float2 slope=float2(side*.15+.50*sin(phase),.14+.12*cos(phase));
    float2 atEye=o.xz-o.y*slope;
    float2 along=direction.xz-direction.y*slope;
    const float spread=.072;
    float radius=.78+spread*o.y;
    float dr=spread*direction.y;
    float2 span=float2(0.,limit);
    clipPlane(o.y,direction.y,span);
    clipPlane(88.-o.y,-direction.y,span);
    clipPlane(radius-atEye.x,dr-along.x,span);
    clipPlane(radius+atEye.x,dr+along.x,span);
    clipPlane(radius-atEye.y,dr-along.y,span);
    clipPlane(radius+atEye.y,dr+along.y,span);
    if (span.y<=span.x) return 0.;
    float scatter=0.;
    [unroll] for(int j=0;j<3;++j) {
        float t=lerp(span.x,span.y,(float(j)+.5)/3.);
        float h=o.y+t*direction.y;
        float w=.78+spread*h;
        float2 uv=(atEye+t*along)/w;
        scatter+=(1.-smoothstep(.16,1.,dot(uv,uv)))*(1.-smoothstep(45.,88.,h))/(1.+.045*h);
    }
    return min(.34,scatter*(span.y-span.x)*.060);
}
float3 projectorAir(float3 ray,float depth) {
    float3 eye=float3(worldAxis[0].w,worldAxis[1].w,worldAxis[2].w);
    float rayLength=length(ray);
    float3 direction=ray/rayLength;
    float limit=depth*rayLength, light=0.;
    [unroll] for (int i=0;i<2;++i) {
        FloodBank bank=stadiumLights[i];
        float3 o=bankVector(eye-lensPosition(bank),bank);
        float3 d=bankVector(direction,bank);
        float3 offset=o-float3(0,-20,37);
        float t=clamp(-dot(offset,d),0.,limit);
        float3 closest=offset+d*t;
        if (dot(closest,closest)<52.*52.)
            light+=airInBeam(o,d,limit,-1.)+airInBeam(o,d,limit,1.);
    }
    float3 result=float3(.88,.92,1.)*min(light,.44);
    float3 delta=eye-float3(314.,72.,105.);
    float nearest=clamp(-dot(delta,direction),0.,limit);
    float3 separation=delta+nearest*direction;
    if (dot(separation,separation)<67.*67.) {
        // 2.5-second cycle: 24 whole turns in the 60-second clock, so the
        // wrap of seconds leaves no jump. The lamps are 115 degrees apart.
        float phase=seconds*2.5132741;
        float skyLamps=carouselBeam(eye,direction,limit,-1.,phase)+carouselBeam(eye,direction,limit,1.,phase+2.);
        result+=float3(.78,.86,1.)*min(skyLamps,.39);
    }
    return result;
}
#include "night_detail_seaside.hlsl"
// Angular sky detail, independent of viewport, light clock and vehicle motion.
float lunarGrain(float2 p) {
    float2 f=frac(p);
    f=f*f*(3.-2.*f);
    float2 a=floor(p);
    float4 h=frac((a.x+float4(0,1,0,1))*.1031+(a.y+float4(0,0,1,1))*.11369);
    h=frac(h*(h+33.33)*(h+7.63));
    return lerp(lerp(h.x,h.y,f.x),lerp(h.z,h.w,f.x),f.y)-.5;
}
float lunarBasin(float2 p,float2 centre,float2 radius) {
    float2 d=(p-centre)/radius;
    return 1.-smoothstep(.52,1.34,dot(d,d));
}
// xy centre on the disc, z radius, w strength (negative: flat dark floor).
static const float4 lunarCraters[19]={
    float4(-0.15,-0.56,0.09,1),
    float4(-0.34,0.115,0.1,1),
    float4(-0.6,0.1,0.045,0.8),
    float4(-0.65,0.37,0.04,0.9),
    float4(-0.08,0.77,0.075,-0.8),
    float4(-0.13,-0.79,0.125,0.55),
    float4(0.8,-0.1,0.085,0.6),
    float4(0.4,-0.27,0.075,0.7),
    float4(0.03,-0.13,0.105,0.5),
    float4(0.06,-0.31,0.065,0.7),
    float4(0.66,-0.46,0.11,0.6),
    float4(0.27,-0.6,0.06,0.7),
    float4(-0.58,-0.6,0.135,0.5),
    float4(-0.56,-0.29,0.08,0.6),
    float4(0.44,0.55,0.05,0.6),
    float4(0.12,-0.8,0.05,0.6),
    float4(0.46,-0.7,0.085,0.5),
    float4(-0.36,-0.43,0.05,0.6),
    float4(0.24,-0.42,0.095,0.4)
};
float lunarCrater(float2 p,float4 c) {
    // Foreshorten towards the limb, along the line from the disc centre.
    float l2=dot(c.xy,c.xy);
    float2 n=c.xy*rsqrt(l2);
    float2 v=p-c.xy;
    v=(v+n*dot(v,n)*(rsqrt(1.-l2)-1.))/c.z;
    float d=length(v);
    if (c.w<0.) return .20*c.w*(1.-smoothstep(.55,1.05,d));
    return c.w*((1.-smoothstep(0.,.34,abs(d-.92)))*(.085+.21*dot(v,float2(-.55,.835)))
               -.21*(1.-smoothstep(.35,1.,d)));
}
// Bright ejecta, broken into uneven streaks around a young crater.
float lunarSplash(float2 p,float4 c,float reach) {
    float2 v=p-c.xy;
    float l=length(v);
    float r=smoothstep(.02,.34,lunarGrain(v/max(.015,l)*4.2+float2(7.3,2.1)));
    float fade=saturate(1.-l/reach);
    return fade*sqrt(fade)*(.35+.65*r)*smoothstep(c.z*.8,c.z*1.3,l);
}
float3 moonOverCoast(float3 sky,float2 pixel,float cloud,out float emission) {
    // One fixed direction per skyline. Keep the bridge sightline clear of the right HUD.
    float3 aim=enabled>3.5 ? normalize(float3(-.54,.225,.79)) : normalize(float3(-.32,.21,.92));
    float3 centre=aim.x*worldAxis[0].xyz+aim.y*worldAxis[1].xyz+aim.z*worldAxis[2].xyz;
    emission=1.;
    if (centre.z<=.001) return sky;
    // Project the centre, then draw a circular disc in the camera plane. A cone
    // sampled directly on a wide rectilinear view becomes oval near the edge.
    float2 d=(pixel*projection.xy+projection.zw-centre.xy/centre.z);
    d.x*=abs(projection.y/projection.x);
    const float radius=.0686;
    float dist=length(d);
    float aa=.68*abs(projection.y);
    float halo=.085*exp2(-dist*dist*235.);
    // Moonlight caught by the clouds: strong beside the disc, faint further out.
    // Canyon's daytime clouds are flat and near white: lower, greyer light there.
    bool coast=enabled>3.5;
    float veil=coast ? smoothstep(.38,.90,cloud) : smoothstep(.42,1.12,cloud);
    float glow=.55*exp2(-dist*dist*45.)+.10*exp2(-dist*dist*9.);
    float3 air=sky+float3(.76,.84,.97)*halo+(coast ? float3(.50,.58,.74) : float3(.30,.32,.36))*veil*glow;
    emission=smoothstep(radius+aa,radius+aa+.007,dist);
    [branch] if (dist>radius+aa) return air;
    float2 north=worldAxis[1].xy;
    north*=rsqrt(max(.000001,dot(north,north)));
    float2 p=float2(dot(d,float2(north.y,-north.x)),dot(d,north))/radius;
    float limb=sqrt(saturate(1.-dot(p,p)));
    // Broad irregular maria; small rims and ejecta in the southern highlands.
    float2 warp=float2(lunarGrain(p*6.),lunarGrain(p*6.+13.75));
    float rock=lunarGrain(p*18.)+.45*lunarGrain(p*35.);
    float2 q=p+warp*.19+.055*rock;
    float west=max(lunarBasin(q,float2(-.29,.44),float2(.32,.26)),
                   lunarBasin(q,float2(-.61,.10),float2(.26,.45)));
    west=max(west,.85*lunarBasin(q,float2(-.32,-.20),float2(.21,.18)));
    float seas=max(lunarBasin(q,float2(.20,.36),float2(.186,.21)),
                   lunarBasin(q,float2(.39,.10),float2(.24,.18)));
    seas=max(seas,lunarBasin(q,float2(.72,.27),float2(.118,.12)));
    seas=max(seas,.80*lunarBasin(q,float2(.52,-.18),float2(.134,.135)));
    float mare=max(west,seas);
    float2 c=p+warp*.035;
    float relief=.24*lunarSplash(p,lunarCraters[0],1.05)+.20*lunarSplash(p,lunarCraters[1],.42)
                +.16*lunarSplash(p,lunarCraters[2],.22)+.20*lunarSplash(p,lunarCraters[3],.16);
    [unroll] for (int k=0;k<19;k++) relief+=lunarCrater(c,lunarCraters[k]);
    float tone=.60+.185*limb-.045*p.x+.15*rock+.12*warp.y+relief;
    float3 face=tone*lerp(float3(.995,.99,.945),float3(.56,.62,.70),mare);
    // A cloud crossing the disc softens it.
    face=lerp(face,air+float3(.30,.33,.38),.28*veil);
    return lerp(air,clamp(face,.0,.96),1.-smoothstep(radius-aa,radius+aa,dist));
}


// Beginner only. Waxing gibbous above the infield as the pack crosses the stripe.
// The axis is fixed in track space, so the moon can go behind the stands.
// The two cloud samples cross-fade while drifting, with no seam at 60 seconds.
float ovalCirrus(float2 p,float clock) {
    float f=frac(clock);
    float2 travel=float2(6.5,-.58);
    float a=lunarGrain(p-f*travel);
    float b=lunarGrain(p+(1.-f)*travel);
    return lerp(a,b,f*f*(3.-2.*f));
}
float3 beginnerMoon(float3 sky,float2 pixel,float cloud,out float emission) {
    emission=1.;
    const float3 aim=normalize(float3(.968,.246,-.032));
    float3 axis=aim.x*worldAxis[0].xyz+aim.y*worldAxis[1].xyz+aim.z*worldAxis[2].xyz;
    if(axis.z<=.001) return sky;
    float2 delta=pixel*projection.xy+projection.zw-axis.xy/axis.z;
    delta.x*=abs(projection.y/projection.x);
    float rr=dot(delta,delta);
    [branch] if(rr>.34) return sky;
    const float radius=.092;
    float dist=sqrt(rr);
    float aa=abs(projection.y)*.72;
    float2 up=worldAxis[1].xy;
    up*=rsqrt(max(1e-6,dot(up,up)));
    float2 p=float2(dot(delta,float2(up.y,-up.x)),dot(delta,up))/radius;
    float fade=1.-smoothstep(.17,.34,rr);
    float2 flow=float2(.62*p.x,2.8*(p.y+.14*p.x));
    float time=seconds/60.;
    float strand=ovalCirrus(flow+float2(2.3,-3.6),time)
          +.37*ovalCirrus(flow*2.45+float2(-6.5,1.2),time*2.);
    float haze=smoothstep(.34,.97,cloud);
    float silk=smoothstep(.05,.47,strand+.13*haze);
    float halo=exp2(-rr*32.)+.30*exp2(-rr*185.);
    float outer=exp2(-rr*12.)*fade;
    float3 air=sky+fade*halo*float3(.087,.137,.228)
        +outer*(.048+.19*haze+.122*silk)*float3(.52,.68,.91);
    float cover=1.-smoothstep(radius-aa,radius+aa,dist);
    [branch] if(cover<=0.) return air;
    emission=1.-cover;
    // Lighter limb, one cool night sliver and broad seas at arcade resolution.
    float limb=sqrt(saturate(1.-dot(p,p)));
    float light=dot(float3(p,limb),normalize(float3(.78,.24,.59)));
    float2 q=float2(.946*p.x+.324*p.y,-.324*p.x+.946*p.y);
    float2 warp=float2(lunarGrain(q*5.7),lunarGrain(q*6.1+13.75));
    float rock=lunarGrain(q*16.)+.42*lunarGrain(q*34.);
    float2 g=q+warp*.18+.05*rock;
    float basin=max(lunarBasin(g,float2(-.29,.44),float2(.32,.26)),
                    lunarBasin(g,float2(-.61,.10),float2(.26,.45)));
    basin=max(basin,.88*lunarBasin(g,float2(-.32,-.20),float2(.21,.18)));
    basin=max(basin,lunarBasin(g,float2(.20,.36),float2(.19,.22)));
    basin=max(basin,lunarBasin(g,float2(.39,.10),float2(.255,.18)));
    basin=max(basin,.85*lunarBasin(g,float2(.54,-.16),float2(.148,.14)));
    float2 c=q+warp*.038;
    float ridges=.24*lunarSplash(c,lunarCraters[0],1.02)+.14*lunarSplash(c,lunarCraters[3],.58);
    [unroll] for(int k=0;k<19;++k) ridges+=lunarCrater(c,lunarCraters[k]);
    float albedo=.715+.182*rock+.105*warp.y+ridges;
    float3 rockColor=lerp(float3(1.,.949,.821),float3(.53,.58,.64),basin)*albedo;
    float3 dark=sky*.58+float3(.072,.104,.163)*albedo;
    float3 day=rockColor*(.72+.56*sqrt(saturate(light)));
    float3 moon=lerp(dark,day,smoothstep(-.047,.064,light+.075*rock));
    moon+=float3(.056,.074,.091)*pow(1.-limb,3.);
    float3 veil=air+float3(.14,.156,.195);
    moon=lerp(moon,veil,.28*silk+.085*haze);
    return lerp(air,clamp(moon,.0,.97),cover);
}

float4 ps_tiles_back(QuadOut i) : SV_Target {
    float4 day=day_backdrop(i);
    if (enabled<.5) return day;
    float cloud=dot(day.rgb,float3(.28,.55,.17));
    if (enabled>2.5) {
        float3 dir=normalize(viewRay(i.pos.xy));
        float horizon=1.-smoothstep(-.04,.45,dir.y);
        float3 sky=float3(.012,.023,.064)+horizon*float3(.046,.044,.074)
                   +cloud*float3(.060,.092,.17);
        float emission;
        sky=moonOverCoast(sky,i.pos.xy,cloud,emission);
        if (enabled>3.5) sky+=(1.-sky)*saturate(expertAir(viewRay(i.pos.xy),3000.));
        return float4(sky,emission);
    }
    float3 sky=float3(.009,.019,.052)+cloud*float3(.065,.083,.15);
    if (enabled>1.5) {
        float emission;
        sky=beginnerMoon(sky,i.pos.xy,cloud,emission);
        sky+=projectorAir(viewRay(i.pos.xy),2000.)*(1.-.40*nightDim);
        return float4(sky,emission);
    }
    return float4(sky,1);
}

float3 track_lighting(float3 p) {
    float2 cell=floor((p.xz+float2(400,240))/40);
    int2 index=clamp(int2(cell),int2(0,0),int2(19,11));
    uint4 packed=lightGrid[index.y*20+index.x];
    float warm=0,cool=0;
    [loop] for(int n=0;n<16;++n) {
        uint id=(packed[n/4]>>((n%4)*8))&255;
        if (!id) break;
        float4 site=pool[id-1];
        float3 delta=(p-site.xyz)*float3(1./44.,1./34.,1./44.);
        float influence=saturate(1-dot(delta,delta));
        influence*=influence;
        warm+=influence*site.w;
        cool+=influence*(1-site.w);
    }
    float3 pools=min(cool,1.2)*float3(.53,.54,.53) + min(warm,1.1)*float3(.68,.53,.36);
    pools/=1.+nightDim*.9*dot(pools,float3(.2126,.7152,.0722));
    return float3(.30,.345,.455)*(1.-.40*nightDim) + pools;
}

float grandstandExposure(float3 p) {
    float stands=0.;
    if (p.z< -78. && p.y<37.) {
        if (p.x> -17. && p.x<116.)
            stands=grandstand_beam(p,stadiumLights[0]);
        else if (p.x>172. && p.x<302.)
            stands=grandstand_beam(p,stadiumLights[1]);
    }
    return stands;
}

// Thirteen inset markers follow the inside edge as the apron opens out. The
// lens stays visible between sweeps and the amber spill sits on the pavement.
float pit_markers(float3 p) {
    float t=(p.x+245.)/5.;
    float k=clamp(floor(t+.5),0.,12.);
    float2 centre=float2(-245.+5.*k, -1.7-.53*k*5.+.012*k*k*5.);
    float2 d=p.xz-centre;
    float d2=dot(d,d);
    float timeSince=frac(seconds*.65-k/16.);
    float pulse=exp2(-timeSince*timeSince*225.);
    // Orient each projected dash along the changing tangent at pit entry.
    float2 forward=normalize(float2(1.,-.53+.024*k));
    float along=dot(d,forward), across=dot(d,float2(-forward.y,forward.x));
    float aa=clamp(fwidth(across),.035,.25);
    float dash=(1.-smoothstep(.25-aa,.25+aa,abs(across)))*(1.-smoothstep(.96,1.22,abs(along)));
    float halo=exp2(-d2*.48);
    // The approach arrow starts on the racing side of the divider and
    // points diagonally to the first yellow dash, towards the pit apron.
    float2 arrowDirection=normalize(float2(1.,.36));
    float2 v=p.xz-float2(-247.,-.9);
    float tip=dot(v,arrowDirection);
    float side=abs(dot(v,float2(-arrowDirection.y,arrowDirection.x)));
    float edge=clamp(fwidth(side),.04,.24);
    float head=(1.-smoothstep(.28-edge,.42+edge,abs(tip+1.12*side)))*(1.-smoothstep(2.08,2.4,side));
    float stem=(1.-smoothstep(.32-edge,.43+edge,side))*smoothstep(-7.3,-6.9,tip)*(1.-smoothstep(-.8,0.,tip));
    return saturate((.72+.28*pulse)*dash+(.10+.16*pulse)*halo+.98*max(head,stem));
}
float3 rock_light(float3 p,float3 normal) {
    float3 origin=float3(-251,7,147);
    float3 axis=normalize(float3(-293,42,120)-origin);
    float3 beam=p-origin;
    float along=dot(beam,axis);
    float3 offset=beam-along*axis;
    float cone=saturate(1.-dot(offset,offset)/max(1.,along*along*.43));
    float incidence=abs(dot(normal,normalize(origin-p)));
    return float3(.94,.75,.49)*cone*cone*smoothstep(0.,9.,along)*(.29+.90*incidence);
}
float band(float x,float width) {
    return 1.-smoothstep(width,width+.38,abs(x));
}
// The reflector panels repeat every eight world units. The opposite rail has
// reversed UVs. Both runs stop where the unlit gap interrupts the rail.
float amber_on_paint(float3 p, float3 normal, float railZ, float offset, int first, int last) {
    if (abs(p.z-railZ)>7.5) return 0.;
    int before=int(floor((p.x-offset)/8.));
    float light=0.;
    [unroll] for (int j=0; j<2; ++j) {
        int panel=before+j;
        if (panel<first || panel>last || panel==-5 || panel==-4) continue;
        float3 toward=float3(float(panel)*8.+offset,2.40,railZ)-p;
        float d2=dot(toward,toward);
        float fade=saturate(1.-d2/56.25);
        float facing=saturate(dot(normal,toward*rsqrt(max(d2,.01))));
        light+=fade*fade*(.26+.74*facing)/(1.+.10*d2);
    }
    return light;
}

#include "night_detail_canyon.hlsl"
// The floodlight lenses stay above the garage. Only the helmet beams move.
// Cones hit the surfaces at their reconstructed positions, including the crew,
// paint and tyres. Reflected light does not seed the emissive bloom pass.
// Shared art colours for the visible lamp, its bloom and its pool on the road.
static const float3 pitGold=float3(1.,.805,.155);
static const float3 workLamp=float3(1.,.935,.76);
float3 approachLight(float3 rgb,float3 p){
    // Smooth overlapping pools. The longitudinal phase comes from the
    // exact same distances as the lamp geometry. Keep adjacent track dark.
    float best=110.,along=0.,dy=0.;
    [loop] for(int k=1;k<(int)pitLane.x;++k){
        float4 a=pitPath[k-1],b=pitPath[k];
        float2 ab=b.xz-a.xz;
        float t=saturate(dot(p.xz-a.xz,ab)/max(dot(ab,ab),.001));
        float4 closest=lerp(a,b,t);
        float2 v=p.xz-closest.xz;
        float d=dot(v,v);
        if(d<best){best=d;along=closest.w;dy=p.y-closest.y;}
    }
    if(best>=pitLane.z*pitLane.z || dy<-.5 || dy>4.5)return rgb;
    // Match the post spacing, including the empty stretch before the garage.
    // Each pool falls off in both directions and reaches zero between lamps.
    float end=pitPath[(int)pitLane.x-1].w;
    float last=max(0.,floor((end-11.-8.)/pitLane.w));
    float post=8.+pitLane.w*clamp(round((along-8.)/pitLane.w),0.,last);
    float phase=along-post;
    float radius2=(phase*phase+1.29*best)/max(.30,1.-.145*max(0.,dy));
    float pool=exp2(-.045*radius2)*(1.-smoothstep(48.,97.,radius2));
    float fade=1.-smoothstep(110.,180.,distance(p.xz,float2(worldAxis[0].w,worldAxis[2].w)));
    float lane=fade*(1.-smoothstep(2.,4.5,dy))*smoothstep(-.5,-.15,dy);
    // Neutral exposure only on the very bright Canyon pavement. No colour
    // wash between lamps and no reduction in the paint or crew's exposure.
    float canyon=(enabled>2.5 && enabled<3.5)?1.:0.;
    float ground=(1.-smoothstep(.08,.58,abs(dy)))*(1.-smoothstep(18.,96.,best));
    float3 base=rgb*(1.-.30*canyon*ground*lane);
    float gain=pool*lane*lerp(1.35,1.65,pitLane.y);
    // Reflect the light off the pavement without lifting blacks on the tyres.
    float asphalt=1.-smoothstep(.025,.14,abs(dy));
    float3 diffuse=min(.82,base*1.36+lerp(.015,.215,asphalt));
    diffuse.r+=asphalt*(.055+.12*canyon);
    diffuse.b*=1.-.42*canyon*asphalt;
    base.b*=1.-.30*canyon*asphalt*pool*lane;
    return base+(1.-saturate(base))*(1.-exp2(-gain*diffuse*pitGold));
}
float3 serviceLight(float3 rgb,float3 p) {
    float3 rel=p-pitBay.xyz;
    if(dot(rel,rel)>45. || rel.y<-.18 || rel.y>4.15)return rgb;
    float2 ground=float2(dot(rel.xz,pitForward.xy),dot(rel.xz,float2(-pitForward.y,pitForward.x)));
    // Two cones from the tilted lenses at +/-1.70 m, 4.2 m high.
    float height=saturate(rel.y/4.20);
    float2 d=ground-float2(0,lerp(.16,3.50,height));
    d.y*=.88;
    float2 radial=float2(d.x-1.70,d.x+1.70);
    float2 rr=(radial*radial+d.y*d.y)/max(.12,(1.-height)*(1.-height));
    float2 spot=(1.-smoothstep(.55,8.1,rr))*(.54+.46*exp2(-.65*rr));
    float pools=(spot.x+spot.y)*lerp(.84,1.,pitBay.w);
    float focus=0.;
    [loop] for(int n=0;n<(int)pitForward.z;++n){
        float3 ray=p-helmets[n].xyz;
        float reach=dot(ray,beams[n].xyz);
        float r=.052+.29*max(reach,0.);
        float rad2=max(0.,dot(ray,ray)-reach*reach);
        focus+=smoothstep(.035,.16,reach)*(1.-smoothstep(.62,1.95,reach))*
               (1.-smoothstep(.06,1.,rad2/(r*r)));
    }
    // Soft shoulder keeps white markings and illuminated paint below clipping.
    float3 light=pitGold*(pools*1.72)+workLamp*min(focus,1.2)*1.48;
    // A little spill fills the shaded garage-side doors between both cones.
    light+=workLamp*.22*pitBay.w*(1.-smoothstep(1.75,3.20,length(ground*float2(.81,1.))))*
           smoothstep(.08,.64,rel.y)*(1.-smoothstep(1.5,2.0,rel.y));
    // Keep the beam bright on the concrete while preserving the material
    // contrast of rubber, paint and uniforms as they cross each cone.
    float floorMask=1.-smoothstep(.025,.13,abs(rel.y));
    float3 reflectance=min(.85,1.36*rgb+lerp(.012,.197,floorMask));
    reflectance.r+=.085*floorMask;
    reflectance.b*=1.-.50*floorMask;
    if(enabled>2.5 && enabled<3.5)rgb.b*=1.-.32*floorMask*saturate(pools);
    return rgb+(1.-saturate(rgb))*(1.-exp2(-light*reflectance*1.62));
}
// Beginner. Coordinates follow the curved wall, including clipped triangles.
// All motion has an integer number of cycles per 60 s lighting clock.
float boxLine(float2 p,float2 a,float2 b,float w,float aa) {
    float2 ab=b-a;
    float d=length(p-a-ab*saturate(dot(p-a,ab)/max(dot(ab,ab),.001)));
    return 1.-smoothstep(w-aa,w+aa,d);
}
float visitor(float2 q,float t,float seed,float aa,float dance) {
    float swing=sin(t*float(11.+floor(seed*5.))+seed*21.);
    float up=sin(t*23.+seed*31.+dance*sin(t*49.+seed));
    float2 hip=float2(.055*swing,.16);
    float2 shoulder=float2((.05+.165*dance)*swing,.67+.087*up*dance);
    float2 head=shoulder+float2(.02*swing,.19);
    float body=boxLine(q,hip,shoulder,.155,aa);
    body=max(body,1.-smoothstep(.113-aa,.113+aa,length(q-head)));
    float2 hand=shoulder+float2(.325+.082*up,.385+.224*sin(t*38.+seed*9.));
    float2 elbow=shoulder+float2(.28,.10+.07*up);
    float arm=max(boxLine(q,shoulder,elbow,.074,aa),boxLine(q,elbow,hand,.06,aa));
    float2 left=shoulder+float2(-.305,.04-.17*up);
    return max(body,max(arm,boxLine(q,shoulder,left,.074,aa))*dance);
}
// Narrow fixtures and their widening cones. Coordinates stay attached to
// the panes of the grandstand. The fall-off fades below one screen pixel.
float suiteSpot(float2 u, float apex, float angle, float aa, out float lens) {
    float down=.893-u.y;
    float r=abs(u.x-apex-down*angle);
    float w=.023+.147*saturate(down);
    lens=1.-smoothstep(.016-aa,.047+aa,length(float2((u.x-apex)*1.50,down)));
    return (1.-smoothstep(.18*w-aa,w+aa,r))*smoothstep(-.02,.075,down)
        *(1.-smoothstep(.43,.93,down))*saturate(w/(aa+.006));
}
float suiteDots(float2 uv, float2 aa, float phase) {
    float2 cell=float2(5.,3.);
    float2 delta=frac(uv*cell)-.5;
    float2 index=floor(uv*cell);
    float fall=clamp(length(aa*cell),.016,.55);
    float mask=1.-smoothstep(.088-fall,.172+fall,length(delta));
    float pulse=.5+.5*sin(phase+index.x*3.7+index.y*1.43);
    return mask*pulse*pulse*(1.-smoothstep(.19,.49,fall));
}
float3 suiteBall(float2 u,float t,float2 du,float2 dv,out float a) {
    // Mirror ball, hung from a fixed point behind the pane. Only the
    // sphere faces the observer. A flat decal stretches along the wall.
    float2 h=u-float2(.50,.72);
    float det=du.x*dv.y-dv.x*du.y;
    float lu=max(length(float2(du.x,dv.x)),1.e-7);
    float lv=max(length(float2(du.y,dv.y)),1.e-7);
    float2 v=sign(det)*float2(dv.y*h.x-dv.x*h.y,du.y*h.x-du.x*h.y)/lu;
    float radius=clamp(.355*lu/lv,.033,.135);
    float edge=clamp(.69*abs(det)/lu,.001,.065);
    float thread=(1.-smoothstep(.002,.008+lu,abs(h.x)))*smoothstep(radius*.7,radius,h.y);
    float r=length(v);
    float2 xy=clamp(v/radius,-1.,1.);
    float z=sqrt(saturate(1.-dot(xy,xy)));
    float3 n=float3(xy,z);
    float2 facet=float2(atan2(xy.x,max(.005,z))*2.865+t*11.459155,xy.y*4.);
    float2 ix=floor(facet);
    float tiles=.5+.5*cos(ix.x*2.094395+ix.y*1.64);
    float3 at=normalize(float3(.53*sin(t*19.),.43,.76));
    float shine=pow(saturate(dot(n,at)),8.);
    float3 silver=lerp(float3(.075,.09,.22),float3(.91,.97,1.),
                      saturate(.23*z+.52*tiles+shine*.93));
    float mask=1.-smoothstep(radius-edge,radius+edge,r);
    a=max(mask,.87*thread);
    return lerp(float3(.019,.021,.046),silver,mask);
}

float3 skyboxSuite(float3 base,float3 p) {
    float2 delta=float2(p.x-108.70,-p.z-24.14);
    float2 coord=float2(atan2(delta.x,delta.y)*19.098593,(p.y-29.50)*.15);
    float2 unit=frac(coord), id=floor(coord);
    float2 aa=clamp(fwidth(coord)*.54,.002,.26);
    float2 rim=smoothstep(float2(.025,.081)-aa,float2(.047,.106)+aa,min(unit,1.-unit));
    float cover=rim.x*rim.y;
    float seed=frac((id.x+14.)*.618034+id.y*.372);
    float party=(id.y==1. && id.x>=3. && id.x<=9.) || (id.y==0. && id.x>=-2. && id.x<=.0) ? 1. : 0.;
    float active=party>0. ? 1. : smoothstep(.24,.41,seed);
    float t=seconds*.104719755;
    float3 frame=base*float3(.29,.33,.41);
    float3 glint=base*float3(.28,.34,.46);
    float3 coffer=lerp(float3(.95,.52,.23),float3(1.,.82,.51),seed);
    float s=coord.x+.21*coord.y;
    float3 club=lerp(float3(.075,.43,.74),float3(.89,.095,.38),
                     .5+.5*sin(s*1.78+t*4.));
    float3 tint=lerp(coffer,club,party);
    float beam=cos(6.2831853*(coord.x*.87+unit.y*.24*sin(t*8.+id.x)+.08*cos(t*7.)));
    float sheen=exp2(-22.*abs(unit.y-.78));
    float3 interior=tint*((.23+.26*unit.y)*(.80+.2*seed)+
                       party*(.16+.22*beam)*smoothstep(.12,.8,unit.y));
    float2 paneDx=ddx(coord),paneDy=ddy(coord);
    float3 led=0.,refl=0.;
    float shadowShift=0.;
    float mover=0.;
    [branch] if(party>.5 && cover>.0) {
        float phase=id.y*1.4;
        float beat=.5+.5*sin(t*87.+phase);
        float rhythm=.5+.5*sin(t*51.+id.x*1.93+phase);
        float spread=sin(t*18.+phase+id.x*.76);
        float amp=1.-smoothstep(.06,.25,aa.y);
        float aaP=max(aa.y,aa.x);
        float l1,l2;
        float a=suiteSpot(unit,.188,.19+.83*spread,aaP,l1);
        float b=suiteSpot(unit,.81,-.27-.80*sin(t*23.+seed*3.+phase),aaP,l2);
        float3 cyan=float3(.115,.77,1.);
        float3 rose=float3(1.,.075,.49);
        float3 ice=float3(.75,.87,1.);
        float3 rig=lerp(cyan,rose,.5+.5*sin(t*12.+s*1.37));
        float3 rig2=lerp(rose,cyan,.5+.5*sin(t*13.+s*1.24));
        float wash=cos(t*15.+coord.x*2.2+phase);
        float3 back=lerp(float3(.19,.055,.45),rig,.5+.48*wash);
        interior=back*(.34+.35*rhythm+.12*beat)*(.56+.49*unit.y);
        interior+=float3(.12,.026,.1)*(.25+.53*unit.y);
        float3 lights=(a*lerp(rig,ice,.46)*(.56+.27*beat)
                      +b*lerp(rig2,ice,.38)*(.49+.31*rhythm))*amp;
        interior+=lights;
        led=lights*.29+(l1*lerp(rig,ice,.68)+l2*lerp(rig2,ice,.68))*.86*amp;
        float2 orbit=float2(.16*sin(t*13.+phase),.17*cos(t*13.+phase));
        float2 pan=float2(1.,.57)*(coord.x*.21+unit.y*.12);
        float2 uv=float2(unit.x+.19*unit.y,unit.y-.20*unit.x);
        float flecks=suiteDots(uv+orbit+pan,aa,t*54.);
        interior+=ice*flecks*.48;
        // Reflected flecks sit over the crowd on the pane, the wall stays dark.
        refl=lerp(ice,rig,.38)*suiteDots(uv-orbit-pan+float2(.24,.21),aa,t*46.)*.90;
        float flare=1.-smoothstep(.006,.052+aaP,abs(unit.x-.39-.23*spread-.41*unit.y));
        refl+=rig2*(.12+.12*beat)*flare*amp;
        if(id.x==4. || id.x==7. || id.x==-1.) {
            float alpha;
            float3 orb=suiteBall(unit,t,paneDx,paneDy,alpha);
            interior=lerp(interior,orb,alpha*amp);
            led=lerp(led,orb*.55,alpha*amp);
        }
        shadowShift=.25*spread;
        mover=amp;
    }


    float rail=1.-smoothstep(.014,.028+aa.y,abs(unit.y-.235));
    float guests=0.;
    // Three guests per pane. Fade subpixel motion on the far section.
    float vis=1.-smoothstep(.022,.108,aa.y);
    [branch] if (vis>.001 && cover>0. && active>0.) {
        float k=floor(unit.x*3.);
        float h=frac(seed*5.72+k*.68);
        float size=.36+.085*h;
        float2 q=float2((frac(unit.x*3.)-.5)*.542,unit.y-.166)/size;
        guests=visitor(q,t,h+.09*id.x,clamp(aa.y/size,.01,.2),party*step(.25,h))
            *vis*step(.16,h+party);
        if (party>.5 && mover>.001) {
            float2 sh=float2(q.x+shadowShift*q.y,q.y*.83);
            float shadow=visitor(sh,t,h+.09*id.x,clamp(aa.y/size+.052,.05,.28),step(.25,h));
            interior*=1.-shadow*.43*vis*mover;
        }
        interior*=1.-.92*guests;
        led*=1.-guests;
    }
    interior+=tint*.29*sheen;
    interior*=1.-.45*rail;
    float3 lamp=tint*(.23*sheen+.055)*cover*active;
    // No emissive leakage across mullions. Reflections are on the outer side.
    interior+=refl+led*.45;
    night_emit=lamp+(led+refl*.36)*cover;
    return lerp(frame,glint+interior*active,cover);
}


float4 night_surface(PolyOut i) {
    float tag=-i.color.a;
    if(enabled>3.5 && tag==46.) {
        float across=abs(i.oz.z/i.oz.x*2.-1.);
        // Arete eclairee des cables du pont : une surface eclairee, pas une
        // lampe (07/12) : elle ne fait pas de halo (night_emit reste 0).
        return float4(float3(.79,.87,.98)*(1.-.22*smoothstep(.56,1.,across)),1.);
    }
    if (enabled>3.5 && tag>=19. && tag<=22.) {
        float2 uv=abs(i.oz.yz/i.oz.x*2.-1.);
        float edge=max(uv.x,uv.y);
        float core=1.-smoothstep(.72,.96,edge);
        float3 lens=tag==21.?float3(.85,.94,1.):(tag==20.?float3(1.,.57,.22):float3(1.,.84,.66));
        if(tag==22.) {
            // Keep the auxiliary street lamps distinct at a distance.
            float rad=length(uv);
            float centre=1.-smoothstep(.12,.64,rad);
            core=1.-smoothstep(.48,.91,rad);
            lens=lerp(float3(.73,.595,.205),float3(1.03,.935,.59),centre);
            night_emit=lens*(.28+.17*centre)*core;
        } else night_emit=lens*core*.49;
        return float4(lerp(float3(.12,.13,.14),lens,core),1);
    }
    // Real emissive centres on the shades, including their visible ends.
    // Use the fixture UV, never a screen-space circle. Bloom remains optional.
    if(tag==54.) {
        float2 d=abs(i.oz.yz/i.oz.x*2.-1.);
        float r=length(d*float2(1.,.96));
        float aa=clamp(.42*max(fwidth(d.x),fwidth(d.y)),.04,.30);
        float core=1.-smoothstep(.22-aa,.49+aa,r);
        float glass=1.-smoothstep(.66-aa,1.0+aa,r);
        float3 gold=lerp(float3(1.,.815,.31),float3(1.,.94,.67),core);
        float3 face=gold*(.84+.58*core);
        night_emit=face*glass*(.7+.30*core);
        return float4(lerp(float3(.14,.132,.108),face,glass),1.);
    }
    if(tag==55.){
        float2 d=abs(i.oz.yz/i.oz.x*2.-1.);
        float r=length(d);
        float bulb=1.-smoothstep(.45,.90,r);
        float3 tint=workLamp;
        night_emit=tint*bulb*.24;
        return float4(lerp(float3(.105,.118,.135),tint,.99*bulb),1.);
    }
    if (tag==18.) {
        float2 uv=i.oz.yz/i.oz.x;
        float radius=length((uv-.5)*float2(1.85,2));
        float softness=clamp(fwidth(radius),.08,.6);
        float cover=1-smoothstep(.82-softness,.82+softness,radius);
        float3 flood=lerp(float3(.91,.81,.59),float3(1.3,1.20,.94),1.-smoothstep(.10,.54,radius));
        night_emit=flood*cover*.73;
        return float4(lerp(float3(.26,.27,.29),flood,cover),1);
    }
    if (tag>=16.) i.color.a=1;
    float4 surface=day_surface(i);
    if ((i.info.x&(1u<<11))!=0u) {
        // Grand panneau du depart (gpu_renderer.cpp) : allume comme un ecran a
        // ampoules, a sa luminosite de jour ; un halo leger autour des chiffres.
        // Les ampoules (texels clairs) brillent franchement, le fond reste noir.
        // Seules les ampoules allumees par le jeu (texels tres clairs) brillent ;
        // les eteintes restent sombres pour que le texte se lise.
        const float bulb_on=smoothstep(.55,.8,dot(surface.rgb,float3(.2126,.7152,.0722)));
        const float3 lit=saturate(surface.rgb*lerp(.55,3.,bulb_on))*lerp(1.,float3(1.,.88,.5),bulb_on);
        night_emit=lit*bulb_on*2.;
        return float4(lit,surface.a);
    }
    if(enabled>2.5 && enabled<3.5 && (tag==29. || tag==30.)) {
        // Bateaux amarres au depart de Dinosaur Canyon (07/12) : un
        // projecteur de pont par bateau eclaire voiles, mats et cockpit par
        // le bas ; les hublots des cabines sont allumes.
        float depth=rcp(max(i.oz.x,.000001));
        float3 p=float3(worldAxis[0].w,worldAxis[1].w,worldAxis[2].w)+viewRay(i.pos.xy)*depth;
        // Hors du quai (meme texture ailleurs) : eclairage du canyon.
        if (p.x<-280. || p.x>-250. || p.z<-240. || p.z>8. || p.y>16.) return float4(canyonSurface(surface.rgb,p,0.),surface.a);
        float3 normal=cross(ddx(p),ddy(p));normal*=rsqrt(max(1e-9,dot(normal,normal)));
        static const float3 boatLamp[4]={float3(-264.,1.8,-226.5),float3(-265.,2.6,-197.),float3(-263.,2.6,-46.),float3(-265.,2.6,-8.)};
        float deck=0.;
        [unroll] for(int b=0;b<4;++b){
            float3 d=p-boatLamp[b];
            float d2=dot(d,d);
            float facing=.35+.65*abs(dot(normal,d*rsqrt(max(d2,1e-4))));
            deck+=facing*saturate(1.-d2/520.)/(1.+d2/22.);
        }
        float3 night=float3(.24,.28,.40);
        float3 lamp=float3(1.,.85,.62);
        // Coques : les feux de pont les eclairent aussi de pres.
        float3 lit=surface.rgb*(night+lamp*((tag==29.?3.:2.2)*deck+(tag==30.?.38:0.)));
        night_emit=0.;
        if(tag==30.) {
            float luma=dot(surface.rgb,float3(.2126,.7152,.0722));
            float window=(1.-smoothstep(.05,.14,luma))*smoothstep(1.7,2.1,p.y)*(1.-smoothstep(5.,5.6,p.y));
            // Pieces plus ou moins eclairees, plus chaudes vers le bas de la vitre.
            float room=frac(sin(dot(floor(p.xz/1.6),float2(12.9898,78.233)))*43758.5453);
            float3 cabin=float3(1.,.83,.56)*(.38+.42*room)*(1.15-.3*smoothstep(2.,4.5,p.y));
            night_emit=cabin*window*.5;
            lit=lerp(lit,cabin+surface.rgb*.8,window*.7);
        }
        return float4(saturate(lit),surface.a);
    }
    if(enabled>3.5 && tag==50.) {
        // On the original face U runs down the sign, V across it.
        float2 uv=saturate(i.oz.yz/(128.*i.oz.x));
        float height=1.-uv.x;
        float2 offset=(uv.y-float2(.233,.767))/(.13+.28*height);
        float2 lobes=exp2(-offset*offset);
        float wash=(lobes.x+lobes.y)*(1.16-.68*height);
        return float4(surface.rgb*(float3(.60,.62,.68)+float3(1.,.84,.62)*wash),surface.a);
    }
    if(enabled>3.5 && tag==48.) {
        // The native board is mapped sideways. Follow the V of the printed
        // chevrons so the whole arrow lights at once, including both tails.
        float2 uv=saturate(i.oz.yz/i.oz.x/float2(32.,128.));
        float bend=1.-abs(2.*uv.x-1.);
        float lane=1.-uv.y-.23*bend;
        float arrow=step(.265,lane)+step(.509,lane);
        float t=frac(seconds-arrow/3.+.018);
        float pulse=smoothstep(0.,.046,t)*(1.-smoothstep(.27,.35,t));
        float marking=smoothstep(.025,.18,surface.r-max(surface.g,surface.b));
        // Feux de signalisation (07/12) : plus vifs, ils doivent signaler.
        float3 lit=lerp(float3(.78,.024,.03),float3(1.,.15,.11),pulse);
        night_emit=lit*marking;
        return float4(lerp(surface.rgb*.39,lit,marking),surface.a);
    }
    if(enabled>2.5 && enabled<3.5 && tag==51.) {
        float v=saturate(i.oz.z/(i.oz.x*128.));
        float phase=frac(seconds-(2.-min(2.,floor(v*3.)))/3.);
        float pulse=smoothstep(0.,.05,phase)*(1.-smoothstep(.28,.38,phase));
        float ink=smoothstep(.03,.23,surface.r-surface.b);
        night_emit=lerp(float3(.56,.16,.012),float3(1.,.46,.025),pulse)*ink;
        return float4(lerp(surface.rgb*.55,lerp(float3(.56,.16,.012),float3(1.,.46,.025),pulse),ink),surface.a);
    }
    if(enabled>3.5 && tag==49.) {
        float white=smoothstep(.085,.48,min(surface.r,min(surface.g,surface.b)));
        night_emit=float3(.90,.95,1.)*white*.55; // panneaux bleus du parking : halo adouci (07/12)
        return float4(lerp(surface.rgb*.59,float3(.90,.95,1.),white),surface.a);
    }
    if (tag==17.) {
        float lens=smoothstep(.085,.40,dot(surface.rgb,float3(.25,.56,.19)));
        night_emit=float3(1.,.955,.82)*lens*.72;
        return float4(lerp(surface.rgb*.38,float3(1.,.955,.82),lens),surface.a);
    }
    if(enabled<.5 || tag==16.) return surface;
    float depth=rcp(max(i.oz.x,.000001));
    float3 ray=viewRay(i.pos.xy);
    float3 p=float3(worldAxis[0].w,worldAxis[1].w,worldAxis[2].w)+ray*depth;
    if (enabled>3.5) return float4(expertSurface(surface.rgb,p,tag,ray,depth,i.oz.yz*depth),surface.a);
    if (enabled>2.5) return float4(canyonSurface(surface.rgb,p,tag),surface.a);
    [branch] if(enabled>1.5 && tag==56. && p.y>=29.4 && p.y<=49.6 && p.z < -130.)
        return float4(skyboxSuite(surface.rgb,p),surface.a);
    float3 illum=enabled>1.5 ? track_lighting(p) : float3(.30,.345,.455)*(1.-.40*nightDim);
    float3 emit=0;
    float pitPaint=0;
    if (tag==24.) {
        // The original amber texels define the lens; gaps and steel stay intact.
        float amber=smoothstep(.05,.32,surface.r-surface.b)*smoothstep(.02,.13,surface.g-surface.b);
        emit+=amber*float3(.85,.27,.017);
    } else if (tag==25. && enabled>1.5 && p.x>=-216. && p.x<=192. && p.z>125. && p.z<164.) {
        float3 n=cross(ddx(p),ddy(p));
        n*=rsqrt(max(dot(n,n),1e-9));
        float3 eye=float3(worldAxis[0].w,worldAxis[1].w,worldAxis[2].w);
        if (dot(n,eye-p)<0.) n=-n;
        float amber=amber_on_paint(p,n,156.,.20,-26,23)+amber_on_paint(p,n,133.,-.20,-23,21);
        emit+=amber*float3(.87,.27,.025)*(.56+.44*surface.rgb);
    }
    if (enabled>1.5 && tag==22.) {
        float3 n=cross(ddx(p),ddy(p));
        illum+=rock_light(p,n*rsqrt(max(dot(n,n),1e-9)));
    } else if(tag==20.) {
        float3 n=cross(ddx(p),ddy(p));
        float key=abs(dot(n*rsqrt(max(dot(n,n),1e-9)),normalize(float3(-.7,.5,.2))));
        illum+=float3(.89,.79,.58)*(.24+.72*key);
    } else if(tag==21.) {
        // Backlit artwork rotates with the original sign and keeps its lettering.
        illum+=float3(.62,.53,.38)*smoothstep(7.,18.,p.y);
    } else if(enabled>1.5 && tag==23.) {
        float side=p.z+.57735*p.x+154.;
        if(p.x>-172 && p.x<12 && side>27 && side<80) {
            float bay=(p.x+172.)/14.;
            float light=1.-smoothstep(.06,.48,abs(frac(bay)-.5));
            float3 team=lerp(float3(.73,.29,.15),float3(.18,.47,.79),step(.5,frac(floor(bay)*.5)));
            illum+=float3(.38,.38,.33)+team*(light*.45);
            emit+=team*.38*light*band(p.y-6.8,.25);
        }
        if(side<0 && p.y>3. && p.y<26. && p.x>-174 && p.x<129) {
            float aisle=band((frac((p.x+174.)/21.)-.5)*21.,.58);
            illum+=float3(.61,.44,.23)*aisle+.10;
            // Rare isolated spectator flashes, each tied to a seat-sized cell.
            float2 st=float2(p.x,p.y)*float2(.62,.82);
            float2 seat=floor(st), local=frac(st)-.5;
            float seed=frac(dot(seat,float2(.75487767,.56984029)));
            float burst=saturate(1.-abs(frac(seconds*.20+seed*9.)-.5)*88.);
            emit+=step(.973,seed)*burst*exp2(-35.*dot(local,local))*float3(.86,.90,1.);
        }
    }
    if(enabled>1.5 && (tag==23. || tag==0.) && p.x>-257. && p.x<-177. && abs(p.y)<.8 && p.z>-28. && p.z<4.) {
        float3 normal=cross(ddx(p),ddy(p));
        if(normal.y*normal.y>.70*dot(normal,normal)) pitPaint=pit_markers(p);
    }
    night_emit=emit;
    float3 lit=saturate(surface.rgb*illum+emit);
    if (enabled>1.5) {
        // Reserve highlight detail on the white track stripes and roof when
        // the camera passes through a pool. Dark surfaces still catch the beam.
        float3 reflected=1.-exp2(-grandstandExposure(p)*(1.-.45*nightDim)*float3(1.35,1.39,1.48)*surface.rgb);
        lit+=(1.-lit)*reflected;
        lit+=(1.-lit)*projectorAir(ray,depth)*(1.-.40*nightDim);
    }
    lit=lerp(lit,float3(1.,.82,.065)*(.86+.14*surface.r),pitPaint);
    return float4(lit,surface.a);
}

// Alpha = la part du pixel emise par une vraie lumiere (night_emit) : seules
// les lampes, lentilles, neons et fenetres allumees font un halo, pas une
// surface claire ou eclairee (barriere, carrosserie). 0 pour le HUD en 3D
// (tag 16) et les voitures (bit 26, gpu_renderer.cpp). Aucun melange ne lit
// cet alpha : la passe d'ajout des halos le remet a 1.
float4 ps_poly(PolyOut i) : SV_Target {
    const bool quiet=-i.color.a==16. || (i.info.x&(1u<<26))!=0u;
    night_emit=0;
    float4 c=night_surface(i);
    [branch] if(pitLane.x>1. && enabled>1.5 && -i.color.a!=16. && -i.color.a<54. &&
                (i.info.x&(1u<<11))==0u){
        float3 eye=float3(worldAxis[0].w,worldAxis[1].w,worldAxis[2].w);
        float3 world=eye+viewRay(i.pos.xy)/max(i.oz.x,.000001);
        c.rgb=approachLight(c.rgb,world);
        if(pitBay.w>0.)c.rgb=serviceLight(c.rgb,world);
    }
    const float3 w=float3(.2126,.7152,.0722);
    c.a=quiet ? 0. : saturate(dot(saturate(night_emit),w)/max(dot(c.rgb,w),.004));
#ifdef M2_SOFT_LAMPS
    // Restrict the adjustment to bright, emissive pixels in the near field.
    // The HUD and cars have zero emission. A saturated red arrow stays below
    // the luma knee. Distant lights keep their original reach.
    const float nearField=1.-smoothstep(32.,100.,rcp(max(i.oz.x,.000001)));
    const float hot=smoothstep(.62,.94,dot(saturate(c.rgb),w));
    const float lamp=smoothstep(.20,.65,c.a);
    c.rgb=lerp(c.rgb,saturate(c.rgb)*.84,nearField*hot*lamp);
#endif
    return c;
}
