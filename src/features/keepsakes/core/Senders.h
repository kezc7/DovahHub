#pragma once

#include <string_view>

// Who may write a letter, and whose death brings one (DKS-19). Only people write: never the dead, creatures, animals,
// Dwemer automatons, daedra, ghosts, the undead, summons or reanimated thralls. A vampire who is a person (Serana,
// Babette, a vampire spouse) writes like anyone else (DKS-48): the game marks them undead too. A follower's family writes only for a real
// follower: a summon, a thrall or a pet dying sends none. Pure: the plugin reads the facts from the game.
namespace keepsakes::mail
{
    // what the game says about someone, read by the plugin (src/plugin/Letters.cpp, BeingOf)
    struct Being
    {
        bool found = false;       // a reference exists
        bool person = false;      // ActorTypeNPC
        bool creature = false;    // ActorTypeCreature or ActorTypeAnimal
        bool automaton = false;   // ActorTypeDwarven
        bool daedra = false;      // ActorTypeDaedra
        bool undead = false;      // ActorTypeUndead
        bool ghost = false;       // ActorTypeGhost
        bool vampire = false;     // the Vampire keyword (DKS-48)
        bool dead = false;
        bool reanimated = false;  // the reanimate life state, or a reanimate effect on them
        bool commanded = false;   // a commanded actor: a thrall or a summon
        bool summoned = false;
        bool disabled = false;
        bool deleted = false;
    };

    // why they can't write (or send a letter waiting in the queue); "" when they can
    std::string_view CannotWrite(const Being& a_being);

    // why their death sends no letter to their family; "" when it does
    std::string_view NotMourned(const Being& a_dead);
}
