static const float3 lantern=float3(-88.0,86.3,1008.0);
static const float3 padLeft=float3(500.,22.,-946.);
static const float3 padRight=float3(548.,24.,-938.);
// One turn in 7.5 s (eight whole turns in the 60-second clock: no jump).
float3 beaconDirection() {
    float s,c; sincos(seconds*.83775804,s,c);
    return normalize(float3(c,.012,s));
}
// A view ray traverses only the part of each light volume ahead of the eye
// and before the first visible surface. Clip against its widening aperture.
float searchlightAir(float3 eye,float3 ray,float limit,float3 source,float3 axis,
                     float reach,float2 spread,float density) {
    float3 rel=source+axis*(reach*.5)-eye;
    float3 nearest=rel-ray*clamp(dot(rel,ray),0.,limit);
    if(dot(nearest,nearest)>reach*reach*(.26+dot(spread,spread))) return 0.;
    float3 lateral=normalize(cross(float3(0,1,0),axis));
    float3 up=cross(axis,lateral), offset=eye-source;
    float3 o=float3(dot(offset,lateral),dot(offset,up),dot(offset,axis));
    float3 d=float3(dot(ray,lateral),dot(ray,up),dot(ray,axis));
    float2 span=float2(0.,limit), width=.8+o.z*spread, dw=d.z*spread;
    clipPlane(o.z,d.z,span); clipPlane(reach-o.z,-d.z,span);
    clipPlane(width.x-o.x,dw.x-d.x,span); clipPlane(width.x+o.x,dw.x+d.x,span);
    clipPlane(width.y-o.y,dw.y-d.y,span); clipPlane(width.y+o.y,dw.y+d.y,span);
    if(span.y<=span.x) return 0.;
    float weight=0.;
    [unroll] for(int j=0;j<3;++j) {
        float3 q=o+lerp(span.x,span.y,(j+.5)/3.)*d;
        float2 uv=q.xy/(.8+max(0.,q.z)*spread);
        weight+=(1.-smoothstep(.08,1.,dot(uv,uv)))*(1.-smoothstep(.56*reach,reach,q.z))/(1.+.011*q.z);
    }
    return min(.65,density*weight*(span.y-span.x)/3.);
}
float3 shuttleAim(float3 source) {return normalize(float3(522.,54.,-955.)-source);}
float padSpot(float3 p,float3 source) {
    float3 v=p-source,axis=shuttleAim(source);float z=dot(v,axis);
    float3 off=v-axis*z;
    return smoothstep(0.,3.,z)*(1.-smoothstep(55.,82.,z))*
           (1.-smoothstep(.10,1.,dot(off,off)/max(1.,pow(.85+.39*max(z,0.),2.))));
}
float3 expertAir(float3 view,float depth) {
    float3 eye=float3(worldAxis[0].w,worldAxis[1].w,worldAxis[2].w);
    float mag=length(view), limit=depth*mag;float3 ray=view/mag;
    float3 light=0.;
    if(distance(eye,lantern)<1700.) {
        float3 axis=beaconDirection();
        // Wider, denser beams than the first version, so they read from the
        // track across the bay (07/12): a cone of light that sweeps.
        light+=float3(1.,.90,.68)*searchlightAir(eye,ray,limit,lantern,axis,760.,float2(.080,.042),.050);
        float3 reverse=axis*float3(-1.,1.,-1.);
        light+=float3(1.,.90,.68)*searchlightAir(eye,ray,limit,lantern,reverse,760.,float2(.080,.042),.050);
        // Subpixel glow at long range. The same depth limit hides it behind scenery.
        float3 offset=lantern-eye;
        float t=dot(offset,ray);
        if(t>0. && t<limit+4.) {
            float3 sep=offset-t*ray; float radius=1.3+.0028*t;
            float facing=smoothstep(.80,.996,max(dot(axis,-ray),dot(reverse,-ray)));
            light+=float3(1.,.87,.56)*(.55+.9*facing)*exp2(-dot(sep,sep)/(radius*radius));
            // The flash as a beam swings past the camera: a wide soft glare
            // around the lantern, only while the beam faces the eye.
            float glare=radius*(5.+5.*facing);
            light+=float3(1.,.84,.55)*(.55*facing*facing)*exp2(-dot(sep,sep)/(glare*glare));
            // Flash blanc quand le faisceau balaie la camera (07/12), comme
            // au cinema : bref, eclatant, puis il repart. On compare les caps a
            // plat, sinon la hauteur de la lanterne empeche d'etre "en face".
            float2 eyeFlat=normalize(-offset.xz+float2(1e-4,0.));
            float flatFace=max(dot(normalize(axis.xz),eyeFlat),dot(normalize(reverse.xz),eyeFlat));
            float flash=smoothstep(.975,.9995,flatFace); flash*=flash;
            float core=radius*(2.5+9.*flash), veil=radius*(14.+40.*flash);
            light+=float3(1.,.98,.93)*flash*(3.2*exp2(-dot(sep,sep)/(core*core))+
                                             .45*exp2(-dot(sep,sep)/(veil*veil)));
        }
    }
    if(distance(eye,padLeft)<500.) {
        light+=float3(.70,.83,1.)*searchlightAir(eye,ray,limit,padLeft,shuttleAim(padLeft),68.,float2(.24,.20),.019);
        light+=float3(1.,.80,.57)*searchlightAir(eye,ray,limit,padRight,shuttleAim(padRight),65.,float2(.23,.20),.020);
    }
    return light;
}
float windowHash(float2 cell) {return frac(52.9829189*frac(dot(cell,float2(.06711056,.00583715))));}
// Architectural light is evaluated at the actual surface, also on passing cars.
// x,z of the recessed light and unit length axis of its concrete support.
static const float4 soffitRail[48]={
float4(-618.0170,158.7960,0.25881905,0.96592583),
float4(-674.2150,179.9800,0.25881905,0.96592583),
float4(-680.0800,194.9400,-0.96592583,0.25881905),
float4(-708.0140,202.4760,-0.95105652,0.30901699),
float4(-719.9750,205.8210,-0.95105652,0.30901699),
float4(-732.0370,211.4660,-0.83867057,0.54463904),
float4(-742.2980,220.0110,-0.70710678,0.70710678),
float4(-784.0120,235.3160,-0.40673664,0.91354546),
float4(-788.9410,248.3190,-0.40673664,0.91354546),
float4(-795.6710,260.2220,-0.54463904,0.83867057),
float4(-813.8620,279.2050,-0.83867057,0.54463904),
float4(-825.6690,286.7790,-0.91354546,0.40673664),
float4(-836.3920,291.5390,-0.96592583,0.25881905),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
float4(-886.9800,326.6250,0.25881905,0.96592583),
float4(-896.5250,335.7810,-0.96592583,0.25881905),
float4(0.,0.,0.,0.),
float4(-908.1450,342.7140,0.25881905,0.96592583),
float4(-912.0970,357.4420,-0.96592583,0.25881905),
float4(-926.2980,361.4880,-0.96592583,0.25881905),
float4(-924.4940,377.6850,0.25881905,0.96592583),
float4(0.,0.,0.,0.),
float4(-919.5910,409.6930,0.25881905,0.96592583),
float4(-912.1820,423.6410,0.25881905,0.96592583),
float4(0.,0.,0.,0.),
float4(-903.5720,436.4890,-0.96592583,0.25881905),
float4(-883.8140,439.4800,0.25881905,0.96592583),
float4(-879.3530,447.9870,-0.96592583,0.25881905),
float4(-865.5670,454.7670,0.25881905,0.96592583),
float4(-861.2190,470.5860,0.25881905,0.96592583),
float4(0.,0.,0.,0.),
float4(-847.1330,477.0670,-0.96592583,0.25881905),
float4(0.,0.,0.,0.),
float4(-841.1430,490.0840,0.42261826,0.90630779),
float4(-821.6400,491.6970,0.42261826,0.90630779),
float4(-829.7400,514.5380,0.42261826,0.90630779),
float4(-810.3370,515.8510,0.42261826,0.90630779),
float4(-805.0810,527.0350,0.42261826,0.90630779),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
float4(0.,0.,0.,0.),
};

float tubeExtent(uint id) {
    return (id==22u || id==24u || id==25u) ? 2.26 : 2.91;
}
float tubeDistance2(float2 delta,float2 axis,float extent) {
    float2 q=delta-axis*clamp(dot(delta,axis),-extent,extent);
    return dot(q,q);
}
float3 streetAccents(float3 p,float3 reflected,float gloss,float material,float roof,out float sheen,out float linearTube,float2 pixelSpan) {
    linearTube=0.;
    bool ground=material==42.;
    sheen=0.;
    int2 cell=int2(floor((p.xz+1152.)/96.));
    if(any(cell<0)||any(cell>=24)) return 0.;
    int index=cell.y*24+cell.x;
    uint entry=decorGrid[index/4][index%4],first=entry&65535u;
    float3 add=0.;
    [loop] for(uint j=first;j<first+(entry>>16);++j) {
        uint bits=decorRefs[j/16][(j/4)%4];
        uint lumID=(bits>>(8*(j%4)))&255u;
        float4 lamp=decor[lumID];
        float3 d=p-lamp.xyz;
        int kind=(int)lamp.w;
        float dist2=dot(d.xz,d.xz);
        if(kind==6 && (dist2>289. || (material!=43. && material!=44. && !(ground && dist2<24.)))) continue;
        if(dist2>784.) continue;
        float sn,cs; sincos(frac(lamp.w)*(6.2831853/.875),sn,cs);
        float2 axis=float2(cs,sn);
        float along=dot(d.xz,axis),side=dot(d.xz,float2(-sn,cs));
        if(kind==8) {
            // Low amber pool local to the village bracket. It points down the slope.
            float below=-d.y;
            float2 q=float2((along-.64*below)/(1.3+.47*max(0.,below)),side/(1.7+.61*max(0.,below)));
            float rr=dot(q,q);
            float cone=(.78*exp2(-1.48*rr)+.22*exp2(-.64*rr))*smoothstep(.55,2.8,below)
                       *(1.-smoothstep(14.,21.,below))*(1.-smoothstep(20.,27.,sqrt(dist2)));
            add+=float3(1.39,1.02,.46)*cone;
        } else if(kind==7) {
            // Native overhanging heads aim across the shoulder onto the carriageway.
            float down=-d.y;
            if(down<=0. || down>21.) continue;
            float2 q=float2((along-.72*down)/(1.1+.40*down),side/(1.4+.55*down));
            float radius2=dot(q,q);
            float poolLight=(.74*exp2(-1.6*radius2)+.26*exp2(-.68*radius2))*
                            (1.-smoothstep(21.,28.,sqrt(dist2)))*smoothstep(.3,2.,down);
            add+=float3(2.05,1.21,.51)*poolLight;
        } else if(kind==6) {
            float h=d.y;
            if(ground) {
                add+=float3(.72,.55,.36)*exp2(-.35*dist2)*exp2(-h*h);
            } else {
                float2 q=float2(along-(1.5+.105*max(0.,h)),side)/(2.1+.28*max(h,0.));
                float cone=exp2(-1.36*dot(q,q))*smoothstep(-1.2,1.1,h)*(1.-smoothstep(30.,43.,h));
                float3 tint=material==44.?float3(1.39,1.46,1.09):float3(1.30,1.04,.75);
                add+=tint*cone;
            }
        } else if(kind==5) {
            // Five native lenses per side of the same traverse, pointing down
            // and slightly towards the middle of the road.
            float down=-d.y;
            float2 q=float2(max(abs(along-.42*down)-4.6,0.)/(2.+.57*max(down,0.)),
                            side/(1.3+.63*max(down,0.)));
            float beam=exp2(-1.25*dot(q,q))*smoothstep(.15,2.,down)*(1.-smoothstep(12.,22.,down));
            add+=float3(.86,.67,.37)*beam;
            if(ground && down>1.) {
                float offset=along-.23*down;
                float nearest=clamp(round(offset/3.),-2.,2.)*3.;
                float2 floorUV=float2((offset-nearest)/(1.5+.16*down),side/(2.5+.32*down));
                float poolShape=dot(floorUV,floorUV);
                add+=float3(.87,.63,.33)*exp2(-1.45*poolShape)*(1.-smoothstep(12.,21.,down));
            }
        } else if(kind==4) {
            float down=-d.y;
            float2 q=float2(along-.66*down,side)/float2(2.+.71*max(down,0.),2.+.49*max(down,0.));
            float edge=dot(q,q);
            float beam=(1.-smoothstep(.35,2.6,edge))*smoothstep(.2,2.,down)*(1.-smoothstep(21.,34.,down));
            add+=float3(.83,.79,.65)*beam;
        } else if(kind==3) {
            // Project the diffuser onto the real concrete. Its depth,
            // clipping and occlusion all come from the receiving polygon.
            [branch] if(abs(d.y-.120)<.052 && lumID<48 && material!=40. && material!=41.) {
                float4 bar=soffitRail[lumID];
                float2 offset=p.xz-bar.xy;
                float halfLength=tubeExtent(lumID);
                float2 uv=abs(float2(dot(offset,bar.zw),dot(offset,float2(-bar.w,bar.z))));
                float edge=clamp(dot(pixelSpan,abs(bar.wz))*.42,.022,.16);
                float tube=(1.-smoothstep(halfLength-.11,halfLength+.05,uv.x))
                    *(1.-smoothstep(.285-edge,.35+edge,uv.y));
                // A narrow white spill follows the diffuser on its own soffit.
                // No star streak or ground multiplier. Blend the ends in metres.
                float2 fringe=max(uv-float2(halfLength-.075,.285),0.);
                float spill=.19*(1.-smoothstep(.0,.63,length(fringe)));
                linearTube=max(linearTube,max(tube,spill));
            }
            float down=-d.y;
            float2 q=float2(max(abs(along)-2.9,0.),side)/(.9+.78*max(0.,down));
            float w=smoothstep(-.6,.3,down)*(1.-smoothstep(15.,27.,down))/(1.+dot(q,q)*1.9);
            add+=float3(.18,.22,.25)*w;
            // The clear coat catches the actual image of the strip at grazing
            // angles. A softer band of incident light sweeps upward-facing paint.
            // Both use the instantaneous surface position, never an animation clock.
            [branch] if(gloss>0. && lumID<48u && down>.3 && down<24.) {
                float4 rail=soffitRail[lumID];
                float height=down+.120;
                float2 rel=p.xz-rail.xy;
                float extent=tubeExtent(lumID);
                float reach=height/max(.12,reflected.y);
                float2 image=rel+reflected.xz*reach;
                float blur=.29+.028*reach;
                float spec=exp2(-tubeDistance2(image,rail.zw,extent)/(blur*blur));
                spec*=smoothstep(.12,.30,reflected.y)*(1.-smoothstep(16.,27.,reach));
                spec*=1.-smoothstep(22.,27.,sqrt(dist2));
                float q=tubeDistance2(rel,rail.zw,extent);
                float width=.34+.032*height+.35*min(.35,length(pixelSpan));
                float soft=width*2.65;
                float wash=.59*exp2(-q/(width*width))+.41*exp2(-q/(soft*soft));
                wash*=roof*smoothstep(.3,1.7,height)*(1.-smoothstep(8.,24.,height));
                float coat=material==41.?.30:.22;
                sheen=max(sheen,max(coat*spec,(material==41.?.27:.43)*wash));
            }
        } else if(kind==2) {
            float3 q=float3(along/7.,side/5.,d.y/3.);
            float spill=saturate(1.-dot(q,q))*smoothstep(-.6,1.,along);
            add+=float3(1.14,.58,.23)*spill*spill;
        } else {
            float h=d.y;
            float2 q=float2(along+1.7-.14*max(h-8.,0.),side)/(2.2+.49*max(h,0.));
            float beam=smoothstep(-1.,.7,h)*(1.-smoothstep(24.,38.,h))/(1.+2.7*dot(q,q));
            add+=float3(1.27,.98,.84)*beam;
        }
    }
    return add;
}
float3 bridgeLight(float3 p) {
    float2 centre=p.x>302.?float2(407.,-51.5):float2(205.7,79.2);
    float2 d=p.xz-centre, span=float2(.545,.839);
    float lateral=dot(d,span),along=dot(d,float2(span.y,-span.x));
    float h=max(0.,p.y-48.);
    float dx=(abs(lateral)-24.)/(3.7+.15*h);
    float wash=exp2(-.88*dx*dx)*(.76+.24*cos(along*.23));
    float crown=smoothstep(87.,105.,p.y)*(.38+.26*exp2(-abs(lateral)*.06));
    // The narrow centre pier has its own warm-white grazing light at deck level.
    float width=2.6+.065*h;
    float middle=exp2(-lateral*lateral/(width*width))*
                 (1.-.56*smoothstep(5.,61.,h))*(.78+.22*cos(along*.38));
    return float3(1.65,1.19,.74)*wash+float3(.83,.83,.87)*crown+float3(1.06,.92,.72)*middle;
}
// Three deck projectors fan across different heights of the rig. Their beams
// overlap on the canvas; the printed shading of the cloth remains visible.
float sailBeam(float3 p,float3 from,float3 target,float slope){
    float3 aim=normalize(target-from),d=p-from;
    float rise=dot(d,aim);
    float3 off=d-aim*rise;
    float width=3.6+slope*max(rise,0.);
    return smoothstep(-2.,3.,rise)*(1.-smoothstep(48.,74.,rise))*exp2(-dot(off,off)/(width*width));
}
// The ship is lit from the quay, between it and the track, like the
// containers' spots (07/12): floodlights at ground level aim up at the
// hull and the sails. Each has a cone, a falloff with distance and a facing
// term, so the light pools and fades instead of a flat wash; the masts cut
// dark stripes across the canvas behind them. Ship frame: centre (956,-184),
// keel along (.7071,-.7071), the quay on the track side (-.7071,-.7071).
static const float2 shipCentre=float2(956.,-184.);
static const float2 shipAlong=float2(.7071,-.7071);
static const float2 shipQuay=float2(-.7071,-.7071);
float2 shipPoint(float along,float quay) {return shipCentre+along*shipAlong+quay*shipQuay;}
float mastShade(float3 from,float3 p) {
    // Shadow of the three masts (on the keel line) on what lies behind them.
    float shade=1.;
    [unroll] for(int m=0;m<3;++m) {
        float2 mast=shipPoint(m==0?-20.5:(m==1?2.8:23.3),0.);
        float2 a=from.xz,b=p.xz,ab=b-a;
        float t=saturate(dot(mast-a,ab)/max(dot(ab,ab),1e-3));
        if(t>.98) continue; // the point is in front of the mast, not behind
        float2 gap=a+t*ab-mast;
        float h=lerp(from.y,p.y,t);
        float core=1.-smoothstep(.45,1.1,length(gap));
        shade*=1.-.62*core*smoothstep(5.,9.,h)*(1.-smoothstep(52.,60.,h));
    }
    return shade;
}
float quaySpot(float3 p,float3 normal,float along,float aimY,float cosOuter,float cosInner,bool cloth) {
    float3 from=float3(shipPoint(along,17.),3.5).xzy;
    float3 target=float3(shipPoint(along*.85,0.),aimY).xzy;
    float3 aim=normalize(target-from),v=p-from;
    float dist=length(v);float3 dir=v/max(dist,1e-3);
    float cone=smoothstep(cosOuter,cosInner,dot(dir,aim));
    float facing=abs(dot(normal,dir));
    facing=cloth?.30+.70*facing:facing;
    float fall=1./(1.+dist*dist/2600.);
    return cone*fall*facing*mastShade(from,p);
}
float3 vesselLight(float3 p,float tag) {
    float3 normal=cross(ddx(p),ddy(p));normal*=rsqrt(max(1e-9,dot(normal,normal)));
    bool cloth=tag!=38.;
    // Sails: three tall spots, one per mast, plus two wide ones at the ends.
    float sails=3.6*quaySpot(p,normal,-21.,32.,.78,.95,cloth)+
                3.9*quaySpot(p,normal,3.,36.,.78,.95,cloth)+
                3.6*quaySpot(p,normal,23.,32.,.78,.95,cloth)+
                2.0*quaySpot(p,normal,-42.,22.,.74,.93,cloth)+
                2.0*quaySpot(p,normal,40.,22.,.74,.93,cloth);
    // Hull: low grazing spots along the quay, bright at the waterline and
    // fading towards the bulwark, in pools a few metres apart.
    float hull=0.;
    [unroll] for(int k=0;k<5;++k)
        hull+=quaySpot(p,normal,-40.+20.*k,6.,.72,.93,false);
    float3 warm=float3(1.32,1.06,.76),white=float3(1.10,1.10,1.12);
    // Less moonlight on the ship than the base night fill, so the spots read.
    float3 shade=float3(-.13,-.14,-.17);
    if(tag==38.) return shade+warm*(1.7*hull+.55*sails);
    return shade+lerp(white,warm,.35)*sails+warm*.35*hull;
}
// Statue de Jeffry (07/12) : deux gros projecteurs poses au sol devant
// le socle, cote piste, visent la statue de bas en haut. La lumiere rasante
// fait ressortir les reliefs ; le clair de lune baisse sur la statue pour que
// les parties hors du faisceau restent sombres. Centre (-1028,868), socle de
// y 62 a 70, statue jusqu'a y 103, face vers la piste (.68,-.74).
static const float2 statueCentre=float2(-1028.,868.);
static const float2 statueFront=float2(.676,-.737);
static const float2 statueSide=float2(.737,.676);
float statueSpot(float3 p,float3 normal,float side) {
    float3 from=float3(statueCentre+25.*statueFront+side*11.*statueSide,62.8).xzy;
    float3 target=float3(statueCentre+side*2.*statueSide,88.).xzy;
    float3 aim=normalize(target-from),v=p-from;
    float dist=length(v);float3 dir=v/max(dist,1e-3);
    float cone=smoothstep(.80,.94,dot(dir,aim));
    float facing=abs(dot(normal,dir));
    float fall=1./(1.+dist*dist/1500.);
    return cone*fall*facing*facing;
}
float3 statueLight(float3 p) {
    float3 normal=cross(ddx(p),ddy(p));normal*=rsqrt(max(1e-9,dot(normal,normal)));
    float left=statueSpot(p,normal,-1.),right=statueSpot(p,normal,1.);
    return float3(-.15,-.17,-.24)+float3(1.30,1.08,.80)*3.4*left+float3(1.18,1.10,.98)*3.4*right;
}
// Centres and horizontal axes of the original portable signs in the underpass.
float redSignSpill(float3 p) {
    if (p.x < -960. || p.x > -855. || p.z < 284. || p.z > 482.) return 0.;
    static const float4 signs[] = {
        float4(-879.93,25.31,471.00,1),
        float4(-866.05,25.31,471.43,1),
        float4(-893.00,25.31,469.85,1),
        float4(-905.93,25.31,465.91,1),
        float4(-940.56,31.31,349.93,0),
        float4(-938.44,31.31,340.39,0),
        float4(-931.88,31.31,331.60,0),
        float4(-924.17,31.31,324.28,0),
        float4(-943.45,31.31,294.75,0),
        float4(-950.00,31.31,303.54,0),
        float4(-952.13,31.31,313.08,0)
    };
    float light=0.;
    [loop] for (int i=0;i<11;++i) {
        float3 d=p-signs[i].xyz;
        if (dot(d,d)>42.) continue;
        float2 alongAcross=lerp(d.zx,d.xz,signs[i].w);
        [unroll] for (int arrow=0;arrow<3;++arrow) {
            float phase=frac(seconds-float(arrow)/3.+.018);
            float pulse=smoothstep(0.,.046,phase)*(1.-smoothstep(.27,.35,phase));
            float2 q=(alongAcross-float2((arrow-1)*.85,0.))/float2(1.3,2.2);
            light+=(.045+.48*pulse)*exp2(-dot(q,q)-.4*d.y*d.y);
        }
    }
    return light;
}
// Three separate recessed openings. Geometry in course space (metres).
// The wall and its alpha-tested detail are two layers of the same facade.
float3 arcadeGlazing(float3 p, float3 under, out float3 glow) {
    const float2 tangent=float2(.5,-.8660254);
    float2 a=p.xz-float2(-542.311,952.62);
    float u=dot(a,tangent);
    float facing=dot(a,float2(.8660254,.5));
    int bay=u<16.?0:(u<24.?1:2);
    float centre=bay==0?7.52:(bay==1?21.68:31.18);
    float radius=bay==0?2.34:1.42;
    float x=(u-centre)/radius;
    float h=(p.y-16.52)/2.15;
    float arch=length(float2(x,max(0.,h-4.88)));
    float edge=min(1.-arch,h);
    float pixel=clamp(.6*fwidth(edge),.015,.22);
    float cover=smoothstep(-pixel,pixel,edge)*(1.-smoothstep(.10,.26,abs(facing-(bay==0?0.:3.875))));
    float rim=smoothstep(.06,.10,edge)*(1.-smoothstep(.14,.19,edge));
    float2 q=float2(x,h);
    float2 tilt=float2(h+x*1.36,h-x*1.36)*1.12;
    float2 cell=floor(tilt);
    float2 seams=abs(frac(tilt)-.5);
    float lead=1.-smoothstep(.40,.5,max(seams.x,seams.y));
    float seed=windowHash(cell+float2(3.*bay,13.));
    float3 cobalt=float3(.085,.36,.99);
    float3 ruby=float3(1.,.106,.115);
    float3 cyan=float3(.12,.84,1.);
    float3 gold=float3(1.,.67,.16);
    float3 glass=lerp(cobalt,cyan,seed*seed);
    float wave=abs(x)-.49-.27*cos(3.01*h+.85*bay);
    glass=lerp(glass,lerp(ruby,float3(1.,.29,.16),seed),1.-smoothstep(.09,.18,abs(wave)));
    float diamond=abs(x)*1.53+abs(frac((h-.42)*.52)-.5)*1.62;
    glass=lerp(glass,gold,1.-smoothstep(.45,.51,diamond));
    glass=lerp(glass,float3(1.,.95,.60),1.-smoothstep(.15,.24,diamond));
    float medallion=length(q-float2(0.,4.83));
    glass=lerp(glass,ruby,1.-smoothstep(.57,.66,medallion));
    glass=lerp(glass,gold,1.-smoothstep(.40,.46,medallion));
    glass=lerp(glass,float3(1.,.99,.76),1.-smoothstep(.21,.27,medallion));
    float dist=smoothstep(.14,.55,max(fwidth(tilt.x),fwidth(tilt.y)));
    glass*=lerp(.32+.68*lead,.88,dist)*(.85+.15*seed);
    glass=lerp(glass,gold,rim);
    glass*=.68+.32*smoothstep(.0,.10,edge);
    float3 spill=float3(.14,.081,.045)*(1.-smoothstep(.02,.30,abs(edge)))*(1.-smoothstep(.08,.35,abs(facing-(bay==0?0.:3.875))));
    float bright=exp2(-2.8*medallion*medallion);
    glass=saturate(glass*1.31+float3(.105,.09,.035)*bright);
    glow=glass*cover*.54;
    return lerp(under+spill,glass,cover);
}


float3 expertSurface(float3 base,float3 p,float tag,float3 ray,float depth,float2 uv) {
    float3 ill=float3(.285,.33,.47),emission=0.,cable_glint=0.,haloCut=0.;
    int2 cell=clamp(int2(floor((p.xz+float2(1280,1152))/float2(128,192))),int2(0,0),int2(19,11));
    uint4 packed=lightGrid[cell.y*20+cell.x];
    [loop] for(int n=0;n<16;++n) {
        uint id=(packed[n/4]>>((n%4)*8))&255u;
        if(!id) break;
        float4 lamp=pool[id-1];float3 d=p-lamp.xyz;
        float3 v=d/float3(112.,42.,112.);
        float w=saturate(1.-dot(v,v));
        float3 color=lerp(float3(.52,.65,.92),float3(.96,.62,.40),lamp.w);
        ill+=(tag==42.?.44:.73)*color*w*w;
        if(tag==42.) {
            float4 target=groundSpots[id-1];
            float3 delta=p-target.xyz;
            float2 flat=delta.xz;
            if(dot(flat,flat)<560. && abs(delta.y)<7.) {
                float sn,cs;sincos(target.w,sn,cs);
                float2 dir=float2(cs,sn);
                float height=clamp(lamp.y-target.y,3.,11.);
                float2 q=float2(dot(flat,dir)/(7.5+.52*height),dot(flat,float2(-sn,cs))/(4.2+.39*height));
                float d2=dot(q,q);
                float core=exp2(-2.6*d2), fringe=exp2(-.88*d2);
                float halo=(.67*core+.33*fringe)*(1.-smoothstep(2.8,6.8,abs(delta.y)));
                float3 tint=lerp(float3(.97,.87,.68),float3(1.12,.74,.40),lamp.w);
                if(p.x < -490. && p.z>78. && p.z<560.) halo*=.42;
                ill+=tint*(1.02*halo);
            }
        }
        if (tag!=42. && tag!=40. && tag!=41.) {
            float lens=saturate(1.-dot(d.xz,d.xz)/2.4-d.y*d.y/.19);
            float3 src=lerp(.76*color,float3(1.13,1.045,.71),smoothstep(.43,.9,lens))*lens;
            haloCut+=src*.32; emission+=src;
        }
    }
    if (tag==30. || tag==31.) {
        float3 n=cross(ddx(p),ddy(p)); n*=rsqrt(max(1e-9,dot(n,n)));
        float horizontal=abs(n.x)>abs(n.z)?p.z:p.x;
        float2 block=float2(horizontal,p.y)/(tag==31.?float2(4.7,3.8):float2(3.3,3.4));
        float2 pane=frac(block);
        float seed=windowHash(floor(block)+floor((p.x+p.z-horizontal)*.25));
        float glass=1.-smoothstep(.13,.32,dot(base,float3(.25,.58,.17)));
        if(tag==31.) {
            glass=max(glass*.25,.88);
            ill+=float3(.12,.17,.27);
        }
        float frame=smoothstep(.09,.21,pane.x)*(1.-smoothstep(.77,.90,pane.x))*
                    smoothstep(.13,.22,pane.y)*(1.-smoothstep(.72,.83,pane.y));
        float window=frame*glass*step(.45,seed)*(1.-smoothstep(.28,.52,abs(n.y)));
        emission+=lerp(float3(.99,.65,.33),float3(.64,.75,.89),step(.90,seed))*window*(.48+.46*seed);
    } else if(tag==32.) {
        float3 toward=normalize(float3(p.x-lantern.x,0,p.z-lantern.z));
        float sweep=smoothstep(.79,.985,abs(dot(toward,beaconDirection())));
        emission+=float3(1.,.84,.53)*(.24+.75*sweep)*smoothstep(83.9,85.0,p.y)*(1.-smoothstep(87.8,88.7,p.y));
    } else if(tag>=33. && tag<34.) {
        // The shared atlas is 64 units tall by 128 across. Put the lens on
        // one figure, with a soft sub-frame rise and fall and a stable phase.
        float seed=frac(tag);
        float2 st=uv/float2(64.,128.);
        float pulse=1.-smoothstep(.012,.045,abs(frac(seconds*.4+seed)-.5));
        float2 spot=(st-float2(.29,.23+.54*seed))*float2(10.,19.);
        float flare=exp2(-dot(spot,spot))+.16*exp2(-dot(spot,spot)*.20);
        emission+=float3(1.,.98,.91)*pulse*flare;
    }
    if(distance(p.xz,padLeft.xz)<110.) {
        float3 normal=cross(ddx(p),ddy(p));normal*=rsqrt(max(1e-9,dot(normal,normal)));
        float left=padSpot(p,padLeft)*(.22+.78*abs(dot(normal,shuttleAim(padLeft))));
        float right=padSpot(p,padRight)*(.22+.78*abs(dot(normal,shuttleAim(padRight))));
        ill+=left*float3(.95,1.07,1.19)+right*float3(1.17,.98,.79);
        emission+=float3(.9,.90,.81)*(exp2(-dot(p-padLeft,p-padLeft)*.22)+exp2(-dot(p-padRight,p-padRight)*.22));
    }
    float gloss=tag==41.?.16:(tag==40.?.092:0.);
    float3 reflected=float3(0.,-1.,0.);float roof=0.;
    if(gloss>0.) {
        float3 normal=cross(ddx(p),ddy(p));normal*=rsqrt(max(1e-9,dot(normal,normal)));
        reflected=reflect(normalize(ray),normal);
        float up=dot(normal,ray)>0.?-normal.y:normal.y;
        roof=smoothstep(.35,.93,up);
    }
    float sheen,tube;
    float3 localized=streetAccents(p,reflected,gloss,tag,roof,sheen,tube,fwidth(p.xz));
    if(p.x < -490. && p.z>78. && p.z<560.) localized=localized/(1.+5.5*localized);
    // Reflected light is not an emissive light source.
    if(tag==39.) {
        float lens=smoothstep(.015,.16,base.r-base.b);
        float3 bankLens=float3(.72,.57,.32)*lens;
        emission+=bankLens;
        haloCut+=bankLens*.76;
    }
    if(tag==45.) emission+=float3(1.,.86,.57)*(.83+.17*saturate(base.r));
    if(tag==47.) {
        float lateral=dot(p.xz-float2(407.,-51.5),float2(.544639,.838671));
        float edge=abs(abs(lateral)-30.);
        float aa=clamp(fwidth(lateral),.025,.24);
        cable_glint=float3(.77,.85,.97)*(1.-smoothstep(.25-aa,.25+aa,edge));
        emission+=cable_glint;
    }
    ill+=localized/(1.+.66*localized);
    if(tag==44.) emission+=float3(.036,.055,.020)*saturate(localized.g)*smoothstep(.012,.14,base.g);
    if(tag==35.) ill+=bridgeLight(p);
    if(tag>=36. && tag<=38.) ill+=vesselLight(p,tag);
    if(tag==52.) ill+=statueLight(p);
    if(tag==42.) emission+=float3(1.,.032,.024)*redSignSpill(p)*(.48+.7*base);
    // Le filet lumineux des cables du pont reste visible mais ne fait pas de
    // halo : c'est le reflet du luminaire qui les longe, pas une lampe.
    night_emit=emission-cable_glint-haloCut;
    if(tube>0.) {
        emission+=float3(1.08,1.10,1.12)*tube;
        night_emit+=float3(.38,.39,.40)*max(0.,(tube-.19)/.81);
    }
    float3 exposed=base*ill+emission;
    // Preserve the folds and seams of the highly reflective canvas under
    // overlapping beams; leave the existing HDR display mapping downstream.
    if(tag==36. || tag==37.) exposed=1.06*exposed/(.91+exposed);
    float3 lit=saturate(exposed);
    lit+=sheen*(1.-lit)*float3(.955,.984,1.);
    [branch] if(tag==57.) {
        float3 light;
        lit=arcadeGlazing(p,lit,light);
        night_emit+=light;
    } else if(tag>=58. && tag<=60.) {
        float pane=1.-smoothstep(.033,.116,max(base.r,max(base.g,base.b)));
        float seed=windowHash(floor(float2(uv.x+12.,uv.y+7.)/float2(64.,64.))+float2(tag*3.,tag));
        float on=smoothstep(.19,.30,seed);
        float3 room=lerp(float3(1.,.69,.355),float3(1.,.85,.59),seed);
        if(tag==59.)room=lerp(room,float3(.62,.815,1.),smoothstep(.63,.9,seed));
        float curtain=.88+.12*cos(uv.y*.49);
        float3 light=room*(.45+.39*seed)*curtain*on*pane;
        lit+=light*(1.-lit);
        night_emit+=light*.27;
    }


    return lit+(1.-lit)*saturate(expertAir(ray,depth));
}
