#include "cap/space.hpp"
#include <aether/ring.hpp>
#include <aether/session.hpp>
#include <aether/workspace.hpp>
#include <string.h>
#include <assert.h>
#include <stdio.h>

int main() {
    cap::Object object{cap::Type::frame, 0x1000, 0};
    cap::Space owner, recipient;
    owner.seed(abi::memory, object, abi::read | abi::grant | abi::revoke);
    cap::Token child{};
    assert(!owner.derive(abi::memory | (uint64_t(abi::write) << 32), child));
    assert(owner.derive(abi::memory | (uint64_t(abi::read) << 32), child));
    auto first = recipient.accept(child);
    assert(first && !owner.lookup(first, abi::read));
    assert(!recipient.lookup(first | (1ull << 32), abi::read));
    assert(!recipient.require(first, cap::Type::console, abi::read));
    assert(recipient.require(first, cap::Type::frame, abi::read) == &object);
    assert(!recipient.derive(first | (uint64_t(abi::read) << 32), child));
    assert(recipient.drop(first));
    auto second = recipient.accept(child);
    assert(second && second != first && !recipient.lookup(first, abi::read));
    for (unsigned i = 1; i < 48; ++i) assert(recipient.accept(child));
    assert(!recipient.accept(child));
    assert(!recipient.revoke(second));
    assert(owner.revoke(abi::memory));
    assert(!recipient.lookup(second, abi::read));
    assert(!recipient.accept(child));
    assert(owner.require(abi::memory, cap::Type::frame, abi::read) == &object);

    abi::Ring<uint64_t, 4> queue{};
    queue.head = queue.tail = UINT32_MAX - 2;
    for (unsigned i = 0; i < 4; ++i) assert(queue.push(i));
    assert(!queue.push(7));
    uint64_t value;
    for (unsigned i = 0; i < 4; ++i) assert(queue.pop(value) && value == i);
    assert(!queue.pop(value));
    workspace::Decoder<5> decoder{};
    int count=0;
    auto receive=[&](char tag, const uint8_t* data, unsigned n) {
        assert(tag=='T' && n==5 && !memcmp(data,"hello",5));
        ++count;
    };
    const char packets[]="boot\nWT@@==\nWTYWJjZGVm\nWTaGVsbG8=\n";
    for (char c : packets) decoder.feed(&c,1,receive);
    assert(count==1);
    uint8_t decoded[12]{};
    const uint8_t compressed[]={0x21, 'a','b',2,0,0x50,'0','1','2','3','4'};
    assert(workspace::unpack(compressed,sizeof(compressed),decoded,sizeof(decoded)));
    assert(!memcmp(decoded,"abababa01234",12));
    const uint8_t invalid[]={0x01,1,0};
    assert(!workspace::unpack(invalid,sizeof(invalid),decoded,sizeof(decoded)));
    assert(!workspace::unpack(compressed,sizeof(compressed)-1,decoded,sizeof(decoded)));
    assert(!workspace::unpack(compressed,sizeof(compressed),decoded,6));
    uint8_t pixels[1031]{};
    const uint8_t solid[]={0x3f,'r','g','b',3,0,255,255,255,244,0};
    assert(workspace::unpack(solid,sizeof(solid),pixels,sizeof(pixels)));
    assert(!workspace::unpack(solid,sizeof(solid),pixels,sizeof(pixels)-1));
    for (unsigned i=0;i<sizeof(pixels);i++) assert(pixels[i]=="rgb"[i%3]);
    abi::Appearance original{0x31495541,2,5,15,0};
    assert(original.valid());
    abi::Appearance extended{0x31495541,5,5,255,0};
    assert(extended.valid());
    extended.wallpaper=abi::wallpaper_count;
    assert(!extended.valid());
    puts("PASS legacy preferences and extended wallpaper bounds");
    puts("PASS workspace framing and bounded frame decompression");
    puts("PASS generation, attenuation, revocation, exhaustion and ring wraparound");
}
