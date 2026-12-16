#pragma once
#include <stdint.h>

namespace workspace {
// Chromium sends one independent LZ4 block per frame. Reject incomplete frames,
// out-of-range matches and length extensions before modifying the front buffer.
inline bool unpack(const uint8_t* src,unsigned size,uint8_t* dst,unsigned capacity) {
    unsigned i=0, out=0;
    auto length=[&](unsigned n,unsigned limit,unsigned& count) {
        if (n>limit) return false;
        if (n==15) {
            unsigned next;
            do {
                if (i==size || (next=src[i++])>limit-n) return false;
                n+=next;
            } while (next==255);
        }
        count=n;
        return true;
    };
    while (i<size) {
        unsigned token=src[i++], n;
        if (!length(token>>4,capacity-out,n) || n>size-i) return false;
        __builtin_memcpy(dst+out,src+i,n);
        i+=n;
        out+=n;
        if (i==size) return out==capacity;
        if (size-i<2 || capacity-out<4) return false;
        unsigned distance=src[i]+256u*src[i+1];
        i+=2;
        if (!distance || distance>out || !length(token&15,capacity-out-4,n)) return false;
        // Repeating pixels can span most of a page. Grow the available
        // prefix after each copy so even an overlapping match uses disjoint
        // memcpy ranges. Tiny matches are cheaper to expand directly.
        unsigned remaining=n+4;
        if (remaining<16) {
            for (unsigned j=0;j<remaining;++j,++out) dst[out]=dst[out-distance];
        } else {
            auto* prefix=dst+out-distance;
            while (remaining) {
                unsigned chunk=remaining<distance?remaining:distance;
                __builtin_memcpy(dst+out,prefix,chunk);
                out+=chunk;
                remaining-=chunk;
                distance+=chunk;
            }
        }
    }
    return false;
}

inline int digit(char c) {
    if (c>='A' && c<='Z') return c-'A';
    if (c>='a' && c<='z') return c-'a'+26;
    if (c>='0' && c<='9') return c-'0'+52;
    return c=='+'?62:c=='/'?63:-1;
}

// A line may span many DMA completions. Ignore diagnostics, intent replies
// and malformed/oversized packets until the next line boundary.
template<unsigned N>
struct Decoder {
    uint8_t bytes[N+1];
    unsigned used, bits, acc, pos, pad;
    bool bad;
    char tag;
    template<typename Receiver>
    void feed(const char* data,unsigned size,Receiver receiver) {
        for (unsigned i=0;i<size;++i) {
            char c=data[i];
            if (c=='\n') {
                if (!bad && pos>=2 && (pos-2)%4==0 && bits==pad*2) {
                    bytes[used]=0;
                    receiver(tag,bytes,used);
                }
                pos=used=bits=acc=pad=0;
                bad=false;
            } else if (!bad) {
                if (pos==0) bad=c!='W';
                else if (pos==1) tag=c;
                else if (c=='=') bad=++pad>2;
                else {
                    int d=digit(c);
                    if (d<0 || pad || used>=N) { bad=true; continue; }
                    bits+=6;
                    acc=(acc<<6)|unsigned(d);
                    if (bits>=8) {
                        bits-=8;
                        bytes[used++]=uint8_t(acc>>bits);
                    }
                }
                ++pos;
            }
        }
    }
};
}
