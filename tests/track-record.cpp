// DHUB-169: Track's co-save record is read value by value, and a value counts only when it was read whole.
#include <cstdlib>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <vector>

// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::fprintf(stderr, "FAILED line %d: %s\n", __LINE__, #x); std::exit(1); } } while (0)
#include "TrackRecord.h"

namespace
{
    // A record of these bytes, read the way SKSE's ReadRecordData reads: up to what's left, returning the count.
    struct Bytes
    {
        std::vector<unsigned char> data;
        std::size_t at = 0;
        std::uint32_t operator()(void* a_into, std::uint32_t a_bytes)
        {
            const auto n = static_cast<std::uint32_t>((std::min)(static_cast<std::size_t>(a_bytes), data.size() - at));
            std::memcpy(a_into, data.data() + at, n);
            at += n;
            return n;
        }
    };

    std::vector<unsigned char> Record(std::uint32_t a_tracked, std::uint32_t a_count, const std::vector<std::uint32_t>& a_ids)
    {
        std::vector<unsigned char> out;
        const auto put = [&out](std::uint32_t a_value) {
            for (int i = 0; i < 4; ++i) out.push_back(static_cast<unsigned char>(a_value >> (8 * i)));
        };
        put(a_tracked);
        put(a_count);
        for (const auto id : a_ids) put(id);
        return out;
    }
}

int main()
{
    using DovahHub::TrackRecord::Decode;

    Bytes whole{ Record(0x1234, 3, { 1, 2, 3 }) };
    auto raw = Decode(whole);
    CHECK(raw && raw->tracked == 0x1234 && raw->hidden == (std::vector<std::uint32_t>{ 1, 2, 3 }));

    // Cut inside the tracked id (1 to 3 bytes): nothing, not a part-read id.
    for (std::size_t keep = 0; keep < 4; ++keep) {
        auto bytes = Record(0xAABBCCDD, 0, {});
        bytes.resize(keep);
        Bytes cut{ bytes };
        CHECK(!Decode(cut));
    }
    // Cut inside the count: nothing.
    {
        auto bytes = Record(7, 2, { 5, 6 });
        bytes.resize(6);
        Bytes cut{ bytes };
        CHECK(!Decode(cut));
    }
    // Cut inside the hidden list: the ids read whole, not a part-read last one.
    {
        auto bytes = Record(7, 3, { 5, 6, 0x11223344 });
        bytes.resize(bytes.size() - 2);
        Bytes cut{ bytes };
        raw = Decode(cut);
        CHECK(raw && raw->tracked == 7 && raw->hidden == (std::vector<std::uint32_t>{ 5, 6 }));
    }
    // A count beyond the cap: nothing.
    {
        Bytes huge{ Record(7, DovahHub::TrackRecord::kMaxHidden + 1, {}) };
        CHECK(!Decode(huge));
    }
    // Nothing tracked and nothing hidden is a valid record.
    {
        Bytes empty{ Record(0, 0, {}) };
        raw = Decode(empty);
        CHECK(raw && raw->tracked == 0 && raw->hidden.empty());
    }

    std::puts("PASS track record: values count only when read whole; a cut-short record gives nothing or the ids read whole");
    return 0;
}
