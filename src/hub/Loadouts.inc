    // ---- DHUB-91/92: loadouts, what's in the player's hands ------------------------------------------
    // The rules are LoadoutState.h's. Here: reading what's held and carried, equipping one part per pumped job
    // (a frame apart, as the engine needs between hands), the page's Wardrobe > Loadouts, the keys, putting a
    // temporary loadout back on the next sheathe, the co-save record, and kMsgLoadoutChanged.
    namespace LoadoutsImpl
    {
        using namespace DovahHub::Loadouts;
        using Json = nlohmann::json;
        using DovahHub::PlayerOutfits::Piece;

        constexpr std::uint32_t kRecord = 0x4C4F5554;  // LOUT
        constexpr std::uint32_t kMaxBytes = 256 * 1024;

        std::mutex mutex;  // state is read by the API's JSON and written by the page, both on the game thread; the co-save may not be
        State state;
        std::atomic<std::uint64_t> epoch{ 1 };
        std::atomic<std::uint64_t> choicesVersion{ 0 };
        std::atomic<std::uint64_t> workingEpoch{ 0 };  // written on the game thread, read by DovahWheel
        bool Working() { return workingEpoch.load() == epoch.load(); }

        // Game thread only.
        std::vector<Part> choices;  // what the page's pickers offer, by token
        struct Restore
        {
            bool armed = false, sawDrawn = false;
            Loadout previous;  // what the hands held before a temporary loadout
        } restore;
        std::uint64_t operationEpoch = 0;

        std::uint64_t SyncOperationEpoch()
        {
            const auto current = epoch.load();
            if (operationEpoch != current) {
                operationEpoch = current;
                restore = {};
            }
            return current;
        }

        struct Carried
        {
            Piece piece;
            RE::TESBoundObject* object = nullptr;
            RE::ExtraDataList* extra = nullptr;
            bool twoHanded = false, mountedOk = true, bolt = false, ammo = false, shield = false, torch = false;
            float damage = 0;
        };
        struct Inventory
        {
            RE::TESObjectREFR::InventoryItemMap entries;  // keeps the entries alive while the pointers are used
            std::vector<Carried> carried;
            std::vector<Piece> pieces;
        };

        bool IsShield(const RE::TESBoundObject* a_object)
        {
            const auto* armor = a_object ? a_object->As<RE::TESObjectARMO>() : nullptr;
            return armor && armor->HasPartOf(RE::BGSBipedObjectForm::BipedObjectSlot::kShield);
        }

        bool IsTorch(const RE::TESBoundObject* a_object)
        {
            const auto* light = a_object ? a_object->As<RE::TESObjectLIGH>() : nullptr;
            return light && light->CanBeCarried();
        }

        void WeaponFacts(const RE::TESObjectWEAP* a_weapon, bool& a_twoHanded, bool& a_mountedOk)
        {
            const bool melee2h = a_weapon->IsTwoHandedSword() || a_weapon->IsTwoHandedAxe();
            a_twoHanded = melee2h || a_weapon->IsBow() || a_weapon->IsCrossbow();
            a_mountedOk = !melee2h && !a_weapon->IsStaff();
        }

        Piece PieceOf(RE::TESBoundObject* a_object, RE::ExtraDataList* a_extra, int a_count)
        {
            Piece p;
            p.form = a_object->GetFormID();
            p.count = a_count;
            const char* name = a_extra ? a_extra->GetDisplayName(a_object) : a_object->GetName();
            p.name = name && name[0] ? name : "Item";
            DovahHub::Utf8::CutTo(p.name, 512);  // DHUB-245: on a whole character
            if (a_extra) {
                p.worn = a_extra->HasType(RE::ExtraDataType::kWorn) || a_extra->HasType(RE::ExtraDataType::kWornLeft);
                if (auto* enchant = a_extra->GetByType<RE::ExtraEnchantment>()) {
                    p.enchantment = enchant->enchantment ? enchant->enchantment->GetFormID() : 0;
                    p.blocked = enchant->removeOnUnequip;  // temporary scripted gear
                }
                if (auto* health = a_extra->GetByType<RE::ExtraHealth>()) p.health = health->health;
                if (auto* unique = a_extra->GetByType<RE::ExtraUniqueID>()) {
                    p.unique = unique->uniqueID;
                    p.uniqueOwner = unique->baseID;
                }
            }
            if (!std::isfinite(p.health) || p.health <= 0) p.health = 1;
            return p;
        }

        Inventory ReadCarried(RE::PlayerCharacter* a_player)
        {
            Inventory out;
            out.entries = a_player->GetInventory([](RE::TESBoundObject& o) {
                return o.IsWeapon() || o.IsAmmo() || IsShield(&o) || IsTorch(&o);
            });
            for (auto& [object, entry] : out.entries) {
                if (!object || entry.first <= 0 || !entry.second) continue;
                const auto add = [&](RE::ExtraDataList* a_extra, int a_count) {
                    Carried c;
                    c.object = object;
                    c.extra = a_extra;
                    c.piece = PieceOf(object, a_extra, a_count);
                    if (const auto* weapon = object->As<RE::TESObjectWEAP>()) {
                        if (weapon->IsBound()) return;  // summoned: not a carried item
                        WeaponFacts(weapon, c.twoHanded, c.mountedOk);
                    } else if (auto* ammo = object->As<RE::TESAmmo>()) {
                        c.ammo = true;
                        c.bolt = ammo->IsBolt();
                        c.damage = ammo->GetRuntimeData().data.damage;
                    } else {
                        c.shield = IsShield(object);
                        c.torch = IsTorch(object);
                    }
                    if (c.piece.blocked) return;
                    out.pieces.push_back(c.piece);
                    out.carried.push_back(std::move(c));
                };
                std::int64_t listed = 0;
                if (entry.second->extraLists) {
                    for (auto* extra : *entry.second->extraLists) {
                        if (!extra) continue;
                        const int count = (std::max)(1, extra->GetCount());
                        listed += count;
                        add(extra, count);
                    }
                }
                if (entry.first > listed) add(nullptr, static_cast<int>(entry.first - listed));
            }
            return out;
        }

        bool KnowsSpell(RE::PlayerCharacter* a_player, RE::SpellItem* a_spell)
        {
            if (!a_spell) return false;
            SpellMembershipVisitor visitor{ a_spell };
            a_player->VisitSpells(visitor);
            return visitor.found;
        }

        // The spell that summoned a bound weapon now in hand, from the player's active effects.
        RE::SpellItem* BoundSpellFor(RE::PlayerCharacter* a_player, const RE::TESObjectWEAP* a_weapon)
        {
            auto* target = a_player->AsMagicTarget();
            auto* effects = target ? target->GetActiveEffectList() : nullptr;
            if (!effects) return nullptr;
            for (auto* effect : *effects) {
                const auto* base = effect ? effect->GetBaseObject() : nullptr;
                if (!base || base->GetArchetype() != RE::EffectSetting::Archetype::kBoundWeapon || base->data.associatedForm != a_weapon) continue;
                if (auto* spell = effect->spell ? effect->spell->As<RE::SpellItem>() : nullptr) return spell;
            }
            return nullptr;
        }

        // DHUB-164: what marks the worn copy. A left-hand weapon (or scroll) carries kWornLeft; a shield or a torch, though
        // it's in the left hand, carries kWorn like anything worn. The wrong one missed the shield's own copy (its
        // enchantment, temper and name), so a loadout lost them and unequipping took another copy.
        RE::ExtraDataType WornTypeFor(const RE::TESBoundObject* a_object, bool a_left)
        {
            const bool wornLikeArmour = a_object && (a_object->Is(RE::FormType::Armor) || a_object->Is(RE::FormType::Light));
            return a_left && !wornLikeArmour ? RE::ExtraDataType::kWornLeft : RE::ExtraDataType::kWorn;
        }

        Held HeldHand(RE::PlayerCharacter* a_player, bool a_left)
        {
            Held held;
            auto* form = a_player->GetEquippedObject(a_left);
            if (!form) return held;
            if (auto* spell = form->As<RE::SpellItem>()) {
                held.kind = PartKind::Spell;
                held.item.form = spell->GetFormID();
                held.item.name = spell->GetName() ? spell->GetName() : "Spell";
                held.twoHanded = spell->IsTwoHanded();
                return held;
            }
            if (auto* weapon = form->As<RE::TESObjectWEAP>(); weapon && weapon->IsBound()) {
                // DHUB-91: a bound weapon is saved as its spell; equipping it casts the spell into that hand.
                auto* spell = BoundSpellFor(a_player, weapon);
                held.kind = spell ? PartKind::Spell : PartKind::Keep;
                if (spell) {
                    held.item.form = spell->GetFormID();
                    held.item.name = spell->GetName() ? spell->GetName() : "Bound weapon";
                    held.bound = true;
                    bool unused = true;
                    WeaponFacts(weapon, held.twoHanded, unused);
                }
                return held;
            }
            auto* object = form->As<RE::TESBoundObject>();
            if (!object) return held;
            RE::ExtraDataList* extra = nullptr;
            if (auto* entry = a_player->GetEquippedEntryData(a_left); entry && entry->extraLists) {
                const auto worn = WornTypeFor(object, a_left);  // DHUB-164
                for (auto* list : *entry->extraLists) {
                    if (list && list->HasType(worn)) {
                        extra = list;
                        break;
                    }
                }
            }
            held.kind = PartKind::Item;
            held.item = PieceOf(object, extra, 1);
            if (auto* weapon = object->As<RE::TESObjectWEAP>()) WeaponFacts(weapon, held.twoHanded, held.mountedOk);
            if (a_left) held.twoHanded = false;
            return held;
        }

        std::array<Held, kSlots> ReadHeld(RE::PlayerCharacter* a_player)
        {
            std::array<Held, kSlots> held{};
            held[0] = HeldHand(a_player, false);
            held[1] = HeldHand(a_player, true);
            if (auto* ammo = a_player->GetCurrentAmmo()) {
                held[2].kind = PartKind::Item;
                held[2].item = PieceOf(ammo, nullptr, 1);
            }
            if (auto* power = a_player->GetActorRuntimeData().selectedPower) {
                if (auto* shout = power->As<RE::TESShout>()) {
                    held[3].kind = PartKind::Shout;
                    held[3].item.form = shout->GetFormID();
                    held[3].item.name = shout->GetName() ? shout->GetName() : "Shout";
                } else if (auto* spell = power->As<RE::SpellItem>()) {
                    held[3].kind = PartKind::Spell;
                    held[3].item.form = spell->GetFormID();
                    held[3].item.name = spell->GetName() ? spell->GetName() : "Power";
                }
            }
            return held;
        }

        Situation SituationOf(RE::PlayerCharacter* a_player)
        {
            Situation s;
            auto* ui = RE::UI::GetSingleton();
            s.loading = !g_saveReady.load() || !a_player->Is3DLoaded() || (ui && ui->IsMenuOpen(RE::LoadingMenu::MENU_NAME));
            s.killMove = a_player->IsInKillMove();
            const auto* actorState = a_player->AsActorState();
            s.staggered = actorState->IsStaggered();
            s.attacking = actorState->GetAttackState() != RE::ATTACK_STATE_ENUM::kNone || a_player->IsAttacking();
            s.mounted = a_player->IsOnMount();
            return s;
        }

        Availability AvailabilityOf(RE::PlayerCharacter* a_player, const Loadout& a_loadout, const Inventory& a_inventory)
        {
            Availability out;
            for (std::size_t i = 0; i < kSlots; ++i) {
                const auto& part = a_loadout.parts[i];
                switch (part.kind) {
                case PartKind::Item:
                    out.present[i] = DovahHub::PlayerOutfits::FindPiece(part.item, a_inventory.pieces) >= 0;
                    break;
                case PartKind::Spell:
                    out.present[i] = KnowsSpell(a_player, RE::TESForm::LookupByID<RE::SpellItem>(part.item.form));
                    break;
                case PartKind::Shout: {
                    auto* shout = RE::TESForm::LookupByID<RE::TESShout>(part.item.form);
                    out.present[i] = shout && shout->GetKnown();
                    break;
                }
                default:
                    break;
                }
            }
            return out;
        }

        bool OutfitPresent(std::uint32_t a_id)
        {
            if (!a_id) return false;
            for (const auto& outfit : DovahHub::PlayerOutfits::Presets()["outfits"]) {
                if (DovahHub::JsonRead::Value(outfit, "id", 0u) == a_id) return true;
            }
            return false;
        }

        std::string OutfitName(std::uint32_t a_id)
        {
            for (const auto& outfit : DovahHub::PlayerOutfits::Presets()["outfits"]) {
                if (DovahHub::JsonRead::Value(outfit, "id", 0u) == a_id) return DovahHub::JsonRead::Value(outfit, "name", std::string());
            }
            return {};
        }

        // ---- equipping -----------------------------------------------------------------------------------
        struct Operation
        {
            std::uint64_t epoch = 0;
            std::uint32_t id = 0;  // 0: the restore of what a temporary loadout replaced
            std::string name, reason;
            Plan plan;
            std::size_t next = 0;
            std::vector<std::string> notes;
            std::function<void(bool, const std::string&)> done;
        };

        void Dispatch(const Operation& a_op)
        {
            const Json message{ { "actor", "player" }, { "loadoutId", a_op.id }, { "name", a_op.name }, { "reason", a_op.reason }, { "skipped", a_op.plan.skipped } };
            DovahHub::ModuleHost::Dispatch(DOVAHHUB_API::kMsgLoadoutChanged, message.dump(-1, ' ', false, Json::error_handler_t::replace));
        }

        void SendState();
        void RunStep(const std::shared_ptr<Operation>& a_op);

        void Finish(const std::shared_ptr<Operation>& a_op, bool a_ok, std::string a_message)
        {
            if (a_op->epoch != epoch.load()) return;
            workingEpoch = 0;
            if (a_ok) {
                Dispatch(*a_op);
                logger::info("DovahHub: loadout '{}' equipped ({}), {} part(s) skipped", a_op->name, a_op->reason, a_op->plan.skipped.size());
            } else {
                logger::info("DovahHub: loadout '{}' stopped: {}", a_op->name, a_message);
            }
            if (a_op->done) a_op->done(a_ok, a_message);
            SendState();
        }

        void OutfitDone(const std::shared_ptr<Operation>& a_op, bool a_ok, const std::string& a_message)
        {
            if (a_op->epoch != epoch.load()) return;
            // The outfit's own result (kMsgOutfitChanged, the page) first, so it comes before kMsgLoadoutChanged.
            PlayerOutfitEquipResultFrom(a_ok, a_message, "loadout");
            if (!a_ok) a_op->notes.push_back(DovahHub::Ui("The outfit wasn't changed: {0}", a_message));
            DovahHub::GameThread::After(DovahHub::GameThread::kFrame, [a_op]() { RunStep(a_op); });
        }

        bool EquipItem(RE::PlayerCharacter* a_player, const Step& a_step)
        {
            auto inventory = ReadCarried(a_player);
            const auto index = DovahHub::PlayerOutfits::FindPiece(a_step.part.item, inventory.pieces);
            if (index < 0) return false;
            const auto& item = inventory.carried[static_cast<std::size_t>(index)];
            auto* manager = RE::ActorEquipManager::GetSingleton();
            const RE::BGSEquipSlot* slot = nullptr;
            if (item.object->IsWeapon() && !item.twoHanded) slot = a_step.slot == Slot::Left ? g_leftHandSlot : g_rightHandSlot;
            const auto count = item.ammo ? static_cast<std::uint32_t>((std::max)(1, item.piece.count)) : 1u;
            manager->EquipObject(a_player, item.object, item.extra, count, slot, false, false, true, true);
            return true;
        }

        bool EquipSpell(RE::PlayerCharacter* a_player, const Step& a_step, std::vector<std::string>& a_notes)
        {
            auto* spell = RE::TESForm::LookupByID<RE::SpellItem>(a_step.part.item.form);
            if (!KnowsSpell(a_player, spell)) return false;
            auto* manager = RE::ActorEquipManager::GetSingleton();
            const auto type = spell->GetSpellType();
            if (a_step.slot == Slot::Voice || type == RE::MagicSystem::SpellType::kPower || type == RE::MagicSystem::SpellType::kLesserPower) {
                manager->EquipSpell(a_player, spell, spell->GetEquipSlot());
                return true;
            }
            if (a_step.part.bound) {
                // A bound weapon: cast it into that hand, for its magicka, as casting it would.
                const auto source = a_step.slot == Slot::Left ? RE::MagicSystem::CastingSource::kLeftHand : RE::MagicSystem::CastingSource::kRightHand;
                auto* caster = a_player->GetMagicCaster(source);
                auto* values = a_player->AsActorValueOwner();
                const float cost = spell->CalculateMagickaCost(a_player);
                if (!caster || !values || values->GetActorValue(RE::ActorValue::kMagicka) < cost) {
                    a_notes.push_back(DovahHub::Ui("Not enough magicka for {0}.", a_step.part.item.name));
                    return true;
                }
                values->DamageActorValue(RE::ActorValue::kMagicka, cost);
                caster->CastSpellImmediate(spell, false, a_player, 1.0f, false, 0.0f, a_player);
                return true;
            }
            manager->EquipSpell(a_player, spell, spell->IsTwoHanded() ? spell->GetEquipSlot() : a_step.slot == Slot::Left ? g_leftHandSlot : g_rightHandSlot);
            return true;
        }

        void EmptyHand(RE::PlayerCharacter* a_player, Slot a_slot)
        {
            const bool left = a_slot == Slot::Left;
            auto* form = a_player->GetEquippedObject(left);
            if (!form) return;
            if (auto* spell = form->As<RE::SpellItem>()) {
                a_player->DeselectSpell(spell);
                return;
            }
            auto* object = form->As<RE::TESBoundObject>();
            if (!object) return;
            RE::ExtraDataList* extra = nullptr;
            if (auto* entry = a_player->GetEquippedEntryData(left); entry && entry->extraLists) {
                const auto worn = WornTypeFor(object, left);  // DHUB-164
                for (auto* list : *entry->extraLists) {
                    if (list && list->HasType(worn)) {
                        extra = list;
                        break;
                    }
                }
            }
            const RE::BGSEquipSlot* slot = object->IsWeapon() ? (left ? g_leftHandSlot : g_rightHandSlot) : nullptr;
            RE::ActorEquipManager::GetSingleton()->UnequipObject(a_player, object, extra, 1, slot, false, false, true, true);
        }

        void BestAmmoStep(RE::PlayerCharacter* a_player, std::vector<std::string>& a_notes)
        {
            auto* weapon = a_player->GetEquippedObject(false);
            auto* bow = weapon ? weapon->As<RE::TESObjectWEAP>() : nullptr;
            if (!bow || (!bow->IsBow() && !bow->IsCrossbow())) return;  // nothing to shoot: leave the ammo
            auto inventory = ReadCarried(a_player);
            std::vector<AmmoChoice> ammo;
            std::vector<std::size_t> at;
            for (std::size_t i = 0; i < inventory.carried.size(); ++i) {
                const auto& c = inventory.carried[i];
                if (!c.ammo) continue;
                ammo.push_back({ c.piece.form, c.damage, c.bolt, c.piece.count });
                at.push_back(i);
            }
            const auto best = BestAmmo(ammo, bow->IsCrossbow());
            if (best < 0) {
                a_notes.push_back(bow->IsCrossbow() ? DovahHub::Ui("No bolts carried.") : DovahHub::Ui("No arrows carried."));
                return;
            }
            const auto& c = inventory.carried[at[static_cast<std::size_t>(best)]];
            RE::ActorEquipManager::GetSingleton()->EquipObject(a_player, c.object, c.extra, static_cast<std::uint32_t>((std::max)(1, c.piece.count)), nullptr, false, false, true, true);
        }

        void RunStep(const std::shared_ptr<Operation>& a_op)
        {
            if (a_op->epoch != epoch.load()) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded() || player->IsDead() || PlayerOutfitInventoryBusy()) {
                Finish(a_op, false, DovahHub::Ui("The game was busy; {0} was only partly equipped.", a_op->name));
                return;
            }
            if (a_op->next >= a_op->plan.steps.size()) {
                std::string message = DovahHub::Ui("Equipped {0}.", a_op->name);
                if (!a_op->plan.skipped.empty()) {
                    std::string names;
                    for (const auto& name : a_op->plan.skipped) names += (names.empty() ? "" : ", ") + name;
                    message += " " + DovahHub::Ui("Not carried or not known: {0}", names);
                }
                for (const auto& note : a_op->notes) message += " " + note;
                Finish(a_op, true, message);
                return;
            }
            const auto step = a_op->plan.steps[a_op->next++];
            switch (step.kind) {
            case StepKind::Outfit: {
                const auto loadout = [&]() {
                    const std::lock_guard lock{ mutex };
                    const auto* found = Find(state, a_op->id);
                    return found ? found->outfit : 0u;
                }();
                if (loadout) {
                    const Json request{ { "action", "equip" }, { "id", loadout }, { "epoch", DovahHub::PlayerOutfits::Epoch() } };
                    // The outfit result continues this loadout, whether it is refused at once or goes on over a few frames.
                    DovahHub::PlayerOutfits::Change(request.dump(-1, ' ', false, nlohmann::json::error_handler_t::replace),
                        PlayerOutfitInventoryBusy, [a_op](bool a_ok, const std::string& a_message) { OutfitDone(a_op, a_ok, a_message); });
                    return;
                }
                break;
            }
            case StepKind::EquipItem:
                if (!EquipItem(player, step)) a_op->plan.skipped.push_back(step.part.item.name);
                break;
            case StepKind::EquipSpell:
                if (!EquipSpell(player, step, a_op->notes)) a_op->plan.skipped.push_back(step.part.item.name);
                break;
            case StepKind::EquipShout: {
                auto* shout = RE::TESForm::LookupByID<RE::TESShout>(step.part.item.form);
                if (shout && shout->GetKnown()) RE::ActorEquipManager::GetSingleton()->EquipShout(player, shout);
                else a_op->plan.skipped.push_back(step.part.item.name);
                break;
            }
            case StepKind::EmptyHand:
                EmptyHand(player, step.slot);
                break;
            case StepKind::BestAmmo:
                BestAmmoStep(player, a_op->notes);
                break;
            }
            DovahHub::GameThread::After(DovahHub::GameThread::kFrame, [a_op]() { RunStep(a_op); });
        }

        // Game thread. Ok when it's under way; Busy (with why) when the game can't now.
        DOVAHHUB_API::Result Start(const Loadout& a_loadout, std::string a_reason, std::function<void(bool, const std::string&)> a_done, std::string* a_why = nullptr)
        {
            const auto current = SyncOperationEpoch();
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!g_saveReady.load() || !player) return DOVAHHUB_API::Result::NoSave;
            if (Working()) {
                if (a_why) *a_why = DovahHub::Ui("A loadout is already being equipped.");
                return DOVAHHUB_API::Result::Busy;
            }
            const auto inventory = ReadCarried(player);
            auto plan = MakePlan(a_loadout, AvailabilityOf(player, a_loadout, inventory), SituationOf(player), OutfitPresent(a_loadout.outfit));
            if (!plan.busy.empty()) {
                if (a_why) *a_why = plan.busy;
                logger::info("DovahHub: loadout '{}' not equipped now: {}", a_loadout.name, plan.busy);
                return DOVAHHUB_API::Result::Busy;
            }
            if (current != epoch.load()) return DOVAHHUB_API::Result::NoSave;
            // DHUB-92: a temporary loadout remembers what the hands held, for the next sheathe.
            if (a_loadout.id && a_loadout.temporary) {
                auto previous = FromHeld(ReadHeld(player), "previous");
                previous.id = 0;
                restore = { true, false, std::move(previous) };
            } else if (a_loadout.id) {
                restore = {};
            }
            auto op = std::make_shared<Operation>();
            op->epoch = current;
            op->id = a_loadout.id;
            op->name = a_loadout.name;
            op->reason = std::move(a_reason);
            op->plan = std::move(plan);
            op->done = std::move(a_done);
            workingEpoch = current;
            if (a_loadout.id) {
                const std::lock_guard lock{ mutex };
                if (current != epoch.load()) return DOVAHHUB_API::Result::NoSave;
                state.last = a_loadout.id;
            }
            DovahHub::GameThread::Defer([op]() { RunStep(op); });
            return DOVAHHUB_API::Result::Ok;
        }

        void Hud(const std::string& a_message)
        {
            RE::SendHUDMessage::ShowHUDMessage(DovahHub::NativeText::Text(a_message).c_str());
        }

        // ---- DHUB-93: one DovahWheel slice per loadout ------------------------------------------------
        // Ids "hub.loadout.<id>". DovahWheel keeps a slot's id in its own co-save, so a slot comes back when the
        // loadout registers again after a load. Kept in step on add, rename and delete. Game thread only.
        std::map<std::uint32_t, DOVAHWHEEL_API::ActionId> wheelActions;

        // "dovahicons:<id>" for the right hand's item, as DovahIcons names its render; "" for a spell or nothing.
        std::string WheelIcon(const Part& a_part)
        {
            if (a_part.kind != PartKind::Item || a_part.item.unresolved) return {};
            auto* form = RE::TESForm::LookupByID(a_part.item.form);
            const RE::TESModelTextureSwap* model = nullptr;
            const RE::TESModelTextureSwap* own = nullptr;
            const auto has = [](const RE::TESModelTextureSwap& a_swap) { const char* m = a_swap.GetModel(); return m && *m; };
            if (auto* weapon = form ? form->As<RE::TESObjectWEAP>() : nullptr) {
                own = weapon;
                for (int depth = 0; weapon && depth < 5 && !model; ++depth, weapon = weapon->templateWeapon) {
                    if (has(*weapon)) model = weapon;
                }
            } else if (auto* armor = form ? form->As<RE::TESObjectARMO>() : nullptr) {
                own = &armor->worldModels[0];
                for (int depth = 0; armor && depth < 5 && !model; ++depth, armor = armor->templateArmor) {
                    for (const auto& world : armor->worldModels) {
                        if (has(world)) {
                            model = &world;
                            break;
                        }
                    }
                }
            } else if (auto* ammo = form ? form->As<RE::TESAmmo>() : nullptr; ammo && has(*ammo)) {
                own = model = ammo;
            }
            if (!model) return {};
            const auto altsOf = [](const RE::TESModelTextureSwap* a_swap) {
                std::vector<DovahHub::IconKey::AltTexture> alts;
                if (!a_swap || !a_swap->alternateTextures) return alts;
                for (std::uint32_t i = 0; i < a_swap->numAlternateTextures && i < 64; ++i) {
                    const auto& alt = a_swap->alternateTextures[i];
                    DovahHub::IconKey::AltTexture out;
                    out.shape = alt.name3D.c_str() ? alt.name3D.c_str() : "";
                    if (alt.textureSet) {
                        out.hasSet = true;
                        for (std::size_t t = 0; t < 8; ++t) {
                            const char* path = alt.textureSet->textures[t].textureName.c_str();
                            out.textures[t] = path ? path : "";
                        }
                    }
                    alts.push_back(std::move(out));
                }
                return alts;
            };
            auto alts = altsOf(own);
            if (alts.empty() && own != model) alts = altsOf(model);
            return "dovahicons:" + DovahHub::IconKey::VariantId(model->GetModel(), alts);
        }

        // DHUB-191: DovahWheel calls these two; a throw is logged and never reaches DovahWheel.
        void WheelUseBody(void* a_user);
        void WheelUse(const char*, void* a_user)
        {
            DovahHub::Boundary::Run("a loadout from DovahWheel", [a_user]() { WheelUseBody(a_user); });
        }

        void WheelUseBody(void* a_user)
        {
            const auto id = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(a_user));
            Loadout loadout;
            {
                const std::lock_guard lock{ mutex };
                const auto* found = Find(state, id);
                if (!found) return;
                loadout = *found;
            }
            std::string why;
            const auto result = Start(loadout, "wheel", [](bool a_ok, const std::string& a_message) {
                if (!a_ok) Hud(a_message);
            }, &why);
            if (result != DOVAHHUB_API::Result::Ok && !why.empty()) Hud(why);
        }

        bool WheelAvailable(void* a_user)
        {
            return DovahHub::Boundary::Value("DovahWheel's loadout check", false, [a_user]() {
                const auto id = static_cast<std::uint32_t>(reinterpret_cast<std::uintptr_t>(a_user));
                const std::lock_guard lock{ mutex };
                return !Working() && Find(state, id) != nullptr;
            });
        }

        void SyncWheel()
        {
            const auto* wheel = DOVAHWHEEL_API::RequestApi();
            if (!wheel || !wheel->RegisterAction || !wheel->UnregisterAction || !wheel->SetActionText) return;
            struct Slice
            {
                std::uint32_t id;
                std::string name, description, icon;
            };
            std::vector<Slice> slices;
            {
                const std::lock_guard lock{ mutex };
                for (const auto& loadout : state.loadouts) {
                    std::string description;
                    for (const auto& part : loadout.parts) {
                        if (part.kind == PartKind::Item || part.kind == PartKind::Spell || part.kind == PartKind::Shout) {
                            description += (description.empty() ? "" : ", ") + part.item.name;
                        }
                    }
                    slices.push_back({ loadout.id, loadout.name, description, WheelIcon(loadout.parts[0]) });
                }
            }
            for (auto it = wheelActions.begin(); it != wheelActions.end();) {
                const bool kept = std::any_of(slices.begin(), slices.end(), [&](const Slice& a_slice) { return a_slice.id == it->first; });
                if (kept) {
                    ++it;
                    continue;
                }
                wheel->UnregisterAction(it->second);
                it = wheelActions.erase(it);
            }
            for (const auto& slice : slices) {
                if (const auto found = wheelActions.find(slice.id); found != wheelActions.end()) {
                    wheel->SetActionText(found->second, slice.name.c_str(), slice.description.c_str(), slice.icon.c_str());
                    continue;
                }
                const auto id = "hub.loadout." + std::to_string(slice.id);
                DOVAHWHEEL_API::ActionDesc desc{};
                desc.size = sizeof(desc);
                desc.id = id.c_str();
                desc.name = slice.name.c_str();
                desc.description = slice.description.c_str();
                desc.iconPath = slice.icon.empty() ? nullptr : slice.icon.c_str();
                desc.onUse = &WheelUse;
                desc.isAvailable = &WheelAvailable;
                desc.user = reinterpret_cast<void*>(static_cast<std::uintptr_t>(slice.id));
                DOVAHWHEEL_API::ActionId action = 0;
                const auto result = wheel->RegisterAction(&desc, &action);
                if (result == DOVAHWHEEL_API::Result::Ok && action) wheelActions[slice.id] = action;
                else logger::info("DovahHub: DovahWheel slice {} not registered ({})", id, static_cast<int>(result));
            }
        }

        // ---- the page -------------------------------------------------------------------------------------
        Json PartView(const Part& a_part, bool a_present)
        {
            static constexpr const char* kKinds[] = { "keep", "empty", "item", "spell", "shout", "best" };
            Json out = { { "kind", kKinds[static_cast<int>(a_part.kind)] }, { "present", a_present } };
            if (a_part.kind == PartKind::Item || a_part.kind == PartKind::Spell || a_part.kind == PartKind::Shout) {
                out["name"] = a_part.item.name;
                out["form"] = a_part.item.form;
                out["twoHanded"] = a_part.twoHanded;
                out["bound"] = a_part.bound;
            }
            return out;
        }

        Json KeyView(const Key& a_key)
        {
            return a_key.code ? Json{ { "device", "keyboard" }, { "code", a_key.code }, { "name", a_key.name }, { "shift", a_key.shift }, { "ctrl", a_key.ctrl }, { "alt", a_key.alt } } : Json();
        }

        Json Snapshot()
        {
            const auto current = SyncOperationEpoch();
            auto* player = RE::PlayerCharacter::GetSingleton();
            const bool ready = g_saveReady.load() && player && player->Is3DLoaded();
            Json out = { { "available", ready && !PlayerOutfitInventoryBusy() }, { "epoch", current }, { "choicesVersion", ++choicesVersion }, { "working", Working() },
                         { "loadouts", Json::array() }, { "held", Json::array() }, { "outfits", DovahHub::PlayerOutfits::Presets()["outfits"] },
                         { "choices", { { "right", Json::array() }, { "left", Json::array() }, { "ammo", Json::array() }, { "voice", Json::array() } } } };
            choices.clear();
            if (!out["available"].get<bool>()) return out;
            const auto inventory = ReadCarried(player);
            const auto held = ReadHeld(player);
            for (const auto& h : held) {
                Part p;
                p.kind = h.kind;
                p.item = h.item;
                p.twoHanded = h.twoHanded;
                p.bound = h.bound;
                out["held"].push_back(PartView(p, true));
            }
            // The pickers: carried weapons, shields and torches, known spells, ammo, shouts and powers.
            const auto offer = [&](const char* a_slot, Part a_part, const char* a_kind) {
                choices.push_back(a_part);
                out["choices"][a_slot].push_back({ { "token", choices.size() - 1 }, { "name", a_part.item.name }, { "kind", a_kind }, { "twoHanded", a_part.twoHanded } });
            };
            for (const auto& c : inventory.carried) {
                Part p;
                p.kind = PartKind::Item;
                p.item = c.piece;
                p.item.count = 1;
                p.item.worn = false;
                p.mountedOk = c.mountedOk;
                if (c.ammo) {
                    offer("ammo", p, c.bolt ? "bolt" : "arrow");
                    continue;
                }
                p.twoHanded = c.twoHanded;
                // DHUB-164: a shield or a torch only ever goes in the left hand.
                if (!c.shield && !c.torch) offer("right", p, "weapon");
                if (!c.twoHanded && (c.shield || c.torch || c.object->IsWeapon())) {
                    p.twoHanded = false;
                    offer("left", p, c.shield ? "shield" : c.torch ? "torch" : "weapon");
                }
            }
            class Spells final : public RE::Actor::ForEachSpellVisitor
            {
            public:
                std::vector<RE::SpellItem*> found;
                std::set<RE::FormID> seen;
                RE::BSContainer::ForEachResult Visit(RE::SpellItem* a_spell) override
                {
                    if (a_spell && seen.insert(a_spell->GetFormID()).second && a_spell->GetName() && a_spell->GetName()[0]) found.push_back(a_spell);
                    return RE::BSContainer::ForEachResult::kContinue;
                }
            } spells;
            player->VisitSpells(spells);
            std::sort(spells.found.begin(), spells.found.end(), [](auto* a, auto* b) { return std::string_view(a->GetName()) < std::string_view(b->GetName()); });
            for (auto* spell : spells.found) {
                Part p;
                p.kind = PartKind::Spell;
                p.item.form = spell->GetFormID();
                p.item.name = spell->GetName();
                const auto type = spell->GetSpellType();
                if (type == RE::MagicSystem::SpellType::kSpell) {
                    p.twoHanded = spell->IsTwoHanded();
                    offer("right", p, "spell");
                    if (!p.twoHanded) offer("left", p, "spell");
                } else if (type == RE::MagicSystem::SpellType::kPower || type == RE::MagicSystem::SpellType::kLesserPower) {
                    offer("voice", p, "power");
                }
            }
            if (auto* data = RE::TESDataHandler::GetSingleton()) {
                for (auto* shout : data->GetFormArray<RE::TESShout>()) {
                    if (!shout || !shout->GetKnown() || !shout->GetName() || !shout->GetName()[0]) continue;
                    Part p;
                    p.kind = PartKind::Shout;
                    p.item.form = shout->GetFormID();
                    p.item.name = shout->GetName();
                    offer("voice", p, "shout");
                }
            }
            const std::lock_guard lock{ mutex };
            out["cycleKey"] = KeyView(state.cycleKey);
            out["last"] = state.last;
            out["restoring"] = restore.armed;
            for (const auto& loadout : state.loadouts) {
                const auto availability = AvailabilityOf(player, loadout, inventory);
                Json parts = Json::array();
                for (std::size_t i = 0; i < kSlots; ++i) parts.push_back(PartView(loadout.parts[i], availability.present[i] && !loadout.parts[i].item.unresolved));
                out["loadouts"].push_back({ { "id", loadout.id }, { "name", loadout.name }, { "parts", std::move(parts) }, { "outfit", loadout.outfit },
                                            { "outfitName", OutfitName(loadout.outfit) }, { "key", KeyView(loadout.key) }, { "temporary", loadout.temporary } });
            }
            return out;
        }

        void SendState()
        {
            if (!g_viewApi || !PageShowing()) return;
            const auto script = "window.dovahhubSetLoadouts && window.dovahhubSetLoadouts(" + Snapshot().dump(-1, ' ', false, Json::error_handler_t::replace) + ");";
            DovahHub::Core::RunScript(script);
        }

        void Reply(bool a_ok, const std::string& a_message)
        {
            const Json result{ { "ok", a_ok }, { "message", a_message } };
            DovahHub::Core::RunScript("window.dovahhubLoadoutResult && window.dovahhubLoadoutResult(" + result.dump(-1, ' ', false, Json::error_handler_t::replace) + ");");
            SendState();
        }

        Key KeyFrom(const Json& a_json)
        {
            Key key;
            if (!a_json.is_object() || DovahHub::JsonRead::Value(a_json, "device", std::string("keyboard")) != "keyboard") return key;
            const auto code = DovahHub::JsonRead::Value(a_json, "code", 0u);
            if (code == 0 || code > 0xFF) return key;
            key.code = code;
            key.shift = DovahHub::JsonRead::Value(a_json, "shift", false);
            key.ctrl = DovahHub::JsonRead::Value(a_json, "ctrl", false);
            key.alt = DovahHub::JsonRead::Value(a_json, "alt", false);
            key.name = DovahHub::JsonRead::Value(a_json, "name", std::string());
            DovahHub::Utf8::CutTo(key.name, 40);
            return key;
        }

        // {action, epoch, ...} from the page. Game thread.
        void Change(const std::string& a_payload)
        {
            try {
                const auto request = Json::parse(a_payload);
                if (!request.is_object() || DovahHub::JsonRead::Value(request, "epoch", 0ull) != epoch.load()) {
                    Reply(false, DovahHub::Ui("These loadouts belong to another save. Refresh them."));
                    return;
                }
                const auto action = request.at("action").get<std::string>();
                auto* player = RE::PlayerCharacter::GetSingleton();
                if (!g_saveReady.load() || !player || !player->Is3DLoaded()) {
                    Reply(false, DovahHub::Ui("Load a save first."));
                    return;
                }
                const auto id = DovahHub::JsonRead::Value(request, "id", 0u);
                if (action == "equip") {
                    Loadout loadout;
                    {
                        const std::lock_guard lock{ mutex };
                        if (const auto* found = Find(state, id)) loadout = *found;
                    }
                    // Reply sends a fresh snapshot, which takes the same mutex.
                    if (!loadout.id) {
                        Reply(false, DovahHub::Ui("That loadout no longer exists."));
                        return;
                    }
                    std::string why;
                    const auto result = Start(loadout, DovahHub::JsonRead::Value(request, "origin", std::string()) == "remote" ? "remote" : "wardrobe", [](bool a_ok, const std::string& a_message) { Reply(a_ok, a_message); }, &why);
                    if (result != DOVAHHUB_API::Result::Ok) Reply(false, why.empty() ? DovahHub::Ui("Load a save first.") : why);
                    return;
                }
                std::string error;
                bool errorTranslated = false;
                if (action == "capture") {
                    auto loadout = FromHeld(ReadHeld(player), request.at("name").get<std::string>());
                    const std::lock_guard lock{ mutex };
                    loadout.id = IdByName(state, loadout.name);
                    if (const auto* existing = Find(state, loadout.id)) {
                        loadout.key = existing->key;
                        loadout.temporary = existing->temporary;
                        loadout.outfit = existing->outfit;
                    }
                    error = Put(state, std::move(loadout));
                } else if (action == "save") {
                    if (DovahHub::JsonRead::Value(request, "choicesVersion", 0ull) != choicesVersion.load()) {
                        Reply(false, DovahHub::Ui("What you carry changed. Refresh and choose again."));
                        return;
                    }
                    Loadout loadout;
                    {
                        const std::lock_guard lock{ mutex };
                        if (const auto* existing = Find(state, id)) loadout = *existing;
                    }
                    if (id && !loadout.id) {
                        Reply(false, DovahHub::Ui("That loadout no longer exists."));
                        return;
                    }
                    loadout.id = id;
                    loadout.name = request.at("name").get<std::string>();
                    const auto& parts = request.at("parts");
                    if (!parts.is_array() || parts.size() != kSlots) throw std::runtime_error("parts");
                    for (std::size_t i = 0; i < kSlots; ++i) {
                        const auto kind = parts[i].at("kind").get<std::string>();
                        auto& part = loadout.parts[i];
                        if (kind == "same") continue;  // keeps a part the page didn't change, missing or not
                        if (kind == "keep") part = {};
                        else if (kind == "empty") part = Part{ PartKind::Empty };
                        else if (kind == "best") part = Part{ PartKind::BestAmmo };
                        else if (kind == "token") {
                            const auto token = parts[i].at("token").get<std::size_t>();
                            if (token >= choices.size()) throw std::runtime_error("token");
                            part = choices[token];
                        } else throw std::runtime_error("kind");
                    }
                    const auto outfit = DovahHub::JsonRead::Value(request, "outfit", 0u);
                    if (outfit && !OutfitPresent(outfit)) {
                        Reply(false, DovahHub::Ui("That outfit no longer exists."));
                        return;
                    }
                    loadout.outfit = outfit;
                    loadout.temporary = DovahHub::JsonRead::Value(request, "temporary", false);
                    loadout.key = KeyFrom(DovahHub::JsonRead::Value(request, "key", Json()));
                    if (BareKey(loadout.key) && loadout.key.code == static_cast<std::uint32_t>(g_settings.companionHudLook.key)) {
                        Reply(false, DovahHub::Ui("{0} already uses that key.", DovahHub::Ui("Party card")));
                        return;
                    }
                    const std::lock_guard lock{ mutex };
                    error = Put(state, std::move(loadout));
                } else if (action == "remove") {
                    const std::lock_guard lock{ mutex };
                    if (!Remove(state, id)) error = "That loadout no longer exists.";
                } else if (action == "cycleKey") {
                    const auto key = KeyFrom(DovahHub::JsonRead::Value(request, "key", Json()));
                    if (BareKey(key) && key.code == static_cast<std::uint32_t>(g_settings.companionHudLook.key)) {
                        Reply(false, DovahHub::Ui("{0} already uses that key.", DovahHub::Ui("Party card")));
                        return;
                    }
                    const std::lock_guard lock{ mutex };
                    for (const auto& loadout : state.loadouts) {
                        if (key.code && loadout.key.code == key.code && loadout.key.shift == key.shift && loadout.key.ctrl == key.ctrl && loadout.key.alt == key.alt) {
                            error = DovahHub::Ui("{0} already uses that key.", loadout.name);
                            errorTranslated = true;
                        }
                    }
                    if (error.empty()) state.cycleKey = key;
                } else {
                    throw std::runtime_error("action");
                }
                if (error.empty()) SyncWheel();
                Reply(error.empty(), error.empty() ? DovahHub::Ui("Saved with this character. Save your game to keep it.") : errorTranslated ? error : DovahHub::Ui(error));
            } catch (const std::exception&) {
                Reply(false, DovahHub::Ui("That loadout request wasn't understood."));
            }
        }

        // ---- keys and the sheathe ----------------------------------------------------------------------
        bool UsesBareKey(std::uint32_t a_code)
        {
            if (!a_code) return false;
            const std::lock_guard lock{ mutex };
            return ForKey(state, a_code, false, false, false) != 0;
        }

        std::vector<std::uint32_t> BareKeys()
        {
            std::vector<std::uint32_t> keys;
            const std::lock_guard lock{ mutex };
            if (BareKey(state.cycleKey)) keys.push_back(state.cycleKey.code);
            for (const auto& entry : state.loadouts) {
                if (BareKey(entry.key)) keys.push_back(entry.key.code);
            }
            return keys;
        }

        // Game thread, a keyboard press outside menus. True when a loadout took it.
        bool OnKey(std::uint32_t a_code)
        {
            if (!g_saveReady.load() || g_isOpen) return false;
            const auto held = [](int a_vk) { return (GetAsyncKeyState(a_vk) & 0x8000) != 0; };
            Loadout loadout;
            {
                const std::lock_guard lock{ mutex };
                auto id = ForKey(state, a_code, held(VK_SHIFT), held(VK_CONTROL), held(VK_MENU));
                if (!id) return false;
                if (id == UINT32_MAX) id = Next(state, state.last);
                const auto* found = Find(state, id);
                if (!found) return true;
                loadout = *found;
            }
            std::string why;
            const auto result = Start(loadout, "key", [](bool a_ok, const std::string& a_message) {
                if (!a_ok) Hud(a_message);
            }, &why);
            Hud(result == DOVAHHUB_API::Result::Ok ? loadout.name : why);
            return true;
        }

        // Every 300 ms (the wardrobe's poll): a temporary loadout's hands go back on the first sheathe after it.
        void Tick()
        {
            SyncOperationEpoch();
            if (!restore.armed || Working()) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            auto* ui = RE::UI::GetSingleton();
            if (!player || !player->Is3DLoaded() || !g_saveReady.load() || (ui && ui->GameIsPaused())) return;
            const bool drawn = player->AsActorState()->IsWeaponDrawn();
            if (drawn) {
                restore.sawDrawn = true;
                return;
            }
            if (!restore.sawDrawn) return;
            auto previous = restore.previous;
            previous.name = "what you held before";
            std::string why;
            if (Start(previous, "restore", [](bool a_ok, const std::string& a_message) {
                    if (!a_ok) logger::info("DovahHub: loadout restore: {}", a_message);
                }, &why) == DOVAHHUB_API::Result::Ok) {
                restore = {};
            }
        }

        // ---- co-save ------------------------------------------------------------------------------------
        void Save(SKSE::SerializationInterface* a_intfc)
        {
            const std::lock_guard lock{ mutex };
            const auto text = Encode(state);
            if (text.size() > kMaxBytes || !a_intfc->OpenRecord(kRecord, 1) || !a_intfc->WriteRecordData(text.data(), static_cast<std::uint32_t>(text.size()))) {
                logger::error("DovahHub: loadouts co-save write failed");
            }
        }

        void Load(SKSE::SerializationInterface* a_intfc, std::uint32_t a_version, std::uint32_t a_length)
        {
            if (a_version != 1 || a_length > kMaxBytes) return;
            std::string text(a_length, '\0');
            State loaded;
            if (a_intfc->ReadRecordData(text.data(), a_length) != a_length || !Decode(text, loaded)) {
                logger::warn("DovahHub: invalid loadouts co-save record ignored");
                return;
            }
            for (auto& loadout : loaded.loadouts) {
                for (auto& part : loadout.parts) {
                    auto& item = part.item;
                    if (item.unresolved || (part.kind != PartKind::Item && part.kind != PartKind::Spell && part.kind != PartKind::Shout)) continue;
                    const auto resolve = [&](std::uint32_t& a_id) {
                        if (!a_id) return;
                        RE::FormID remapped = 0;
                        if (a_intfc->ResolveFormID(a_id, remapped)) a_id = remapped;
                        else {
                            item.unresolved = true;
                            a_id = 0;
                        }
                    };
                    resolve(item.form);
                    resolve(item.enchantment);
                    resolve(item.uniqueOwner);
                }
            }
            const std::lock_guard lock{ mutex };
            state = std::move(loaded);
            logger::info("DovahHub: loadouts loaded: {}", state.loadouts.size());
        }

        void Revert()
        {
            {
                const std::lock_guard lock{ mutex };
                state = {};
                epoch.fetch_add(1);
            }
            DovahHub::GameThread::Defer([]() {
                SyncOperationEpoch();
                SyncWheel();
            });  // the last character's slices go
        }

        void AfterLoad()
        {
            DovahHub::GameThread::Defer([]() {
                SyncWheel();
                if (g_settings.companionHud && UsesBareKey(g_settings.companionHudLook.key)) {
                    Hud(DovahHub::Ui("{0} already uses that key.", DovahHub::Ui("Loadouts")));
                }
            });
        }

        // ---- the API (game thread) ----------------------------------------------------------------------
        bool IsPlayerKey(const char* a_actor)
        {
            return a_actor && std::string_view(a_actor) == "player";
        }

        DOVAHHUB_API::Result ApiSave(const char* a_actor, const char* a_name, std::uint32_t* a_outId)
        {
            if (a_outId) *a_outId = 0;
            if (!g_saveReady.load()) return DOVAHHUB_API::Result::NoSave;
            if (!IsPlayerKey(a_actor)) return DOVAHHUB_API::Result::NotFound;  // follower loadouts belong to DFC (DHUB-94)
            auto* player = RE::PlayerCharacter::GetSingleton();
            if (!player || !player->Is3DLoaded()) return DOVAHHUB_API::Result::NoSave;
            const std::string name = a_name ? std::string(a_name, strnlen(a_name, kMaxName)) : std::string();
            auto loadout = FromHeld(ReadHeld(player), name);
            std::string error;
            {
                const std::lock_guard lock{ mutex };
                loadout.id = IdByName(state, loadout.name);
                if (const auto* existing = Find(state, loadout.id)) {
                    loadout.key = existing->key;
                    loadout.temporary = existing->temporary;
                    loadout.outfit = existing->outfit;
                }
                error = Put(state, std::move(loadout), a_outId);
            }
            if (!error.empty()) {
                logger::info("DovahHub: SaveLoadout refused: {}", error);
                return DOVAHHUB_API::Result::InvalidArgument;
            }
            SyncWheel();
            SendState();
            return DOVAHHUB_API::Result::Ok;
        }

        DOVAHHUB_API::Result ApiEquip(const char* a_actor, std::uint32_t a_id)
        {
            if (!g_saveReady.load()) return DOVAHHUB_API::Result::NoSave;
            if (!IsPlayerKey(a_actor)) return DOVAHHUB_API::Result::NotFound;
            Loadout loadout;
            {
                const std::lock_guard lock{ mutex };
                const auto* found = Find(state, a_id);
                if (!found) return DOVAHHUB_API::Result::NotFound;
                loadout = *found;
            }
            return Start(loadout, "api", [](bool, const std::string&) {});
        }

        std::string ApiJson(const char* a_actor)
        {
            if (!IsPlayerKey(a_actor)) return R"({"error":"unknown actor"})";
            if (!g_saveReady.load()) return R"({"error":"no save loaded"})";
            const std::lock_guard lock{ mutex };
            Json out = { { "loadouts", Json::array() }, { "last", state.last } };
            for (const auto& loadout : state.loadouts) {
                out["loadouts"].push_back({ { "id", loadout.id }, { "name", loadout.name }, { "temporary", loadout.temporary }, { "key", loadout.key.name },
                                            { "icon", loadout.parts[0].kind == PartKind::Item || loadout.parts[0].kind == PartKind::Spell ? loadout.parts[0].item.form : 0u } });
            }
            return out.dump(-1, ' ', false, Json::error_handler_t::replace);
        }
    }

    void OnWebLoadoutsGet(const char*)
    {
        DovahHub::GameThread::Defer([]() { LoadoutsImpl::SendState(); });
    }

    void OnWebLoadoutChange(const char* a_payload)
    {
        const std::string payload = a_payload ? a_payload : "";
        DovahHub::GameThread::Defer([payload]() { LoadoutsImpl::Change(payload); });
    }
