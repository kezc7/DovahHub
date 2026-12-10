#include "pch.h"

#include "HeraldParts.h"

#include "GameThread.h"

namespace dovah::Herald::detail
{
    // ---- DHR-49: the family, from DovahHub's Family tab (DESIGN.md §10) ----------------------------------------------
    // DovahHub reads marriage, Hearthfire adoption and the rest; Heraldry asks it (GetFamilyJson, DovahHub 0.98.3) and
    // never reads the game's marriage itself. Read on load, when DovahHub says the family changed (kMsgFamilyChanged),
    // and when the page asks for it. The spouse and the arms to impale are kept for the API, which never calls the game.
    std::mutex             g_marriedLock;
    std::optional<Married> g_married;
    std::vector<std::pair<std::string, int>> g_children;  // DHR-21: each child's key and birth order, for the API
    std::vector<Married>                     g_spouses;   // DHR-21: every spouse in the family and their arms, for the API
    Family                 g_family;
    bool                   g_familyTest = false;

    std::optional<PartyMember> Spouse()
    {
        std::optional<PartyMember> out;
        if (const auto* s = g_family.Spouse()) out = PartyMember{ s->key, s->name.empty() ? s->key : s->name };
        // kept for the API: the spouse's own arms, or generated from who they are
        std::optional<Married> married;
        if (out) married = Married{ out->key, out->name, MemberArms(Context(), out->key) };
        std::vector<std::pair<std::string, int>> children;
        for (const auto& c : g_family.children) children.emplace_back(c.key, c.order);
        std::vector<Married> spouses;
        for (const auto& s : g_family.spouses)
            if (!s.key.empty()) spouses.push_back(Married{ s.key, s.name, MemberArms(Context(), s.key) });
        std::lock_guard lock(g_marriedLock);
        g_married = std::move(married);
        g_children = std::move(children);
        g_spouses = std::move(spouses);
        return out;
    }

    void ReadFamily()
    {
        GameThread::Note("reading the family");
        if (g_familyTest) return;  // the self-test's stand-in family, until it puts the real one back
        Family family;
        if (DOVAHHUB_API::HasFamily(g_hub)) {
            const char* json = g_hub->GetFamilyJson();
            if (auto read = ParseFamily(json ? json : "")) family = std::move(*read);
            else logger::info("family: DovahHub's family not read ({})", json ? std::string(std::string_view(json).substr(0, 80)) : std::string("nothing"));
        } else {
            static bool said = false;
            if (!said) logger::info("family: DovahHub 0.98.3 or later lists the spouse and children; until then there are none");
            said = true;
        }
        const bool changed = !(family == g_family);
        if (changed)
            logger::info("family: {} spouse{}, {} child{}{}", family.spouses.size(), family.spouses.size() == 1 ? "" : "s", family.children.size(),
                         family.children.size() == 1 ? "" : "ren", family.Spouse() ? ", arms impaled with " + family.Spouse()->name : std::string());
        // DHR-23: everyone who joined or left the family, or moved in it, may bear other arms now: each is announced
        // (kMsgArmsChanged), so DovahHub's Family page draws a child just added without being opened again
        std::vector<std::string> members;
        if (changed)
            for (const auto* list : { &g_family.spouses, &g_family.children, &family.spouses, &family.children })
                for (const auto& m : *list)
                    if (!m.key.empty() && std::ranges::find(members, m.key) == members.end()) members.push_back(m.key);
        g_family = std::move(family);
        Spouse();
        for (const auto& key : members) Context().changed(key);
    }

    namespace
    {
        void OnHubMessage(SKSE::MessagingInterface::Message* a_message)
        {
            if (a_message && a_message->type == DOVAHHUB_API::kMsgFamilyChanged) GameThread::Defer("reading the family", [] { ReadFamily(); });
        }
    }

    void InstallFamily()
    {
        if (auto* messaging = SKSE::GetMessagingInterface()) messaging->RegisterListener("DovahHub", OnHubMessage);
    }
}
