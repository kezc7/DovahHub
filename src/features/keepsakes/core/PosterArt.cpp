#include "core/PosterArt.h"

#include <algorithm>

#include "core/CoSave.h"

namespace keepsakes::poster
{
    texture::Image Art::Face() const
    {
        texture::Image face(kFace, kFace);
        for (std::size_t i = 0; i < face.Pixels(); ++i) {
            const std::uint8_t a = i < ink.size() ? ink[i] : 0;
            auto*              p = face.rgba.data() + i * 4;
            p[0] = p[1] = p[2] = static_cast<std::uint8_t>(255 - a);
            p[3] = a;
        }
        return face;
    }

    void Art::SetFace(const texture::Image& a_face)
    {
        ink.assign(static_cast<std::size_t>(kFace) * kFace, 0);
        if (a_face.width != kFace || a_face.height != kFace) return;
        for (std::size_t i = 0; i < ink.size(); ++i) ink[i] = a_face.rgba[i * 4 + 3];
    }

    Art* ArtTable::Find(std::string_view a_hold)
    {
        const auto it = std::ranges::find(_arts, a_hold, &Art::hold);
        return it == _arts.end() ? nullptr : &*it;
    }

    const Art* ArtTable::Find(std::string_view a_hold) const
    {
        const auto it = std::ranges::find(_arts, a_hold, &Art::hold);
        return it == _arts.end() ? nullptr : &*it;
    }

    Art& ArtTable::Put(Art a_art)
    {
        if (auto* existing = Find(a_art.hold)) {
            *existing = std::move(a_art);
            return *existing;
        }
        _arts.push_back(std::move(a_art));
        return _arts.back();
    }

    bool ArtTable::Remove(std::string_view a_hold)
    {
        const auto before = _arts.size();
        std::erase_if(_arts, [&](const Art& a) { return a.hold == a_hold; });
        return _arts.size() != before;
    }

    std::vector<std::uint8_t> ArtTable::Write() const
    {
        cosave::Writer w;
        w.U32(static_cast<std::uint32_t>(_arts.size()));
        for (const auto& a : _arts) {
            w.Str(a.hold);
            w.U8(static_cast<std::uint8_t>(a.spec.tier));
            w.U32(static_cast<std::uint32_t>(a.spec.reward));
            w.Str(a.spec.language);
            w.Str(a.spec.description);
            w.Str(a.spec.epithet);
            w.U32(a.spec.seed);
            w.U8(a.spec.female ? 1 : 0);
            w.U8(a.portrait ? 1 : 0);
            w.F64(a.days);
            w.U32(static_cast<std::uint32_t>(a.ink.size()));
            for (const auto b : a.ink) w.U8(b);
        }
        return w.Bytes();
    }

    bool ArtTable::Read(const std::vector<std::uint8_t>& a_bytes, std::uint32_t a_version)
    {
        if (a_version == 0 || a_version > kVersion) return false;
        cosave::Reader   r(a_bytes);
        std::uint32_t    count = 0;
        std::vector<Art> arts;
        if (!r.U32(count) || count > 100) return false;
        for (std::uint32_t i = 0; i < count; ++i) {
            Art           a;
            std::uint8_t  tier, female, portrait;
            std::uint32_t reward, size;
            if (!r.Str(a.hold) || !r.U8(tier) || !r.U32(reward) || !r.Str(a.spec.language) || !r.Str(a.spec.description) || !r.Str(a.spec.epithet) ||
                !r.U32(a.spec.seed) || !r.U8(female) || !r.U8(portrait) || !r.F64(a.days) || !r.U32(size))
                return false;
            if (size != static_cast<std::uint32_t>(kFace) * kFace) return false;
            a.ink.resize(size);
            for (auto& b : a.ink)
                if (!r.U8(b)) return false;
            a.spec.tier = tier <= 3 ? static_cast<bounty::Tier>(tier) : bounty::Tier::Wanted;
            a.spec.reward = static_cast<std::int32_t>(reward);
            a.spec.female = female != 0;
            a.portrait = portrait != 0;
            arts.push_back(std::move(a));
        }
        _arts = std::move(arts);
        return true;
    }
}
