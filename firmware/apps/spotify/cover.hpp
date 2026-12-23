#pragma once
#include "app.hpp"
#include <lvgl.h>
#include <src/libs/tjpgd/tjpgd.h>
#include <cstring>

namespace dial {
// The LVGL 9.3 TJpgDec fork emits BGR bytes. Decode off the UI thread.
inline bool decodeCover(const string& jpeg,Cover& cover) {
    struct Reader { const string& bytes; size_t pos; Cover& out; } input{jpeg,0,cover};
    JDEC decoder{};
    alignas(4) uint8_t pool[4096];
    auto read=[](JDEC* jd,uint8_t* dest,size_t n) -> size_t {
        auto& r=*static_cast<Reader*>(jd->device);
        n=std::min(n,r.bytes.size()-r.pos);
        if (dest) std::memcpy(dest,r.bytes.data()+r.pos,n);
        r.pos+=n;
        return n;
    };
    if (jd_prepare(&decoder,read,pool,sizeof pool,&input)!=JDR_OK ||
        decoder.width<64 || decoder.width>1024 || decoder.height!=decoder.width) return false;
    cover.side=std::min<int>(decoder.width,cover.side);
    cover.pixels.resize(cover.side*cover.side);
    auto write=[](JDEC* jd,void* data,JRECT* rect) -> int {
        auto& out=static_cast<Reader*>(jd->device)->out;
        auto& pixels=out.pixels;
        int n=out.side;
        auto bgr=static_cast<uint8_t*>(data);
        for (int y=rect->top;y<=rect->bottom;++y)
            for (int x=rect->left;x<=rect->right;++x,bgr+=3)
                pixels[n*(n*y/jd->height)+n*x/jd->width]=((bgr[2]&248)<<8)|((bgr[1]&252)<<3)|(bgr[0]>>3);
        return 1;
    };
    return jd_decomp(&decoder,write,0)==JDR_OK;
}
}
