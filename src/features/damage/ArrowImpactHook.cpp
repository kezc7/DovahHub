#include "pch.h"
#include "ArrowImpactHook.h"

#include "CombatCapture.h"
#include "GameThread.h"
#include "core/Location.h"

#include <atomic>

namespace dovah
{
    namespace
    {
        // 0xBE on VR. 43710 is ArrowProjectile's override on 1.6.1170.
        constexpr std::size_t kAddImpactSlot = 0xBD;
        constexpr std::uint64_t kExpectedTargetId = 43710;

        constexpr std::uint32_t kMaxLoggedImpacts = 2000;
        std::atomic<std::uint32_t> g_sequence{ 0 };

        [[nodiscard]] std::uintptr_t ModuleOffset(std::uintptr_t address) noexcept
        {
            const auto base = REL::Module::get().base();
            return address >= base ? address - base : address;
        }

        [[nodiscard]] std::uint32_t FormIDOf(const RE::TESForm* form) noexcept
        {
            return form ? form->GetFormID() : 0;
        }

        [[nodiscard]] std::uint32_t FormIDOf(RE::ObjectRefHandle handle) noexcept
        {
            const auto ref = handle.get();
            return ref ? ref->GetFormID() : 0;
        }

        [[nodiscard]] std::string_view NodeName(const RE::NiAVObject* node) noexcept
        {
            return node && node->name.c_str() ? std::string_view(node->name.c_str()) : std::string_view("<none>");
        }

        [[nodiscard]] std::size_t ImpactCount(RE::ArrowProjectile* projectile) noexcept
        {
            std::size_t count = 0;
            for ([[maybe_unused]] auto* impact : projectile->GetProjectileRuntimeData().impacts) {
                if (++count > 64) break;
            }
            return count;
        }

        // Player arrows into actors only. colObj->sceneObject is garbage on AE,
        // damageRootNode is the one that works.
        void RecordLocation(RE::ArrowProjectile* projectile, RE::TESObjectREFR* ref,
                            const RE::Projectile::ImpactData* impact) noexcept
        {
            if (!projectile || !impact || !ref || !ref->Is(RE::FormType::ActorCharacter)) return;
            auto* player = RE::PlayerCharacter::GetSingleton();
            const auto shooter = projectile->GetProjectileRuntimeData().shooter.get();
            if (!player || shooter.get() != player) return;
            const auto part = core::ClassifyBodyPart(NodeName(impact->damageRootNode));
            CombatCapture::GetSingleton().OnArrowImpact(ref->GetFormID(), player->GetFormID(), part);
        }

        void LogImpact(std::uint32_t sequence, RE::ArrowProjectile* projectile, RE::TESObjectREFR* ref,
                       const RE::NiPoint3& targetLoc, const RE::NiPoint3& velocity, RE::hkpCollidable* collidable,
                       std::int32_t arg6, std::uint32_t arg7, std::size_t before, const RE::Projectile::ImpactData* result) noexcept
        {
            // BSSimpleList's const iterator doesn't compile in this CommonLib
            auto& runtime = projectile->GetProjectileRuntimeData();
            const RE::Projectile::ImpactData* first = nullptr;
            const RE::Projectile::ImpactData* last = nullptr;
            std::size_t after = 0;
            for (auto* impact : runtime.impacts) {
                if (!impact) continue;
                if (!first) first = impact;
                last = impact;
                if (++after > 64) break;
            }

            SKSE::log::info(
                "DovahDamage probe: AddImpact #{} projectile={:08X} base={:08X} shooter={:08X} ref={:08X} refIsActor={} "
                "targetLoc=({:.1f},{:.1f},{:.1f}) speed={:.1f} collidable={} arg6={} arg7={:#x} impacts {}->{} "
                "returned={} returnedIsFirst={} returnedIsLast={}",
                sequence, projectile->GetFormID(), FormIDOf(projectile->GetBaseObject()), FormIDOf(runtime.shooter),
                FormIDOf(ref), ref && ref->Is(RE::FormType::ActorCharacter), targetLoc.x, targetLoc.y, targetLoc.z,
                velocity.Length(), collidable != nullptr, arg6, arg7, before, after, result != nullptr,
                result && result == first, result && result == last);

            const auto logEntry = [sequence](std::string_view which, const RE::Projectile::ImpactData* impact) {
                if (!impact) return;
                const auto root = NodeName(impact->damageRootNode);
                SKSE::log::info(
                    "DovahDamage probe:   #{} {} collidee={:08X} colObj={} damageRoot=\"{}\" part={} rootType={} layer={} "
                    "material={:08X} result={}",
                    sequence, which, FormIDOf(impact->collidee), impact->colObj != nullptr, root,
                    core::BodyPartLabel(core::ClassifyBodyPart(root)), impact->damageRootNodeType,
                    impact->collidedLayer.underlying(), FormIDOf(impact->material), static_cast<std::int32_t>(impact->impactResult));
            };
            logEntry("first", first);
            if (last != first) logEntry("last", last);
        }
    }

    RE::Projectile::ImpactData* ArrowImpactHook::Thunk(RE::ArrowProjectile* projectile, RE::TESObjectREFR* ref,
                                                       const RE::NiPoint3& targetLoc, const RE::NiPoint3& velocity,
                                                       RE::hkpCollidable* collidable, std::int32_t arg6,
                                                       std::uint32_t arg7) noexcept
    {
        std::uint32_t sequence = 0;
        bool log = false;
        std::size_t before = 0;
        if (ProbeLogging && projectile) {
            sequence = g_sequence.fetch_add(1, std::memory_order_relaxed);
            log = sequence < kMaxLoggedImpacts;
            if (sequence == kMaxLoggedImpacts) {
                SKSE::log::info("DovahDamage probe: impact log limit {} reached; further impacts not logged", kMaxLoggedImpacts);
            }
            if (log) before = ImpactCount(projectile);
        }

        auto* const result = Original ? Original(projectile, ref, targetLoc, velocity, collidable, arg6, arg7) : nullptr;

        // the game's own call: the impact is read here and queued for the game thread
        if (!game_thread::OnIt()) game_thread::WarnOff("the ArrowProjectile::AddImpact hook");
        if (RecordLocations) RecordLocation(projectile, ref, result);
        if (log) LogImpact(sequence, projectile, ref, targetLoc, velocity, collidable, arg6, arg7, before, result);
        return result;
    }

    void ArrowImpactHook::Install(bool recordLocations, bool probeLogging) noexcept
    {
        if (Installed || (!recordLocations && !probeLogging)) return;
        RecordLocations = recordLocations;
        ProbeLogging = probeLogging;
        REL::Relocation<std::uintptr_t> table{ RE::ArrowProjectile::VTABLE[0] };
        const auto current = *reinterpret_cast<const std::uintptr_t*>(table.address() + kAddImpactSlot * sizeof(std::uintptr_t));
        const auto expected = REL::ID(kExpectedTargetId).address();
        if (current != expected) {
            // probably another plugin hooked it first, chaining is still fine
            SKSE::log::warn("DovahDamage: ArrowProjectile slot {:#x} points to +{:#x}, expected ID {} at +{:#x}",
                            kAddImpactSlot, ModuleOffset(current), kExpectedTargetId, ModuleOffset(expected));
        }
        Original = reinterpret_cast<Function>(table.write_vfunc(kAddImpactSlot, Thunk));
        Installed = Original != nullptr;
        SKSE::log::info("DovahDamage: ArrowProjectile::AddImpact hook {} (original +{:#x}, locations {}, probe log {})",
                        Installed ? "installed" : "not installed", ModuleOffset(reinterpret_cast<std::uintptr_t>(Original)),
                        recordLocations, probeLogging);
    }
}
