#include "core/CoSave.h"

#include <algorithm>
#include <cstring>

namespace keepsakes::cosave
{
    void Writer::F32(float a_v)
    {
        std::uint32_t bits;
        std::memcpy(&bits, &a_v, 4);
        U32(bits);
    }

    void Writer::F64(double a_v)
    {
        std::uint64_t bits;
        std::memcpy(&bits, &a_v, 8);
        U32(static_cast<std::uint32_t>(bits));
        U32(static_cast<std::uint32_t>(bits >> 32));
    }

    void Writer::Str(std::string_view a_v)
    {
        std::size_t n = std::min<std::size_t>(a_v.size(), 0xFFFF);
        while (n < a_v.size() && n > 0 && (static_cast<unsigned char>(a_v[n]) & 0xC0) == 0x80) --n;  // a whole character
        U32(static_cast<std::uint32_t>(n));
        _bytes.insert(_bytes.end(), a_v.begin(), a_v.begin() + static_cast<std::ptrdiff_t>(n));
    }

    bool Reader::U8(std::uint8_t& a_v)
    {
        if (_failed || _at + 1 > _bytes.size()) return !(_failed = true);
        a_v = _bytes[_at++];
        return true;
    }

    bool Reader::U32(std::uint32_t& a_v)
    {
        if (_failed || _at + 4 > _bytes.size()) return !(_failed = true);
        a_v = 0;
        for (int i = 0; i < 4; ++i) a_v |= static_cast<std::uint32_t>(_bytes[_at++]) << (8 * i);
        return true;
    }

    bool Reader::F32(float& a_v)
    {
        std::uint32_t bits;
        if (!U32(bits)) return false;
        std::memcpy(&a_v, &bits, 4);
        return true;
    }

    bool Reader::F64(double& a_v)
    {
        std::uint32_t lo, hi;
        if (!U32(lo) || !U32(hi)) return false;
        const std::uint64_t bits = lo | (static_cast<std::uint64_t>(hi) << 32);
        std::memcpy(&a_v, &bits, 8);
        return true;
    }

    bool Reader::Str(std::string& a_v)
    {
        std::uint32_t n;
        if (!U32(n)) return false;
        if (n > 0xFFFF || _at + n > _bytes.size()) return !(_failed = true);
        a_v.assign(reinterpret_cast<const char*>(_bytes.data() + _at), n);
        _at += n;
        return true;
    }

    std::uint32_t PlacedTable::Add(Placed a_item)
    {
        a_item.id = nextId++;
        items.push_back(std::move(a_item));
        return items.back().id;
    }

    const Placed* PlacedTable::Find(std::uint32_t a_id) const
    {
        const auto it = std::ranges::find(items, a_id, &Placed::id);
        return it == items.end() ? nullptr : &*it;
    }

    const Placed* PlacedTable::FindRef(std::uint32_t a_ref) const
    {
        const auto it = std::ranges::find(items, a_ref, &Placed::ref);
        return it == items.end() || a_ref == 0 ? nullptr : &*it;
    }

    std::vector<const Placed*> PlacedTable::OwnedBy(std::uint32_t a_owner) const
    {
        std::vector<const Placed*> out;
        for (const auto& item : items)
            if (item.owner == a_owner) out.push_back(&item);
        return out;
    }

    bool PlacedTable::Remove(std::uint32_t a_id)
    {
        const auto before = items.size();
        std::erase_if(items, [&](const Placed& a_item) { return a_item.id == a_id; });
        return items.size() != before;
    }

    std::vector<std::uint8_t> PlacedTable::Write() const
    {
        Writer w;
        w.U32(nextId);
        w.U32(static_cast<std::uint32_t>(items.size()));
        for (const auto& item : items) {
            w.U32(item.id);
            w.U8(static_cast<std::uint8_t>(item.kind));
            w.U32(item.ref);
            w.U32(item.owner);
            w.Str(item.cell);
            w.F32(item.x);
            w.F32(item.y);
            w.F32(item.z);
            w.F32(item.heading);
        }
        return w.Bytes();
    }

    std::optional<PlacedTable> PlacedTable::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return std::nullopt;
        Reader        r(a_bytes);
        PlacedTable   t;
        std::uint32_t count = 0;
        if (!r.U32(t.nextId) || !r.U32(count) || count > 100000) return std::nullopt;
        for (std::uint32_t i = 0; i < count; ++i) {
            Placed       p;
            std::uint8_t kind = 0;
            if (!r.U32(p.id) || !r.U8(kind) || !r.U32(p.ref) || !r.U32(p.owner) || !r.Str(p.cell) || !r.F32(p.x) || !r.F32(p.y) || !r.F32(p.z) ||
                !r.F32(p.heading))
                return std::nullopt;
            p.kind = static_cast<Kind>(kind);
            t.nextId = std::max(t.nextId, p.id + 1);
            t.items.push_back(std::move(p));
        }
        return t;
    }

    std::vector<std::uint8_t> PreviewRecord::Write(std::uint32_t a_ref)
    {
        Writer w;
        w.U32(a_ref);
        return w.Bytes();
    }

    std::optional<std::uint32_t> PreviewRecord::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return std::nullopt;
        Reader        r(a_bytes);
        std::uint32_t ref = 0;
        if (!r.U32(ref)) return std::nullopt;
        return ref;
    }

    bool IsStrayPreview(const PlacedTable& a_placed, std::uint32_t a_ref, bool a_previewForm, bool a_placing)
    {
        return a_ref != 0 && IsMadeRef(a_ref) && a_previewForm && !a_placing && !a_placed.FindRef(a_ref);
    }
}
