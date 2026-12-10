#pragma once

// What the player, or since DHR-41 a follower, wears with their arms on it: the heraldic shield (DHR-35) and the
// heraldic cape (DHR-36), DovahHeraldry.esp's ARMOs. The shield's face (the ShieldFace shape that
// tools/blender/shield_model.py names) shows the wearer's arms painted for a shield (Textures' "painted" kind); the
// cape's cloth (CapeCloth, cape_model.py) shows the "cape" kind. The player's shield shows in third and first person,
// and on the ground too. The game builds an actor's 3D again on equipping anything, loading and changing cells, so they
// are dressed a moment after each of those, and at once when a new texture is ready. A follower's arms (their own or
// the player's differenced) are drawn once they wear one; anyone else shows the plain face or cloth they ship with.
// The shield also shows the player's arms in the game's item previews (including forge/workbench menus).
// Since DHR-42 a horse's barding (BardingCloth, barding_model.py) shows the "barding" kind of whoever's arms that horse
// was given (Herald::BardingKey), and its plain cloth when none. Since DHR-23 the tabard (TabardCloth, tabard_model.py,
// its inside in the same shape) shows the "tabard" kind; it takes the cape's slot, so one wears a tabard or a cape.
namespace dovah::Worn
{
    // Game thread: dress what this actor wears of ours again soon (a horse given other arms)
    void DressSoon(RE::Actor* a_actor, std::string_view a_why);

    // kDataLoaded: the event sinks and the texture listener
    void Install();

    // Game thread: dress what the player wears again soon (after a load)
    void Refresh();

    // What a sweep for shields on the ground walked: the interior cell, or the attached cells of the exterior grid
    struct SweepCount
    {
        std::size_t cells = 0, shields = 0;
        bool        interior = false;
    };

    // Game thread: dress every shield of ours lying in the loaded cells now (the self-test's sweep step)
    SweepCount SweepShields();

    // Game thread (DHR-23): DovahHub's 3D preview for this actor ("player" or a FormKey): their base record, race and
    // sex wearing the heraldic shield and cape, each shape (ShieldFace, CapeCloth) showing that actor's own drawn
    // texture; a part whose texture isn't drawn yet shows its plain face. The tabard (TabardCloth) in the cape's place
    // when the actor wears one. nullopt when the actor or a record isn't there.
    // a_horse: their barded horse instead (DHR-23): one showing their arms this session, else for the player the horse
    // last ridden, wearing the barding with these arms. Loaded, of a plugin's and dressed already: {"actor"} (a copy of
    // its live 3D, coat and saddle and all); otherwise built from its base and race. {"wait":"drawing"} while the
    // barding's texture is still to be drawn (it is asked for).
    std::optional<std::string> PreviewSpec(std::string_view a_actor, bool a_horse = false);

    // Game thread (DHR-100): what this actor ("player" or a FormKey) wears of ours now, "shield", "cape" and "tabard",
    // and "barding" when a horse seen barded this session shows their arms
    std::vector<std::string> WornBy(std::string_view a_actor);
}
