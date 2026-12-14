#ifndef DOVAHHUB_LOADOUT_TEST
#include "pch.h"
#endif
#include "JsonRead.h"
#include "LoadoutState.h"
#include "UiText.h"
#include <algorithm>
#include <cctype>
#include <cmath>
#include <set>

namespace DovahHub::Loadouts
{
    using Json = nlohmann::json;

    namespace
    {
        bool SameName(std::string_view a_left, std::string_view a_right)
        {
            return a_left.size() == a_right.size() && std::equal(a_left.begin(), a_left.end(), a_right.begin(), [](char x, char y) {
                return std::tolower(static_cast<unsigned char>(x)) == std::tolower(static_cast<unsigned char>(y));
            });
        }

        std::string Trimmed(std::string a_text)
        {
            const auto first = a_text.find_first_not_of(" \t");
            if (first == std::string::npos) return {};
            a_text.erase(0, first);
            a_text.erase(a_text.find_last_not_of(" \t") + 1);
            return a_text;
        }

        std::uint32_t Number(const Json& a_json, const char* a_key)
        {
            const auto& n = a_json.at(a_key);
            if (!n.is_number_unsigned() || n.get<std::uint64_t>() > UINT32_MAX) throw std::runtime_error("invalid number");
            return n.get<std::uint32_t>();
        }

        bool KindFits(PartKind a_kind, Slot a_slot)
        {
            switch (a_kind) {
            case PartKind::Keep:
                return true;
            case PartKind::Empty:
                return a_slot == Slot::Right || a_slot == Slot::Left;
            case PartKind::Item:
                return a_slot != Slot::Voice;
            case PartKind::Spell:
                return a_slot != Slot::Ammo;  // a power goes in the voice slot
            case PartKind::Shout:
                return a_slot == Slot::Voice;
            case PartKind::BestAmmo:
                return a_slot == Slot::Ammo;
            }
            return false;
        }

        Json KeyJson(const Key& a_key)
        {
            return { { "code", a_key.code }, { "shift", a_key.shift }, { "ctrl", a_key.ctrl }, { "alt", a_key.alt }, { "name", a_key.name } };
        }

        Key KeyFromJson(const Json& a_json)
        {
            Key key;
            if (!a_json.is_object()) return key;
            key.code = Number(a_json, "code");
            if (key.code > 0xFFFF) throw std::runtime_error("invalid key");
            key.shift = DovahHub::JsonRead::Value(a_json, "shift", false);
            key.ctrl = DovahHub::JsonRead::Value(a_json, "ctrl", false);
            key.alt = DovahHub::JsonRead::Value(a_json, "alt", false);
            key.name = DovahHub::JsonRead::Value(a_json, "name", std::string());
            DovahHub::Utf8::CutTo(key.name, 40);
            if (!key.code) key = {};
            return key;
        }

        bool SameKey(const Key& a_left, const Key& a_right)
        {
            return a_left.code && a_left.code == a_right.code && a_left.shift == a_right.shift && a_left.ctrl == a_right.ctrl && a_left.alt == a_right.alt;
        }

        const char* SlotName(Slot a_slot)
        {
            switch (a_slot) {
            case Slot::Right: return "right";
            case Slot::Left: return "left";
            case Slot::Ammo: return "ammo";
            case Slot::Voice: return "voice";
            }
            return "";
        }
    }

    Json PartJson(const Part& a_part)
    {
        Json out = { { "kind", static_cast<int>(a_part.kind) } };
        if (a_part.kind == PartKind::Item || a_part.kind == PartKind::Spell || a_part.kind == PartKind::Shout) {
            out["item"] = PlayerOutfits::PieceJson(a_part.item);
            out["twoHanded"] = a_part.twoHanded;
            out["bound"] = a_part.bound;
            out["mountedOk"] = a_part.mountedOk;
        }
        return out;
    }

    std::optional<Part> PartFromJson(const Json& a_json, Slot a_slot)
    {
        try {
            if (!a_json.is_object()) return std::nullopt;
            const auto kind = a_json.at("kind").get<int>();
            if (kind < 0 || kind > static_cast<int>(PartKind::BestAmmo)) return std::nullopt;
            Part part;
            part.kind = static_cast<PartKind>(kind);
            if (!KindFits(part.kind, a_slot)) return std::nullopt;
            if (part.kind == PartKind::Item || part.kind == PartKind::Spell || part.kind == PartKind::Shout) {
                const auto& item = a_json.at("item");
                part.item.form = Number(item, "form");
                part.item.enchantment = item.contains("enchantment") ? Number(item, "enchantment") : 0;
                part.item.uniqueOwner = item.contains("uniqueOwner") ? Number(item, "uniqueOwner") : 0;
                const auto unique = item.contains("unique") ? Number(item, "unique") : 0;
                if (unique > 0xFFFF) return std::nullopt;
                part.item.unique = static_cast<std::uint16_t>(unique);
                part.item.health = DovahHub::JsonRead::Value(item, "health", 1.0f);
                if (!std::isfinite(part.item.health) || part.item.health <= 0 || part.item.health > 100) return std::nullopt;
                part.item.name = DovahHub::JsonRead::Value(item, "name", std::string());
                DovahHub::Utf8::CutTo(part.item.name, 512);
                part.item.unresolved = DovahHub::JsonRead::Value(item, "unresolved", false);
                if (!part.item.form && !part.item.unresolved) return std::nullopt;
                part.twoHanded = DovahHub::JsonRead::Value(a_json, "twoHanded", false) && a_slot == Slot::Right && part.kind != PartKind::Shout;
                part.bound = DovahHub::JsonRead::Value(a_json, "bound", false) && part.kind == PartKind::Spell;
                part.mountedOk = DovahHub::JsonRead::Value(a_json, "mountedOk", true);
            }
            return part;
        } catch (const std::exception&) {
            return std::nullopt;
        }
    }

    const Loadout* Find(const State& a_state, std::uint32_t a_id)
    {
        const auto it = std::find_if(a_state.loadouts.begin(), a_state.loadouts.end(), [&](const Loadout& l) { return l.id == a_id; });
        return a_id && it != a_state.loadouts.end() ? &*it : nullptr;
    }

    std::uint32_t IdByName(const State& a_state, std::string_view a_name)
    {
        for (const auto& loadout : a_state.loadouts) {
            if (SameName(loadout.name, a_name)) return loadout.id;
        }
        return 0;
    }

    std::string Put(State& a_state, Loadout a_loadout, std::uint32_t* a_outId)
    {
        if (a_outId) *a_outId = 0;
        a_loadout.name = Trimmed(std::move(a_loadout.name));
        if (a_loadout.name.empty()) return "Name the loadout.";
        DovahHub::Utf8::CutTo(a_loadout.name, kMaxName);  // DHUB-245: on a whole character
        for (std::size_t i = 0; i < kSlots; ++i) {
            if (!KindFits(a_loadout.parts[i].kind, static_cast<Slot>(i))) return "That part doesn't fit there.";
        }
        // A bow or two-handed weapon holds both hands: clear any leftover left-hand part from an earlier edit.
        if ((a_loadout.parts[0].kind == PartKind::Item || a_loadout.parts[0].kind == PartKind::Spell) && a_loadout.parts[0].twoHanded) {
            a_loadout.parts[1] = {};
        }
        if (std::all_of(a_loadout.parts.begin(), a_loadout.parts.end(), [](const Part& p) { return p.kind == PartKind::Keep; }) && !a_loadout.outfit) {
            return "A loadout needs at least one part.";
        }
        if (a_loadout.id && !Find(a_state, a_loadout.id)) return "That loadout no longer exists.";
        // DHUB-251: every refusal comes before anything changes (a new loadout refused at the limit kept its key's old owner bound)
        if (!a_loadout.id && a_state.loadouts.size() >= kMaxLoadouts) return "That's as many loadouts as a character can keep.";
        const auto clash = IdByName(a_state, a_loadout.name);
        if (clash && clash != a_loadout.id) return "Another loadout has that name.";
        // A key belongs to one loadout; the newest choice wins, and the cycle key is never a loadout's key.
        if (a_loadout.key.code && SameKey(a_loadout.key, a_state.cycleKey)) return "That key is the Next loadout key.";
        for (auto& other : a_state.loadouts) {
            if (other.id != a_loadout.id && SameKey(other.key, a_loadout.key)) other.key = {};
        }
        if (a_loadout.id) {
            const auto it = std::find_if(a_state.loadouts.begin(), a_state.loadouts.end(), [&](const Loadout& l) { return l.id == a_loadout.id; });
            *it = std::move(a_loadout);
            if (a_outId) *a_outId = it->id;
            return {};
        }
        a_loadout.id = a_state.nextId++;
        if (a_outId) *a_outId = a_loadout.id;
        a_state.loadouts.push_back(std::move(a_loadout));
        return {};
    }

    bool Remove(State& a_state, std::uint32_t a_id)
    {
        const auto before = a_state.loadouts.size();
        std::erase_if(a_state.loadouts, [&](const Loadout& l) { return l.id == a_id; });
        if (a_state.last == a_id) a_state.last = 0;
        return a_state.loadouts.size() != before;
    }

    std::uint32_t Next(const State& a_state, std::uint32_t a_current)
    {
        if (a_state.loadouts.empty()) return 0;
        const auto it = std::find_if(a_state.loadouts.begin(), a_state.loadouts.end(), [&](const Loadout& l) { return l.id == a_current; });
        if (it == a_state.loadouts.end() || std::next(it) == a_state.loadouts.end()) return a_state.loadouts.front().id;
        return std::next(it)->id;
    }

    std::uint32_t ForKey(const State& a_state, std::uint32_t a_code, bool a_shift, bool a_ctrl, bool a_alt)
    {
        const Key pressed{ a_code, a_shift, a_ctrl, a_alt, {} };
        if (SameKey(a_state.cycleKey, pressed)) return UINT32_MAX;
        for (const auto& loadout : a_state.loadouts) {
            if (SameKey(loadout.key, pressed)) return loadout.id;
        }
        return 0;
    }

    Loadout FromHeld(const std::array<Held, kSlots>& a_held, std::string a_name)
    {
        Loadout loadout;
        loadout.name = std::move(a_name);
        for (std::size_t i = 0; i < kSlots; ++i) {
            const auto slot = static_cast<Slot>(i);
            const auto& held = a_held[i];
            auto& part = loadout.parts[i];
            if (held.kind == PartKind::Empty) {
                // An empty hand is part of the set; an empty ammo or voice slot is left as it is.
                part.kind = slot == Slot::Right || slot == Slot::Left ? PartKind::Empty : PartKind::Keep;
                continue;
            }
            if (!KindFits(held.kind, slot)) continue;
            part.kind = held.kind;
            part.item = held.item;
            part.twoHanded = held.twoHanded && slot == Slot::Right;
            part.bound = held.bound;
            part.mountedOk = held.mountedOk;
        }
        // A bow or two-handed weapon holds both hands: the left hand is its, not a part of its own.
        if (loadout.parts[0].twoHanded) loadout.parts[1] = {};
        return loadout;
    }

    Plan MakePlan(const Loadout& a_loadout, const Availability& a_availability, const Situation& a_situation, bool a_outfitPresent)
    {
        Plan plan;
        if (a_situation.loading) {
            plan.busy = "Wait for the game to finish loading.";
            return plan;
        }
        if (a_situation.killMove) {
            plan.busy = "Not during a kill move.";
            return plan;
        }
        if (a_situation.staggered) {
            plan.busy = "Not while you're staggered.";
            return plan;
        }
        if (a_situation.attacking) {
            plan.busy = "Not in the middle of a swing or a cast.";
            return plan;
        }
        const bool twoHanded = (a_loadout.parts[0].kind == PartKind::Item || a_loadout.parts[0].kind == PartKind::Spell) && a_loadout.parts[0].twoHanded;
        if (a_situation.mounted) {
            for (std::size_t i = 0; i < 2; ++i) {
                const auto& part = a_loadout.parts[i];
                if (i == 1 && twoHanded) continue;
                if (part.kind == PartKind::Spell || (part.kind == PartKind::Item && !part.mountedOk)) {
                    plan.busy = DovahHub::Ui("Not on horseback: {0} can't be used mounted.", part.item.name);
                    return plan;
                }
            }
        }
        if (a_loadout.outfit && a_outfitPresent) plan.steps.push_back({ StepKind::Outfit, Slot::Right, {} });
        for (std::size_t i = 0; i < kSlots; ++i) {
            const auto slot = static_cast<Slot>(i);
            const auto& part = a_loadout.parts[i];
            if (part.kind == PartKind::Keep || (slot == Slot::Left && twoHanded)) continue;
            if ((part.kind == PartKind::Item || part.kind == PartKind::Spell || part.kind == PartKind::Shout) &&
                (part.item.unresolved || !a_availability.present[i])) {
                plan.skipped.push_back(part.item.name.empty() ? SlotName(slot) : part.item.name);
                continue;
            }
            StepKind kind = StepKind::EquipItem;
            switch (part.kind) {
            case PartKind::Empty: kind = StepKind::EmptyHand; break;
            case PartKind::Spell: kind = StepKind::EquipSpell; break;
            case PartKind::Shout: kind = StepKind::EquipShout; break;
            case PartKind::BestAmmo: kind = StepKind::BestAmmo; break;
            default: break;
            }
            plan.steps.push_back({ kind, slot, part });
        }
        return plan;
    }

    int BestAmmo(const std::vector<AmmoChoice>& a_carried, bool a_crossbow)
    {
        int best = -1;
        for (std::size_t i = 0; i < a_carried.size(); ++i) {
            const auto& ammo = a_carried[i];
            if (ammo.count < 1 || ammo.bolt != a_crossbow || !std::isfinite(ammo.damage)) continue;
            if (best < 0) {
                best = static_cast<int>(i);
                continue;
            }
            const auto& current = a_carried[static_cast<std::size_t>(best)];
            if (ammo.damage > current.damage || (ammo.damage == current.damage && ammo.count > current.count)) best = static_cast<int>(i);
        }
        return best;
    }

    std::string Encode(const State& a_state)
    {
        Json out = { { "nextId", a_state.nextId }, { "last", a_state.last }, { "cycleKey", KeyJson(a_state.cycleKey) }, { "loadouts", Json::array() } };
        for (const auto& loadout : a_state.loadouts) {
            Json parts = Json::array();
            for (const auto& part : loadout.parts) parts.push_back(PartJson(part));
            out["loadouts"].push_back({ { "id", loadout.id }, { "name", loadout.name }, { "parts", std::move(parts) }, { "outfit", loadout.outfit },
                                        { "key", KeyJson(loadout.key) }, { "temporary", loadout.temporary } });
        }
        return out.dump(-1, ' ', false, Json::error_handler_t::replace);
    }

    bool Decode(std::string_view a_text, State& a_state)
    {
        try {
            const auto json = Json::parse(a_text);
            if (!json.is_object() || !json.at("loadouts").is_array() || json.at("loadouts").size() > kMaxLoadouts) return false;
            State loaded;
            loaded.nextId = Number(json, "nextId");
            loaded.last = json.contains("last") ? Number(json, "last") : 0;
            loaded.cycleKey = KeyFromJson(DovahHub::JsonRead::Value(json, "cycleKey", Json()));
            std::set<std::uint32_t> ids;
            for (const auto& row : json.at("loadouts")) {
                Loadout loadout;
                loadout.id = Number(row, "id");
                if (!loadout.id || loadout.id >= loaded.nextId || !ids.insert(loadout.id).second) return false;
                loadout.name = row.at("name").get<std::string>();
                // DHUB-245: a name an older build cut inside a character came back 81 bytes or so; it is cut again on a
                // whole character, not a reason to drop every loadout
                DovahHub::Utf8::CutTo(loadout.name, kMaxName);
                if (loadout.name.empty()) return false;
                const auto& parts = row.at("parts");
                if (!parts.is_array() || parts.size() != kSlots) return false;
                for (std::size_t i = 0; i < kSlots; ++i) {
                    const auto part = PartFromJson(parts[i], static_cast<Slot>(i));
                    if (!part) return false;
                    loadout.parts[i] = *part;
                }
                loadout.outfit = row.contains("outfit") ? Number(row, "outfit") : 0;
                loadout.key = KeyFromJson(DovahHub::JsonRead::Value(row, "key", Json()));
                loadout.temporary = DovahHub::JsonRead::Value(row, "temporary", false);
                loaded.loadouts.push_back(std::move(loadout));
            }
            if (loaded.last && !Find(loaded, loaded.last)) loaded.last = 0;
            a_state = std::move(loaded);
            return true;
        } catch (const std::exception&) {
            return false;
        }
    }
}
