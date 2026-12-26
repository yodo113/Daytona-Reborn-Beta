// Regular XZ columns. Only nonzero probes occupy a vertical entry.
    struct Level { int y; Openness light; };
    std::vector<std::vector<Level>> columns;
    int xmin=0, zmin=0, width=0, depth=0;
    size_t stored=0;

    const Openness& visibility(std::array<int,3> cell) const {
        static const Openness dark{};
        unsigned x=unsigned(cell[0]-xmin), z=unsigned(cell[2]-zmin);
        if(x>=unsigned(width) || z>=unsigned(depth)) return dark;
        if(!offsets.empty()){
            auto ci=size_t(z)*width+x;
            auto begin=packed.begin()+offsets[ci],end=packed.begin()+offsets[ci+1];
            auto it=std::lower_bound(begin,end,cell[1],[](const Level& level,int y){return level.y<y;});
            return it!=end && it->y==cell[1] ? it->light : dark;
        }
        const auto& col=columns[z*width+x];
        auto it=std::lower_bound(col.begin(),col.end(),cell[1],
                                 [](const Level& level,int y){return level.y<y;});
        return it!=col.end() && it->y==cell[1] ? it->light : dark;
    }

    // Enumerate every ceiling within the original 24-unit vertical ray.
    // The same column index also answers the sky test beyond each opening.
    void bake() {
         stored=0; width=depth=0; columns.clear();
        if(nodes.empty())return;
        const auto& bounds=nodes.front();
        xmin=int(std::floor(bounds.lo[0]/spacing))-1; zmin=int(std::floor(bounds.lo[2]/spacing))-1;
        width=int(std::ceil(bounds.hi[0]/spacing))-xmin+2;
        depth=int(std::ceil(bounds.hi[2]/spacing))-zmin+2;
        columns.resize(size_t(width)*depth);
        constexpr int side=8;
        int nx=(width+side-1)/side,nz=(depth+side-1)/side;
        std::vector<std::vector<int>> bins(size_t(nx)*nz);
        auto binx=[&](float x){return int(std::floor((x/spacing-xmin)/side));};
        auto binz=[&](float z){return int(std::floor((z/spacing-zmin)/side));};
        for(int i=0;i<int(triangles.size());++i){
            const auto& t=triangles[i];
            int a=binx(std::min({t.a[0],t.b[0],t.c[0]})),b=binx(std::max({t.a[0],t.b[0],t.c[0]}));
            int c=binz(std::min({t.a[2],t.b[2],t.c[2]})),d=binz(std::max({t.a[2],t.b[2],t.c[2]}));
            for(int z=c;z<=d;++z)for(int x=a;x<=b;++x)bins[z*nx+x].push_back(i);
        }
        auto surfaces=[&](float x,float z,std::vector<float>* heights){
            float highest=-std::numeric_limits<float>::infinity();
            int bx=binx(x),bz=binz(z);
            if(bx<0 || bz<0 || bx>=nx || bz>=nz)return highest;
            for(int index:bins[bz*nx+bx]){
                const auto& t=triangles[index];
                Vec e=sub(t.b,t.a),f=sub(t.c,t.a),h={f[2],0,-f[0]};
                float det=dot(e,h);
                if(std::abs(det)<1.e-8f)continue;
                Vec s={x-t.a[0],-t.a[1],z-t.a[2]};
                float u=dot(s,h)/det;
                if(u<0 || u>1)continue;
                Vec q=cross(s,e);float v=q[1]/det;
                if(v<0 || u+v>1)continue;
                float y=dot(f,q)/det;
                highest=std::max(highest,y);
                if(heights)heights->push_back(y);
            }
            return highest;
        };
        std::atomic<int> next{0};
        auto worker=[&]{
            std::vector<float> roofs;
            std::vector<int> layers;
            for(int z;(z=next.fetch_add(1))<depth;){
                for(int x=0;x<width;++x){
                    float wx=(x+xmin)*spacing,wz=(z+zmin)*spacing;
                    roofs.clear();layers.clear();surfaces(wx,wz,&roofs);
                    if(roofs.empty())continue;
                    for(float y:roofs){
                        int lo=int(std::ceil((y-24.f)/spacing)),hi=int(std::floor((y-.01f)/spacing));
                        for(int l=lo;l<=hi;++l)layers.push_back(l);
                    }
                    std::sort(layers.begin(),layers.end());
                    layers.erase(std::unique(layers.begin(),layers.end()),layers.end());
                    std::array<std::array<float,4>,16> sky_top;
                    for(unsigned i=0;i<16;++i)for(int k=0;k<4;++k){
                        float r=3.f*(k+1);auto dir=directions[i];
                        sky_top[i][k]=surfaces(wx+dir[0]*r,wz+dir[2]*r,nullptr);
                    }
                    auto& col=columns[size_t(z)*width+x];
                    for(int l:layers){
                        Vec p={wx,l*spacing,wz};
                        Openness open{};bool lit=false;
                        for(unsigned i=0;i<16;++i)for(int k=0;k<4;++k){
                            float r=3.f*(k+1);auto dir=directions[i];
                            if(sky_top[i][k]>p[1]+dir[1]*r+.01f)continue;
                            if(hit(0,p,dir,r))break;
                            open[i]=static_cast<unsigned char>(255.f/(1.f+r*r/36.f));
                            lit=true;break;
                        }
                        if(lit)col.push_back({l,open});
                    }
                }
            }
        };
         std::array<std::thread,3> background;
        for(auto& w:background)w=std::thread(worker);
        worker();
        for(auto& w:background)w.join();
         for(const auto& c:columns)stored+=c.size();
    }
public:
    size_t lit_probes() const{return stored;}
