#include "Harness.h"

#include "core/Mail.h"
#include "core/Senders.h"

using namespace keepsakes::mail;

namespace
{
    Being Person()
    {
        Being b;
        b.found = true;
        b.person = true;
        return b;
    }
}

TEST("senders: a living person writes; the dead, the missing, the disabled and the deleted don't")
{
    CHECK(CannotWrite(Person()).empty());
    auto dead = Person();
    dead.dead = true;
    CHECK(CannotWrite(dead) == "dead");
    CHECK(CannotWrite(Being{}) == "not in the game");
    auto disabled = Person();
    disabled.disabled = true;
    CHECK(CannotWrite(disabled) == "disabled");
    auto deleted = Person();
    deleted.deleted = true;
    CHECK(CannotWrite(deleted) == "deleted");
}

TEST("senders: only people write: never creatures, animals, automatons, daedra or the undead")
{
    auto wolf = Person();
    wolf.person = false;
    wolf.creature = true;
    CHECK(CannotWrite(wolf) == "a creature");
    auto sphere = Person();
    sphere.person = false;
    sphere.automaton = true;
    CHECK(CannotWrite(sphere) == "a Dwemer automaton");
    auto dremora = Person();
    dremora.daedra = true;  // Dremora carry ActorTypeNPC too: daedra still don't write
    CHECK(CannotWrite(dremora) == "a daedra");
    auto draugr = Person();
    draugr.undead = true;
    CHECK(CannotWrite(draugr) == "undead");
    auto unknown = Person();
    unknown.person = false;
    CHECK(CannotWrite(unknown) == "not a person");
}

TEST("senders: a vampire who is a person writes; ghosts, other undead and a vampire beast don't (DKS-48)")
{
    auto serana = Person();
    serana.undead = true;  // the vampire races carry ActorTypeUndead and ActorTypeNPC
    serana.vampire = true;
    CHECK(CannotWrite(serana).empty());
    CHECK(NotMourned(serana).empty());
    auto ghost = Person();
    ghost.undead = true;
    ghost.ghost = true;
    ghost.vampire = true;
    CHECK(CannotWrite(ghost) == "a ghost");
    auto draugr = Person();
    draugr.undead = true;
    CHECK(CannotWrite(draugr) == "undead");
    auto lord = Person();
    lord.person = false;  // a beast with the Vampire keyword but not a person
    lord.undead = true;
    lord.vampire = true;
    CHECK(CannotWrite(lord) == "undead");
    auto thrall = serana;
    thrall.commanded = true;
    CHECK(CannotWrite(thrall) == "a thrall");
}

TEST("senders: a summon or a thrall never writes, and a reanimated Nazeem isn't alive")
{
    auto atronach = Person();
    atronach.person = false;
    atronach.daedra = true;
    atronach.summoned = true;
    atronach.commanded = true;
    CHECK(!CannotWrite(atronach).empty());
    auto thrall = Person();  // a reanimated person: still ActorTypeNPC
    thrall.reanimated = true;
    thrall.commanded = true;
    CHECK(CannotWrite(thrall) == "reanimated, not alive");
    auto commanded = Person();
    commanded.commanded = true;
    CHECK(CannotWrite(commanded) == "a thrall");
}

TEST("senders: a real follower's death is mourned; a summon, a thrall wearing off or a pet's isn't")
{
    CHECK(NotMourned(Person()).empty());
    auto summon = Person();
    summon.summoned = true;
    summon.commanded = true;
    CHECK(NotMourned(summon) == "a summon");
    auto thrall = Person();  // the thrall's reanimation wears off: it dies again
    thrall.reanimated = true;
    thrall.commanded = true;
    CHECK(!NotMourned(thrall).empty());
    auto dog = Person();
    dog.person = false;
    dog.creature = true;
    CHECK(NotMourned(dog) == "a creature");
    auto spectral = Person();
    spectral.undead = true;
    CHECK(NotMourned(spectral) == "undead");
}

TEST("senders: a sender who dies while their letter waits doesn't send it")
{
    // the queue keeps the letter; delivery asks again (src/plugin/Letters.cpp TrySend): this is the rule it uses
    Mail   m;
    Letter l;
    l.trigger = Trigger::FriendRankRose;
    l.key = "friend:Skyrim.esm|0x13BAB:2";
    l.from = "Skyrim.esm|0x13BAB";
    l.fromName = "Ysolda";
    auto* q = m.Queue(l, 1.0);
    CHECK(q && CannotWrite(Person()).empty());
    const auto id = q ? q->id : 0u;
    auto       ysolda = Person();
    ysolda.dead = true;  // killed while the letter waited
    CHECK(!CannotWrite(ysolda).empty());
    CHECK(m.Drop(id) && m.Waiting() == 0 && !m.Find(id));
    CHECK(!m.Drop(id));
    // a dropped letter is gone from the queue, so the key no longer blocks the same news
    CHECK(m.Queue(l, 2.0));
}
