#include "cap/space.hpp"
#include <aether/ring.hpp>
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
    puts("PASS generation, attenuation, revocation, exhaustion and ring wraparound");
}
