#pragma once

#include <initializer_list>
#include <string>
#include <string_view>

// Small game-side helpers shared by the features
namespace keepsakes::util
{
    // A form as the suite names it: "Skyrim.esm|0x13BAB" (plugin, its local ID); "player" for the player; "" for none.
    // A form the game created at runtime (FF...) has no plugin: "|0xFF000801".
    std::string FormKey(const RE::TESForm* a_form);

    // the form a FormKey names, or nullptr ("Plugin|0xID" or "Plugin|00012345")
    RE::TESForm* FromKey(std::string_view a_key);

    // a catalogue key, in the shown language, with {0}, {1}... filled, as a corner notification. Game thread.
    void Notify(std::string_view a_key, std::initializer_list<std::string_view> a_args = {});

    // the language Keepsakes shows its words in now
    std::string Language();

    // days passed in the game now
    double Now();

    // The gold an actor carries, its gold entries summed from the inventory. Never Actor::GetGoldAmount: this CommonLib's
    // BGSDefaultObjectManager::GetObject(DefaultObjectID) indexes from the pointer held in objects[0] (the werewolf spell)
    // instead of from the array, so the "gold form" it hands back is 0x160000, read out of that spell's own fields, and
    // the game crashes on every call (DKS-28; DovahStable and DovahHub met it first). Game thread.
    std::int32_t Gold(RE::Actor* a_actor);
}
