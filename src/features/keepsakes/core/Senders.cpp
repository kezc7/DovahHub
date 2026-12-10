#include "core/Senders.h"

namespace keepsakes::mail
{
    namespace
    {
        // not one of the people: the first reason that holds
        std::string_view NotAPerson(const Being& a_being)
        {
            if (a_being.automaton) return "a Dwemer automaton";
            if (a_being.daedra) return "a daedra";
            if (a_being.ghost) return "a ghost";
            // DKS-48: a vampire's race carries ActorTypeUndead; a vampire who is a person still writes
            if (a_being.undead && !(a_being.vampire && a_being.person)) return "undead";
            if (a_being.creature) return "a creature";
            if (!a_being.person) return "not a person";
            return {};
        }
    }

    std::string_view CannotWrite(const Being& a_being)
    {
        if (!a_being.found) return "not in the game";
        if (a_being.deleted) return "deleted";
        if (a_being.disabled) return "disabled";
        // a reanimated corpse walks, but it isn't alive
        if (a_being.reanimated) return "reanimated, not alive";
        if (a_being.dead) return "dead";
        if (a_being.summoned) return "a summon";
        if (a_being.commanded) return "a thrall";
        return NotAPerson(a_being);
    }

    std::string_view NotMourned(const Being& a_dead)
    {
        if (a_dead.reanimated) return "a reanimated corpse (mourned when they first died)";
        if (a_dead.summoned) return "a summon";
        if (a_dead.commanded) return "a thrall";
        return NotAPerson(a_dead);
    }
}
