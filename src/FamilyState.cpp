#ifndef DOVAHHUB_FAMILY_TEST
#include "pch.h"
#endif
#include "JsonRead.h"
#include "FamilyState.h"
#include <algorithm>
#include <limits>
#include <unordered_set>

namespace DovahHub::Family
{
    using Json = nlohmann::json;
    namespace
    {
        void Normalise(Member& member)
        {
            // Spouses have no child parentage or household-adoption fields.
            if (member.role == "spouse") {
                member.parentage = "unspecified";
                member.adopted = false;
            }
            // Adopted parentage means adopted into the household too (not the other way round).
            if (member.parentage == "adopted") member.adopted = true;
        }
        bool IsReloaded(const Member& member)
        {
            return member.source == "Fertility Mode Reloaded" || member.sourceKey.starts_with("fmr-child:");
        }
        int ParentageAuthority(const Member& member)
        {
            if (member.parentage == "unspecified") return 0;
            if (member.edited || member.source == "Manual") return 3;
            if (IsReloaded(member)) return 0;
            // A mod that names the parentage beats what the vanilla quests suggest.
            if (member.source == "Hearthfire" || member.source == "Marriage quest") return 1;
            return 2;
        }
    }
    bool ReadReloadedStage(int value, Member& member)
    {
        if (value<0 || value>3) return false;
        member.stage=value==1 ? "training" : value==2 ? "adult" : "child";
        // Fertility Mode Reloaded's value is a life stage only; it says nothing about parentage.
        return true;
    }
    Json ToJson(const Member& m)
    {
        return { {"id",m.id}, {"actor",m.actor}, {"otherParent",m.otherParent}, {"name",m.name}, {"role",m.role},
            {"parentage",m.parentage}, {"stage",m.stage}, {"adopted",m.adopted}, {"hidden",m.hidden},
            {"edited",m.edited}, {"source",m.source}, {"sourceKey",m.sourceKey} };
    }
    std::string Validate(const Member& m)
    {
        if (m.name.empty() || m.name.size() > 160 || m.name.find_first_of("\t\r\n") != std::string::npos ||
            std::ranges::any_of(m.name, [](unsigned char c) { return c < 32 || c == 127; }) ||
            m.name.find_first_not_of(' ') == std::string::npos) return "Give the family member a name (up to 160 UTF-8 bytes).";
        if (m.role != "spouse" && m.role != "child") return "Choose Spouse or Child.";
        if (m.parentage != "biological" && m.parentage != "adopted" && m.parentage != "unspecified") return "Choose a valid parentage.";
        if (m.role == "spouse" && (m.parentage != "unspecified" || m.adopted)) return "Spouses cannot carry child relationship classifications.";
        if (m.parentage == "adopted" && !m.adopted) return "Adoptive parentage must also be marked as household adoption.";
        if (m.stage != "baby" && m.stage != "child" && m.stage != "training" && m.stage != "adult" && m.stage != "unspecified") return "Choose a valid life stage.";
        if (m.actor && m.actor == m.otherParent) return "A child cannot be their own other parent.";
        if (m.role == "spouse" && m.otherParent) return "Other parent is only used for children.";
        if (m.source.size() > 80 || m.sourceKey.size() > 256) return "Family source information is too long.";
        return {};
    }
    bool FromJson(const Json& data, Member& member)
    {
        try {
            if (!data.is_object()) return false;
            Member m;
            const auto number = [&](const char* key) -> std::uint32_t {
                const auto it = data.find(key);
                if (it == data.end()) return 0;
                if (!it->is_number_integer() || it->get<std::int64_t>() < 0 || it->get<std::uint64_t>() > UINT32_MAX) throw std::invalid_argument("id");
                return it->get<std::uint32_t>();
            };
            m.id=number("id"); m.actor=number("actor"); m.otherParent=number("otherParent");
            m.name=DovahHub::JsonRead::Value(data, "name",""); m.role=DovahHub::JsonRead::Value(data, "role","child"); m.parentage=DovahHub::JsonRead::Value(data, "parentage","unspecified");
            m.stage=DovahHub::JsonRead::Value(data, "stage","unspecified"); m.adopted=DovahHub::JsonRead::Value(data, "adopted",false); m.hidden=DovahHub::JsonRead::Value(data, "hidden",false);
            m.edited=DovahHub::JsonRead::Value(data, "edited",false); m.source=DovahHub::JsonRead::Value(data, "source","Manual"); m.sourceKey=DovahHub::JsonRead::Value(data, "sourceKey","");
            Normalise(m);
            if (!Validate(m).empty()) return false;
            member=std::move(m); return true;
        } catch (const std::exception&) { return false; }
    }
    std::string Put(State& state, Member m)
    {
        Normalise(m);
        if (const auto error=Validate(m); !error.empty()) return error;
        auto existing=std::ranges::find(state.members,m.id,&Member::id);
        if (m.id && existing==state.members.end()) return "This family member no longer exists. Refresh the tree.";
        if (m.actor && !m.hidden && std::ranges::any_of(state.members,[&](const Member& other) {
            return !other.hidden && other.id!=m.id && other.actor==m.actor;
        })) return "That NPC is already on your family tree. Edit their existing card.";
        if (!m.id) {
            if (state.members.size()>=kMaxMembers || state.nextId==UINT32_MAX) return "The family record is full (512 entries, including removed imports).";
            m.id=state.nextId++; state.members.push_back(std::move(m));
        } else { *existing=std::move(m); }
        return {};
    }
    std::string Merge(State& state, Member member, std::uint32_t otherId)
    {
        const auto target=std::ranges::find(state.members,member.id,&Member::id);
        const auto other=std::ranges::find(state.members,otherId,&Member::id);
        if (!member.id || member.id==otherId || target==state.members.end() || other==state.members.end() || other->hidden ||
            !member.actor || other->actor!=member.actor || other->role!=member.role) return "Choose an existing record of the same family role to merge.";
        Normalise(member);
        State trial=state;
        auto& removed=*std::ranges::find(trial.members,otherId,&Member::id);
        Normalise(removed);
        if (member.parentage=="unspecified" && removed.parentage!="unspecified" && !member.edited) {
            member.parentage=removed.parentage;
        } else if (member.parentage!="unspecified" && removed.parentage!="unspecified" &&
                   member.parentage!=removed.parentage && !member.edited) {
            const auto mine=ParentageAuthority(member), theirs=ParentageAuthority(removed);
            if (theirs>mine) member.parentage=removed.parentage;
            else if (theirs==mine) return "These family records contain conflicting parentage. Choose the authoritative one before merging.";
        }
        // Keep either record's adoption unless the player edited it.
        if (!member.edited) member.adopted=member.adopted || removed.adopted;
        Normalise(member);
        removed.hidden=true; removed.edited=true;
        if (const auto error=Put(trial,std::move(member));!error.empty()) return error;
        state=std::move(trial); return {};
    }
    void Import(State& state, const Member& discovered)
    {
        Member incoming=discovered;
        Normalise(incoming);
        // Fertility Mode Reloaded only gives a life stage and an actor, never parentage.
        if (IsReloaded(incoming)) {
            incoming.parentage="unspecified";
            incoming.adopted=false;
        }
        if (!Validate(incoming).empty()) return;
        auto it=state.members.end();
        if (!incoming.sourceKey.empty()) it=std::ranges::find(state.members,incoming.sourceKey,&Member::sourceKey);
        if (it==state.members.end() && incoming.actor) it=std::ranges::find_if(state.members,[&](const Member& m) { return !m.hidden && m.actor==incoming.actor; });
        if (it==state.members.end() && incoming.actor) it=std::ranges::find(state.members,incoming.actor,&Member::actor);
        if (it!=state.members.end() && it->role!=incoming.role) return;
        if (it==state.members.end()) { incoming.id=0; (void)Put(state,std::move(incoming)); return; }
        // Corrections/removals are authoritative. An import can attach the
        // provider's exact actor reference as a child advances in life.
        if (it->edited || it->hidden) return;
        if (!it->actor && incoming.actor) {
            const auto other=std::ranges::find_if(state.members,[&](const Member& m) { return !m.hidden && m.id!=it->id && m.actor==incoming.actor; });
            if (other!=state.members.end()) {
                if (other->edited || other->role!=it->role) return;
                Member combined=*it; combined.actor=incoming.actor;
                const auto id=combined.id;
                if (!Merge(state,std::move(combined),other->id).empty()) return;
                it=std::ranges::find(state.members,id,&Member::id);
            } else it->actor=incoming.actor;
        }
        // A mod that names the parentage replaces less reliable mod data (never the player's edits).
        if (incoming.parentage!="unspecified") {
            const auto current=ParentageAuthority(*it), incomingAuthority=ParentageAuthority(incoming);
            if (it->parentage=="unspecified" || incomingAuthority>current ||
                (incomingAuthority==current && it->sourceKey==incoming.sourceKey)) {
                it->parentage=incoming.parentage;
                it->source=incoming.source; it->sourceKey=incoming.sourceKey;
            }
        }
        // Adopted into the household, which is separate from parentage.
        if (incoming.adopted) it->adopted=true;
        Normalise(*it);
        if (incoming.source=="Hearthfire") return;
        it->name=incoming.name; it->stage=incoming.stage;
    }
    nlohmann::json ApiJson(const State& state, const std::function<ApiActor(std::uint32_t)>& a_actor)
    {
        Json out={{"spouses",Json::array()},{"children",Json::array()}};
        // The registry lists children in the order they were born; DovahHub imports them in that order.
        std::vector<const Member*> ordered, rest;
        for (const auto& m:state.members) {
            if (m.hidden) continue;
            if (m.role=="spouse") {
                const auto who=m.actor ? a_actor(m.actor) : ApiActor{};
                out["spouses"].push_back({{"key",who.key},{"name",m.name},{"dead",who.dead},{"source",m.source}});
            } else {
                (IsReloaded(m) ? ordered : rest).push_back(&m);
            }
        }
        int birth=0;
        for (const auto* list:{&ordered,&rest}) {
            for (const auto* m:*list) {
                const auto who=m->actor ? a_actor(m->actor) : ApiActor{};
                const auto other=m->otherParent ? a_actor(m->otherParent) : ApiActor{};
                Json row={{"key",who.key},{"name",m->name},{"stage",m->stage},{"parentage",m->parentage},{"adopted",m->adopted},
                    {"otherParent",other.key},{"birthOrder",nullptr},{"dead",who.dead},{"source",m->source}};
                if (list==&ordered) row["birthOrder"]=++birth;
                out["children"].push_back(std::move(row));
            }
        }
        return out;
    }
    std::string ApiSignature(const State& state)
    {
        std::string out;
        for (const auto& m:state.members) {
            if (m.hidden) continue;
            out+=std::to_string(m.id)+'|'+std::to_string(m.actor)+'|'+std::to_string(m.otherParent)+'|'+m.role+'|'+m.name+'|'+m.stage+'|'+
                 m.parentage+'|'+(m.adopted ? "1" : "0")+'|'+m.source+'\n';
        }
        return out;
    }
    std::string Encode(const State& state)
    {
        Json data={{"nextId",state.nextId},{"members",Json::array()}};
        for (const auto& m:state.members) data["members"].push_back(ToJson(m));
        return data.dump(-1,' ',false,Json::error_handler_t::replace);
    }
    bool Decode(std::string_view text, State& state)
    {
        try {
            const auto data=Json::parse(text);
            if (!data.is_object() || !data.contains("members") || !data["members"].is_array() || data["members"].size()>kMaxMembers) return false;
            State loaded; std::unordered_set<std::uint32_t> ids, actors;
            for (const auto& entry:data["members"]) {
                Member m;
                if (!FromJson(entry,m) || !m.id || m.id==UINT32_MAX || !ids.insert(m.id).second) return false;
                // Older builds read Fertility Mode Reloaded's life stage as adopted or biological.
                // Put those rows back to unknown unless the player edited them.
                if (!m.edited && IsReloaded(m)) {
                    m.parentage="unspecified";
                    m.adopted=false;
                }
                Normalise(m);
                if (!m.hidden && m.actor && !actors.insert(m.actor).second) return false;
                loaded.nextId=(std::max)(loaded.nextId,m.id+1); loaded.members.push_back(std::move(m));
            }
            state=std::move(loaded); return true;
        } catch (const std::exception&) { return false; }
    }
}
