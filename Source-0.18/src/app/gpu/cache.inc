    // The versioned filename identifies the bake algorithm. The key identifies
    // the ordered opaque triangles from the selected circuit.
    struct GridHeader {
        uint64_t key;
        int32_t xmin, zmin, width, depth;
        uint32_t levels, checksum;
    };
    static_assert(sizeof(Level)==20 && sizeof(GridHeader)==32);
    std::vector<uint32_t> offsets;
    std::vector<Level> packed;

    uint32_t payload_hash(const GridHeader& h, const std::vector<uint32_t>& index,
                          const std::vector<Level>& data) const {
        auto sum=SDL_murmur3_32(&h, offsetof(GridHeader,checksum), 0);
        sum=SDL_murmur3_32(index.data(), index.size()*sizeof(uint32_t), sum);
        return SDL_murmur3_32(data.data(),data.size()*sizeof(Level),sum);
    }
    bool read_cache(const std::filesystem::path& path,uint64_t key) {
        std::ifstream file(path,std::ios::binary|std::ios::ate);
        if(!file)return false;
        const auto size=file.tellg(); file.seekg(0);
        GridHeader h{};
        if(!file.read(reinterpret_cast<char*>(&h),sizeof h) || h.key!=key ||
           h.width<=0 || h.depth<=0 || !h.levels || size>256*1024*1024)return false;
        auto cells=uint64_t(h.width)*h.depth;
        if(cells>16000000 || size!=static_cast<std::streamoff>(sizeof h+(cells+1)*4+uint64_t(h.levels)*sizeof(Level)))return false;
        std::vector<uint32_t> index(cells+1);
        std::vector<Level> levels(h.levels);
        if(!file.read(reinterpret_cast<char*>(index.data()),index.size()*4) ||
           !file.read(reinterpret_cast<char*>(levels.data()),levels.size()*sizeof(Level)) ||
           index.front()!=0 || index.back()!=h.levels || !std::is_sorted(index.begin(),index.end()) ||
           payload_hash(h,index,levels)!=h.checksum)return false;
        xmin=h.xmin; zmin=h.zmin; width=h.width; depth=h.depth; stored=h.levels;
        columns.clear(); offsets.swap(index); packed.swap(levels);
        return true;
    }
    bool write_cache(const std::filesystem::path& path,uint64_t key) const {
        std::vector<uint32_t> index;
        std::vector<Level> levels;
        levels.reserve(stored); index.reserve(columns.size()+1);
        for(const auto& col:columns){
            index.push_back(static_cast<uint32_t>(levels.size()));
            levels.insert(levels.end(),col.begin(),col.end());
        }
        index.push_back(static_cast<uint32_t>(levels.size()));
        GridHeader h{key,xmin,zmin,width,depth,static_cast<uint32_t>(stored),0};
        h.checksum=payload_hash(h,index,levels);
        auto tmp=path;
        tmp += "."+std::to_string(_getpid())+"."+std::to_string(SDL_GetPerformanceCounter())+".tmp";
        std::ofstream file(tmp,std::ios::binary|std::ios::trunc);
        if(!file)return false;
        file.write(reinterpret_cast<const char*>(&h),sizeof h);
        file.write(reinterpret_cast<const char*>(index.data()),index.size()*4);
        file.write(reinterpret_cast<const char*>(levels.data()),levels.size()*sizeof(Level));
        file.close();
        std::error_code error;
        if(file){std::filesystem::rename(tmp,path,error); if(!error)return true;}
        std::filesystem::remove(tmp,error); return false;
    }
