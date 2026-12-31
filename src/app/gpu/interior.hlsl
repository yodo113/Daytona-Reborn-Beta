// Camera rays in the car's local coordinates. All distances are model units.
// Closed, dark rear bulkhead limits the view. No sampling through the windshield.
struct BarHit {float t,coverage,light;};
void pipeHit(float3 p,float3 v,float3 a,float3 b,float r,float aa,inout BarHit hit) {
    float3 axis=b-a;
    float inv=rcp(dot(axis,axis));
    float3 w=p-a;
    float3 d=v-axis*(dot(axis,v)*inv);
    float3 h=w-axis*(dot(axis,w)*inv);
    float dd=max(1.e-6,dot(d,d));
    float t=-dot(h,d)/dd;
    float3 closest=h+t*d;
    float dist=length(closest);
    if(dist>r+aa || t<0.)return;
    t-=sqrt(max(r*r-dist*dist,0.)/dd);
    float along=dot(axis,w+t*v)*inv;
    if(t<.001 || t>=hit.t || along<0. || along>1.)return;
    float3 n=normalize(h+t*d+1.e-8);
    float key=saturate(dot(n,float3(-.32,.84,-.435)));
    float glint=saturate(dot(n,normalize(float3(-.3,.8,-.48)-v)));
    hit.t=t;
    hit.coverage=1.-smoothstep(r-aa,r+aa,dist);
    hit.light=.15+.43*key+.34*pow(glint,12.);
}
float3 interior(float3 p,float3 v,float3 stock) {
    // Inner quarter panels converge towards the roof. Rays cannot see the dash.
    float side=sign(v.x);
    float tSide=(.569-side*p.x)/max(.0001,abs(v.x));
    float tBack=(-.43-p.z)/v.z;
    float3 q=p+v*min(tBack,tSide);
    float3 shadow=float3(.024,.036,.056);
    float3 cabin=shadow+.029*saturate(q.y-.38);
    if (tSide<tBack) {
        float bead=1.-smoothstep(.001,.019,abs(q.y-.785));
        cabin+=float3(.049,.062,.087)*(.38+.85*saturate(q.y-.45)+bead);
    }
    float aa=clamp(.0022*p.z*(-1.),.002,.008);
    BarHit hit;
    hit.t=max(.005,min(tBack,tSide)); hit.coverage=0.; hit.light=0.;
    // Main hoop behind the seats and the two offset diagonals.
    pipeHit(p,v,float3(-.46,1.138,-.885),float3(.46,1.138,-.885),.023,aa,hit);
    pipeHit(p,v,float3(-.48,.445,-.835),float3(.443,1.114,-.835),.020,aa,hit);
    pipeHit(p,v,float3(.48,.445,-.894),float3(-.443,1.114,-.894),.020,aa,hit);
    pipeHit(p,v,float3(-.54,.619,-.924),float3(.54,.619,-.924),.018,aa,hit);
    [unroll] for(int k=-1;k<=1;k+=2) {
        float3 top=float3(k*.445,1.138,-.885);
        pipeHit(p,v,top,float3(k*.517,.35,-.838),.024,aa,hit);
        pipeHit(p,v,top,float3(k*.534,.748,-1.72),.024,aa,hit);
        pipeHit(p,v,float3(k*.325,1.256,-1.18),top,.018,aa,hit);
    }
    float3 tubes=float3(.55,.64,.74)*hit.light;
#ifdef GLASS_NIGHT
    tubes*=float3(.60,.67,.79);
    cabin*=.59;
#endif
    float3 inside=lerp(cabin,tubes,hit.coverage);
    // Keep the original moving cloud layer across both the cage and the rear trim.
    float height=smoothstep(.89,1.24,p.y);
    float3 transmission=inside*float3(.35,.38,.40);
    float3 glaze=stock*(.76+.15*height);
    return saturate(glaze+transmission*(1.-.35*glaze));
}
