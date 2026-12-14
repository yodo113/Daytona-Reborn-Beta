#define ps_poly day_surface
#define ps_tiles_back day_backdrop
#include "wall_mips.hlsl"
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
#include "nightona_expert.hlsl"
float4 ps_tiles_back(QuadOut i) : SV_Target {
    float4 day=day_backdrop(i);
    if (enabled<.5) return day;
    float cloud=dot(day.rgb,float3(.28,.55,.17));
    if (enabled>2.5) {
        float3 dir=normalize(viewRay(i.pos.xy));
        float horizon=1.-smoothstep(-.04,.45,dir.y);
        float3 sky=float3(.012,.023,.064)+horizon*float3(.046,.044,.074)
                   +cloud*float3(.060,.092,.17);
        float dist=length(dir-normalize(float3(-.32,.21,.92)));
        sky+=float3(.76,.84,.97)*(1.-smoothstep(.014,.017,dist)+.12*exp2(-dist*dist*620.));
        if (enabled>3.5) sky+=(1.-sky)*saturate(expertAir(viewRay(i.pos.xy),3000.));
        return float4(sky,1.);
    }
    float3 sky=float3(.009,.019,.052)+cloud*float3(.065,.083,.15);
    if (enabled>1.5) sky+=projectorAir(viewRay(i.pos.xy),2000.)*(1.-.40*nightDim);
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

#include "nightona_canyon.hlsl"
float4 night_surface(PolyOut i) {
    float tag=-i.color.a;
    if(enabled>3.5 && tag==46.) {
        float across=abs(i.oz.z/i.oz.x*2.-1.);
        // Arete eclairee des cables du pont : une surface eclairee, pas une
        // lampe (Mel, 07/12) : elle ne fait pas de halo (night_emit reste 0).
        return float4(float3(.79,.87,.98)*(1.-.22*smoothstep(.56,1.,across)),1.);
    }
    if (enabled>3.5 && tag>=19. && tag<=22.) {
        float2 uv=abs(i.oz.yz/i.oz.x*2.-1.);
        float edge=max(uv.x,uv.y);
        float core=1.-smoothstep(.72,.96,edge);
        float3 lens=tag==21.?float3(.85,.94,1.):(tag==20.?float3(1.,.57,.22):float3(1.,.84,.66));
        night_emit=lens*core*.6; // portiques : halo adouci (Mel, 07/12)
        return float4(lerp(float3(.12,.13,.14),lens,core),1);
    }
    if (tag==18.) {
        float2 uv=i.oz.yz/i.oz.x;
        float radius=length((uv-.5)*float2(1.85,2));
        float softness=clamp(fwidth(radius),.08,.6);
        night_emit=float3(1,.958,.83)*(1-smoothstep(.82-softness,.82+softness,radius));
        return float4(lerp(float3(.26,.27,.29),float3(1,.958,.83),1-smoothstep(.82-softness,.82+softness,radius)),1);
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
        // Bateaux amarres au depart de Dinosaur Canyon (Mel, 07/12) : un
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
        // Feux de signalisation (Mel, 07/12) : plus vifs, ils doivent signaler.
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
        night_emit=float3(.90,.95,1.)*white*.55; // panneaux bleus du parking : halo adouci (Mel, 07/12)
        return float4(lerp(surface.rgb*.59,float3(.90,.95,1.),white),surface.a);
    }
    if (tag==17.) {
        float lens=smoothstep(.085,.40,dot(surface.rgb,float3(.25,.56,.19)));
        night_emit=float3(1.,.985,.94)*lens;
        return float4(lerp(surface.rgb*.38,float3(1.,.985,.94),lens),surface.a);
    }
    if(enabled<.5 || tag==16.) return surface;
    float depth=rcp(max(i.oz.x,.000001));
    float3 ray=viewRay(i.pos.xy);
    float3 p=float3(worldAxis[0].w,worldAxis[1].w,worldAxis[2].w)+ray*depth;
    if (enabled>3.5) return float4(expertSurface(surface.rgb,p,tag,ray,depth,i.oz.yz*depth),surface.a);
    if (enabled>2.5) return float4(canyonSurface(surface.rgb,p,tag),surface.a);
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
