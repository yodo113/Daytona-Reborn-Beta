#include "app/gpu/garage_body.h"
#include "app/gpu/nightona.h"
#include <SDL3/SDL.h>
#include <stdexcept>
#include <cstdio>

void check(bool ok, const char *msg) {
    if(!ok) throw std::runtime_error(msg);
}

static void pit_lighting() {
    using namespace nightona;
    auto lane=[](const auto& path,const ServiceBay& bay){
        rt::GeoPoly cam{};
        cam.window=1;
        cam.object_focus_x=cam.object_focus_y=410;
        cam.object_matrix[0]=cam.object_matrix[4]=cam.object_matrix[8]=1;
        for(const auto& point:path){
            cam.object_matrix[9]=-point.x;
            cam.object_matrix[10]=-point.y-1.f;
            cam.object_matrix[11]=26.f-point.z;
            std::vector<rt::GeoPoly> fixtures;
            ServiceLight u{};
            pit_approach(fixtures,cam,u,path,bay.exposure);
            check(u.lane[0]==float(std::size(path)) && u.lane[1]>0,"unlit pit approach");
            for(size_t j=1;j<std::size(path);j++)
                check(u.path[j][3]>u.path[j-1][3],"path discontinuity");
        }
        const auto& end=path[std::size(path)-1];
        check(end.x==bay.centre.x && end.y==bay.centre.y && end.z==bay.centre.z,"lane misses service bay");
    };
    lane(speedway_lane,service_bays[0]);
    lane(canyon_lane,service_bays[1]);
    lane(seaside_lane,service_bays[2]);
    for(const auto& bay:service_bays){
        rt::GeoPoly cam{};
        cam.window=1;
        cam.object_focus_x=cam.object_focus_y=410;
        cam.object_matrix[0]=cam.object_matrix[4]=cam.object_matrix[8]=1;
        cam.object_matrix[9]=-bay.centre.x;
        cam.object_matrix[10]=-bay.centre.y-1;
        cam.object_matrix[11]=10-bay.centre.z;
        rt::GeoPoly head{};
        head.window=1;head.object_oba=0x953341;
        head.object_matrix[0]=head.object_matrix[4]=head.object_matrix[8]=1;
        head.object_matrix[11]=10;
        std::vector<rt::GeoPoly> lights;
        ServiceLight u{};
        pit_fixtures(lights,cam,bay,{head,head,head},u);
        check(u.forward[2]==1 && u.bay[3]>.0f,"duplicated crew head or missing garage");
        auto count=[&](unsigned id){
            return std::count_if(lights.begin(),lights.end(),[&](const auto& p){return p.local_solid_palette==id;});
        };
        check(count(pit_lens)==2 && count(helmet_lens)==1,"incorrect source count");
        check(std::abs(u.helmets[0][0]-bay.centre.x-.124f)<.001f,"head detached");
        lights.clear();
        head.object_matrix[0]=head.object_matrix[4]=0;
        head.object_matrix[1]=-1;head.object_matrix[3]=1;
        ServiceLight v{};
        pit_fixtures(lights,cam,bay,{head},v);
        check(v.beams[0][1]<-.9f && u.beams[0][0]>.9f,"beam does not follow head");
        check(u.bay[0]==v.bay[0] && u.bay[2]==v.bay[2],"garage shifted with crew");
        cam.object_matrix[11]+=100;
        lights.clear();
        ServiceLight far{};
        pit_fixtures(lights,cam,bay,{head},far);
        check(lights.empty() && far.bay[3]==0,"distant service lighting");
    }
}

int main(int argc,char** argv) try {
    pit_lighting();
    check(SDL_Init(0),"SDL");
    // A quad with exactly one corner behind the lens grows to five vertices.
    rt::GeoVertex v[8]{};
    for(int k=0;k<4;k++) {
        v[k].p[0]=k ? .2f : 0.f;
        v[k].p[1]=k==0 ? 0.f : 8.f;
        v[k].ox=k==0 ? -1.f : 1.f;
    }
    auto count=app::car_clip::clip_near(v,4);
    check(count==5,"incorrect polygon size");
    for(int i:{0,4})check(v[i].p[0]==.1f && v[i].p[1]==4.f && v[i].ox==0.f,"bad UV interpolation");
    rt::GeoVertex behind[8]{};
    check(app::car_clip::clip_near(behind,3)==0,"fully hidden triangle survived");

    std::vector<rt::GeoPoly> source(2);
    auto& body=source[0];
    body.window=1;body.mobile_key.part=0x7d68;body.luma=174;
    body.object_focus_x=body.object_focus_y=410;
    body.object_matrix[4]=1;
    source[1]=body;source[1].mobile_key.slot=42; // the opponent is not affected
    app::garage::Shell shell;
    auto pane=[](const rt::GeoPoly&){return false;};
    check(&shell.draw(source,false,pane)==&source,"empty pack changed the scene");
    const bool local=argc==2 && std::string_view(argv[1])=="--local";
    for(int id=1;id<(local?app::garage::count:2);id++) {
        if(local) {
            shell.select(id);
            check(bool(shell.car),"missing local car");
            const auto &fit=shell.windows;
            check(fit.front[0]>.4f && fit.rear[0]>.4f,"missing panel width");
            check(fit.front[3]>fit.roof[1] && fit.rear[3]<fit.roof[0],"wrong glass slope");
            check(fit.roof[2]>.25f && fit.roof[3]>.25f,"missing roof edge");
            check(fit.front[1]<fit.front[2] && fit.rear[1]<fit.rear[2],"glass inverted");
            body.object_matrix[0]=body.object_matrix[8]=1;
            body.object_matrix[2]=body.object_matrix[6]=0;
            body.object_matrix[11]=4.35f;
            if(id>=app::garage::first_cce){
                using namespace app::garage;
                check(!shell.car->damage[0].empty(),"missing CCE damage");
                auto& regular=shell.car->faces;
                auto changed=[&](unsigned mesh) {
                    body.object_oba=mesh;
                    shell.draw(source,true,pane);
                    check(shell.damage_state==impact(mesh),"wrong body state");
                    check(shell.windows.front[0]>.35f && shell.windows.rear[0]>.35f,"damaged glass missing");
                    float delta=0;
                    for(size_t n=0;n<shell.damaged.size();++n){
                        const auto& f=shell.damaged[n];
                        for(int j=0;j<f.n;++j) {
                            auto a=f.v[j];auto b=regular[n].v[j];
                            delta+=std::abs(a.x-b.x)+std::abs(a.y-b.y)+std::abs(a.z-b.z);
                        }
                    }
                    check(delta>.1f,"collision left shell intact");
                };
                changed(0x8dcc31);
                changed(0x8ebb52);
                changed(0x8df664);
                changed(0x8f8040);
                changed(0x8e911f);
                body.object_oba=0x95ff9d;
                shell.draw(source,false,pane);
                check(!shell.damage_state && &shell.exterior(0x960dae)==&regular,"repair failed");
                body.object_oba=0;
            }
            // Material assignment must work without an arcade pane in the scene.
            const auto& active=shell.draw(source,true,pane);
            unsigned front=0,rear=0;
            for(auto& poly:active) if(app::garage::window_surface(poly)){
                check(poly.local_texture>=31,"borrowed stock material");
                if(poly.local_solid_palette==1+app::garage::Pane) ++rear;
                else ++front;
            }
            check(front>0 && rear>0,"glass missing");
            for(const auto& poly:shell.draw(source,false,pane))
                check(!app::garage::window_surface(poly),"disabled glass still active");
            std::printf("fit %d: front %u, rear %u, widths %.3f %.3f\n",id,front,rear,fit.front[0],fit.rear[0]);
        }else{
            auto example=std::make_shared<app::garage::Model>();
            example->faces.push_back({0,0,3,0,{{-1,0,-2,0,0},{1,0,2,1,0},{0,1,1,.5f,1}}});
            shell.car=example;
        }
        unsigned clipped=0;
        for(int tick=0;tick<=200;tick++){
            auto& m=body.object_matrix;
            float angle=.6f*std::sin(.035f*tick);
            m[0]=m[8]=std::cos(angle);m[2]=std::sin(angle);m[6]=-m[2];
            m[11]=.25f+.045f*std::abs(100-tick);
            const auto &result=shell.draw(source,local,pane);
            check(&result!=&source && result.size()>1,"whole car reverted or vanished");
            check(result[0].mobile_key.slot==42,"opponent replaced");
            for(size_t k=1;k<result.size();k++){
                auto& p=result[k];
                check(p.local_texture>=31 && p.num_vertices>=3 && p.num_vertices<=5,"original paint appeared");
                if(local && (p.local_solid_palette==1+app::garage::Pane ||
                             p.local_solid_palette==1+app::garage::Windscreen))
                    check(app::garage::window_surface(p),"detached glass");
                for(int i=0;i<p.num_vertices;i++){
                    auto &a=p.v[i];
                    check(a.p[0]>=.1f && std::isfinite(a.x/a.p[0]) && std::isfinite(a.y/a.p[0]),"invalid camera vertex");
                    clipped+=a.p[0]==.1f;
                }
            }
        }
        check(clipped>0,"test never cut the mesh");
        if(local) {
            const auto count=shell.car->tiles.size();
            const auto stride=app::garage::Shell::stride;
            check(shell.pixels.size()==(count+1)*stride,"cockpit texture missing");
            auto begin=shell.pixels.begin()+count*stride;
            check(std::count_if(begin,begin+256*128,[](auto px){return (px&0xffffff)!=0;})>16384,
                  "empty bonnet");
        }
        // These two shapes share the exterior key. The driver's instruments
        // and an opponent must survive; the exterior glass must never appear.
        for(unsigned dashboard:{0x94fff9u,0x9506a8u}) {
            auto hood=body;
            hood.object_oba=dashboard;
            hood.num_vertices=hood.source_num_vertices=3;
            hood.texheader[0]=0x4400; hood.texheader[2]=0x1a9a;
            hood.v[0].ox=.255f; hood.v[0].oz=1.1f;
            auto gauge=hood, lettering=hood, rival=hood;
            gauge.texheader[0]=0x441a; gauge.texheader[2]=0x1820;
            lettering.texheader[0]=0x6412; lettering.texheader[2]=0x1d08;
            rival.mobile_key.slot=42;
            std::vector<rt::GeoPoly> inside{rival,hood,lettering,gauge};
            for(bool glass:{false,true}) {
                const auto& result=shell.draw(inside,glass,pane);
                check(result.size()==3 && !shell.close_view,"exterior covering the dashboard");
                check(result[0].mobile_key.slot==42 && !result[0].local_texture,"opponent repainted");
                check(result[1].local_texture==31+shell.car->tiles.size(),"wrong bonnet paint");
                check(result[1].v[0].p[1]==6.f && result[1].v[0].p[2]==4.f,"bad bonnet UVs");
                check(!result[2].local_texture && result[2].texheader[2]==0x1820,"gauges lost");
            }
        }
        std::vector<rt::GeoPoly> clear_view{source[1]};
        check(&shell.draw(clear_view,true,pane)==&clear_view && !shell.close_view,"road-only view obstructed");
        std::printf("car %d: 201 poses, %u clipped vertices, no fallback\n",id,clipped);
    }
    SDL_Quit();
    return 0;
}catch(const std::exception& e) {std::fprintf(stderr,"%s\n",e.what());return 1;}
