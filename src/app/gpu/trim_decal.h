// Detail pass for the player's imported CCE Magic. Only called after shape validation.
// Local, reusable masks in texture space keep details attached to each damage mesh.
constexpr Map rearLetter[]={{26,0,0,40,24},{31,40,0,40,24}};
constexpr Map rearTrim[]={{33,0,0,32,16},{34,0,0,32,16},{41,0,0,32,16}};
inline float rect(float x,float y,float w,float h,float r){
    const float ax=std::abs(x)-w+r,ay=std::abs(y)-h+r;
    float px=std::max(ax,0.f),py=std::max(ay,0.f);
    return std::sqrt(px*px+py*py)+std::min(0.f,std::max(ax,ay))-r;
}
inline float pin(float dist,float half,float aa=.067f){
    return 1.f-smooth(half-aa,half+aa,std::abs(dist));
}
inline C relief(int slot,float u,float v){
    // The left and right panels both run from the outside edge inwards.
    const bool mid=slot==33;
    float width=mid?40.f:26.f;
    float x=(u-.5f)*width, y=v*16.f;
    float col=14.f+7.f*smooth(1.0f,11.5f,y)-9.f*smooth(12.f,16.f,y);
    // A subtle lip under the spoiler, kept dark even in direct sun.
    col+=5.f*pin(y-1.09f,.11f);
    const float d=mid ? rect(x,y-7.45f,12.15f,3.36f,.43f):
              rect(x-.6f+(y-8.f)*.24f,y-7.74f,10.78f,3.14f,.72f);
    // Recess, inner shadow and narrow edge highlight.
    const float top=1.f-smooth(4.5f,6.2f,y);
    const float base= smooth(9.2f,11.1f,y);
    const float side=1.f-std::max(top,base);
    col=col*(1.f-.70f*pin(d-.37f,.18f));
    float highlight=(mid?73.f:64.f)*top+side*(mid?54.f:46.f)+base*30.f;
    col+=highlight*pin(d,.216f);
    float inside=mid ? 9.f+16.f*smooth(5.3f,10.6f,y):11.f+11.f*smooth(5.f,10.f,y);
    if(mid){
       // Empty seat for the plate, deliberately no licence number.
       inside+=23.f*pin(d+.47f,.075f)*base;
       float dx=std::abs(x)-10.49f,dy=y-5.63f;
       float radial=std::sqrt(dx*dx+dy*dy);
       inside+=65.f*pin(radial-.257f,.10f);
       inside+=6.f*pin(y-9.88f,.105f);
    }else{
       // Paired smoked inserts. No emissive color, no fake tail lights.
       float xx=x-.6f+(y-8.f)*.24f;
       float inner=rect(std::abs(xx)-5.12f,y-7.74f,4.84f,2.54f,.32f);
       inside+=pin(inner,.143f)*((y<7.74f)?36.f:24.f);
       inside+=13.f*pin(y-7.72f,.093f);
       inside-=5.f*pin(xx,.14f);
       inside+=3.f*pin(y-8.17f,.055f);
    }
    col+=(inside-col)*(1.f-smooth(-.32f,-.11f,d));
    col+=12.f*pin(y-12.37f,.13f)+4.f*pin(y-12.77f,.07f);
    return {col,col,col*1.017f};
}
inline void backAndSides(Shell& shell){
    // Recover a continuous stencil from the same car's larger deck inscription.
    // The two 40x24 source tiles are missing the middle of the g at their joint.
    Field decal(128,56);
    for(const auto& t:trunk){
       const auto& src=shell.car->tiles[t.slot];
       for(int y=0;y<t.h;y++)for(int x=0;x<t.w;x++){
          auto ink=decode(unpack(deckSample(src,t.slot,x,y)),1);
          decal.data[(y+t.y)*128+t.x+x]=ink;
       }
    }
    for(const auto& t:rearLetter){
       auto out=shell.pixels.data()+t.slot*Shell::stride;
       for(int y=0;y<128;++y)for(int x=0;x<256;++x){
          const float u=t.x+(x+.5f)*t.w/256.f, v=(y+.5f)*t.h/128.f;
          const float px=(u-.3f)*128.f/65.35f-.5f,py=(v-.46f)*56.f/23.2f-.5f;
          const float coverage=decal.at(px,py,3).r;
          const float edge=smooth(-.24f,.28f,px)*(1.f-smooth(126.7f,127.4f,px));
          float base=4.f+36.f*smooth(4.f,20.2f,v)-17.f*smooth(20.5f,24.1f,v);
          base*=1.f-.19f*smooth(51.f,80.f,u);
          const float value=base+(220.f-base)*(coverage*edge);
          out[y*256+x]=pack({value,value,value});
       }
       mips(out);
    }
    for(const auto& t:rearTrim){
       auto out=shell.pixels.data()+t.slot*Shell::stride;
       for(int y=0;y<128;++y)for(int x=0;x<256;++x){
          out[y*256+x]=pack(relief(t.slot,(x+.5f)/256.f,(y+.5f)/128.f));
       }
       mips(out);
    }
}

// Door number. Fitted to the outline of the source 33 in the three stacked
// door panels. Use a single contour across the joins rather than 3 filters.
// All coordinates here are in the source's 96x50 pixel frame.
constexpr Map doors[]={{30,0,0,96,15},{1,0,15,96,18},{3,0,33,96,17}};
inline float digitDist(float x,float y){
    struct P{float x,y;};
    constexpr P path[]={{50.8f,4.7f},{60.8f,4.7f},{63.0f,7.5f},{60.0f,18.55f},
      {56.8f,21.65f},{58.45f,24.15f},{55.05f,36.5f},{51.3f,39.4f},
      {39.3f,39.4f},{37.6f,36.85f},{39.92f,28.1f},{43.1f,28.1f},{41.67f,33.77f},
      {52.26f,33.77f},{54.66f,24.54f},{49.45f,24.54f},{50.84f,19.18f},
      {56.08f,19.18f},{58.46f,10.74f},{49.52f,10.74f},{48.36f,14.9f},{44.99f,14.9f},
      {46.98f,7.85f}};
    if(x<34.f||x>66.f)return 4.f;
    bool odd=false; float dd=16.f;
    P a=path[sizeof(path)/sizeof(P)-1];
    for(const auto& b:path){
       const float x0=x-a.x,y0=y-a.y,dx=b.x-a.x,dy=b.y-a.y;
       const float t=std::clamp((x0*dx+y0*dy)/(dx*dx+dy*dy),0.f,1.f);
       const float rx=x0-dx*t,ry=y0-dy*t;
       dd=std::min(dd,rx*rx+ry*ry);
       if((a.y>y)!=(b.y>y) && (x0*dy<dx*y0)==(dy>0.f))odd=!odd;
       a=b;
    }
    return (odd?-1.f:1.f)*std::sqrt(dd);
}
inline void doorNumbers(Shell& shell){
    for(const auto& t:doors){
       auto out=shell.pixels.data()+t.slot*Shell::stride;
       for(int y=0;y<128;y++)for(int x=0;x<256;x++){
          const float u=(x+.5f)*96.f/256.f,v=t.y+(y+.5f)*t.h/128.f;
          if(v<1.7f||v>42.f||u<(v<24.f?39.5f:35.15f)||u>(v<21.8f?87.85f:(v<33.f?84.4f:79.95f)))continue;
          const float d=std::min(digitDist(u,v),digitDist(u-21.42f,v));
          float paint=47.f*smooth(3.f,16.f,v)*(1.f-smooth(16.f,26.f,v))*(1.f-.25f*smooth(49.f,86.f,u));
          C under={paint,paint,paint};
          if(v>13.88f && v<15.f){
             under=mix(under,{123.f,49.f,41.f},smooth(13.88f,14.17f,v));
          }
          if(v>33.f){
             // The coachline can be seen between the figures.
             under=mix(under,{82.f,24.f,0.f},pin(v-36.5f,1.23f,.33f));
             under=mix(under,{131.f,115.f,0.f},pin(v-36.55f,.35f,.28f));
             under=mix(under,{82.f,24.f,0.f},pin(v-41.1f,.87f,.23f));
          }
          float low=smooth(24.f,40.f,v);
          C paper=mix({223.f,223.f,222.f},{122.f,121.f,119.f},low);
          C red=mix({184.f,15.f,26.f},{101.f,4.f,10.f},low);
          const C key=mix(under,paper,1.f-smooth(1.38f,1.88f,d));
          out[y*256+x]=pack(mix(key,red,1.f-smooth(-.185f,.265f,d)));
       }
       mips(out);
    }
}
