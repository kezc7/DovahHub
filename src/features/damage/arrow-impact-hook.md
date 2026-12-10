# Arrow impact hook: evidence note (Skyrim AE 1.6.1170)

Status (2026-10-23): **hit location is used for display only** in build 0.1.11 and later (`src/ArrowImpactHook.cpp`, `bShowLocationLabels`), based on E1, E5 and E6. The hook returns the original's `ImpactData*`, reads only `damageRootNode` from it, records the player's arrow hits into a 64-entry table, and pairs each with the player's next damage on that target within 150 ms. Labels have not yet been confirmed in game (`TESTING.md` item 23).

**Changing damage (candidate B) is still unverified,** and nothing changes damage. The "Required before use" section below still applies to B2.

Goal for a locational-damage feature:

1. know which body part an arrow hit;
2. have a point where damage can be changed before it is applied.

## Environment examined

| Item | Value |
|---|---|
| Executable | `SkyrimSE.exe` 1.6.1170, 37,157,144 bytes, MD5 `7a44a52dfc92d78f934c4d12ed92f494` (from the crash log header) |
| Address Library | `versionlib-1-6-1170-0.bin`, format 2, 428,461 IDs, image base `0x140000000` |
| SDK | `lib/commonlibsse-ng` checkout used by this repository |
| Tool | `tools/addrlib_probe.py` (read-only; decodes the Address Library with the same algorithm as `REL::IDDatabase::unpack_file`) |

Offsets below are RVAs (relative to the image base).

## Evidence

### E1. `ArrowProjectile` overrides `AddImpact` (static, `.rdata`)

CommonLib declares `Projectile::AddImpact` as virtual slot `0xBD` on SE/AE (`0xBE` on VR; see `RelocateVirtual(0xBD, 0xBE, …)` in `src/RE/P/Projectile.cpp`). Reading slot `0xBD` from each vtable in the 1.6.1170 executable:

| Class | Vtable AE ID | Vtable RVA | Slot `0xBD` target | Target AE ID |
|---|---|---|---|---|
| `Projectile` | 210006 | `0x18c4470` | `0x7eb760` | 44203 |
| `ArrowProjectile` | 209891 | `0x18bdca8` | `0x7c97a0` | **43710** |
| `MissileProjectile` | 209980 | `0x18c28b8` | `0x7e0380` | 44041 |

`ArrowProjectile` has its own implementation, distinct from the base class and from spell projectiles. Crossbow bolts use `ArrowProjectile` as well, though that is not shown here.

CommonLib signature:

```cpp
void AddImpact(TESObjectREFR* a_ref, const NiPoint3& a_targetLoc, const NiPoint3& a_velocity,
               hkpCollidable* a_collidable, std::int32_t a_arg6, std::uint32_t a_arg7);
```

**This return type is wrong on 1.6.1170: it returns `Projectile::ImpactData*` (E5).**

`Projectile::ImpactData` (size `0x50`) carries `collidee` (`ObjectRefHandle`), `colObj` (`NiPointer<bhkCollisionObject>`, whose `sceneObject` is the struck node), `damageRootNode`, `material` and `collidedLayer`. Impacts are kept in `GetProjectileRuntimeData().impacts`.

### E2. `HandleHealthDamage` is one function for all actor classes (static, `.rdata`)

Slot `0x104` in the `Actor` (207511), `Character` (207886) and `PlayerCharacter` (208040) vtables all point to `0x6b9950` (AE ID 38606). DovahDamage patches three table entries, but they wrap the same function, so each saved original is identical.

### E3. `HandleHealthDamage` is called from inside the actor-value change (runtime stack)

`crash-2026-10-22-10-35-23.log` (CrashLogger, this machine, an older DovahDamage build) records this call chain, innermost last:

```
MagicTarget::DispelEffect        34505 +0xDB
<unnamed>                        34092 +0x5F1
<unnamed>                        35085 +0x7A  -> 35084 +0xC7 -> 35086 +0x2D1
ActorValueExtension.dll          ModActorValueHook::thunk
<unnamed, actor-value change>    38468 +0x1D3
DovahDamage.dll                  ActorDamageHook::Thunk   (HandleHealthDamage, 38606)
```

This shows that `HandleHealthDamage` runs inside the actor-value modification path, reached from a magic effect in this case. It is a call-out from the health change, so **changing its `a_damage` argument is not evidence of changing the damage applied.** It is not a damage-change point.

### E4. Code cannot be traced statically from the on-disk executable

The executable has a `.bind` section, and the bytes at `HitData::Populate` (44001, `0x7daff0`) are high-entropy (`a9 cc f5 ca 48 56 …`). Scanning the whole `.text` section found only 17 `call`/`jmp rel32` instructions that land on any Address Library function start. The code section is encrypted on disk by the Steam wrapper, so call-graph questions need the decrypted code in memory or an unpacked copy. Vtable reads (E1, E2) are unaffected because `.rdata` is not encrypted.

### E5. First in-game probe run: `AddImpact` returns `ImpactData*`, and the location is readable (runtime, 2026-10-23)

Build 0.1.7 with `bArrowImpactProbe = true`, on the user's load order. One player headshot on actor `000C5680` with a bow logged:

```
[tid 57424] AddImpact #0 projectile=FF008C3E base=0003BE19 shooter=00000014 ref=000C5680 refIsActor=true
            targetLoc=(781.8,6126.9,-1285.8) speed=1.0 collidable=true arg6=0 arg7=0x72eff500 impacts 0->1
[tid 57424]   #0 first collidee=000C5680 node="<garbage>" damageRoot="NPC Head [Head]" rootType=-1 layer=8 material=00012F3F result=0
```

The game then crashed (`crash-2026-10-23-13-03-22.log`) on the same thread, at `44204+0x3A6`, `mov byte ptr [r13+0x48], 0x01`, writing to `0x49`. Call stack, innermost first: 44204 ← 44199 ← 44197 ← 44027 ← 43704 (arrow update). It passed through the EldenParry, ChocolatePoise, CoreImpactFramework and valhallaCombat arrow-collision hooks.

Conclusions:

* **`AddImpact` returns `ImpactData*` on 1.6.1170.** CommonLib declares it as `void`. The caller (44204) writes `ImpactData::unk48` (`+0x48`) through the return value, and the 0.1.7 probe returned a stale `RAX` (`1`). Any hook on this slot must return the original's result. Fixed in 0.1.9, which also logs whether the returned pointer is the first or last list entry.
* **`damageRootNode` gives the body part.** For a headshot it named `NPC Head [Head]`. The original appends to `impacts` before returning (0 → 1), and in this case it ran on a worker thread (57424), not the main thread.
* **`colObj->sceneObject` is not safe to read** with this checkout's `ImpactData` layout; the name came out as garbage. 0.1.9 no longer dereferences it.
* **The damage sign is settled:** `HandleHealthDamage` received negative values (`-310.76`, `-40`, `-18.608`), on several threads (58688, 59324, 20988). The magnitude handling and the capture lock are both needed.

Still open after E5: whether `AddImpact` comes before `HandleHealthDamage` for the same arrow (the crash happened first), body parts other than the head, and crossbows.

### E6. Second probe run: ordering and body parts (runtime, 2026-10-23, build 0.1.10)

Probe on, about 50 minutes of play, no crash. Of 1,491 log lines, 13 were player arrow impacts and 1,458 were `HandleHealthDamage`. Each impact was matched to the damage lines for the same target within ±1 s:

| # | Impact tid | Target | `damageRoot` | Player damage after impact (ms, tid, raw) |
|---|---|---|---|---|
| 0 | 22568 | `0007AAC0` (mudcrab) | `Mcrab_Body` | +22, 23112, −110.4 |
| 2 | 58924 | `00031768` | `NPC Spine1 [Spn1]` | none within 1 s |
| 3 | 53360 | `FEB23848` | `NPC Spine2 [Spn2]` | +24, 22568, −39.2 |
| 4 | 58924 | `000B0F5A` | `NPC Spine2 [Spn2]` | +20, 58924, −76.0 |
| 5 | 58732 | `000B0F5A` | `NPC Spine1 [Spn1]` | +20, 58924, −58.1 |
| 6 | 53360 | `000B0F5A` | `OBJECT ROOT` | +18, 60508, −58.1 |
| 8 | 58732 | `000B0F5A` | `NPC R Calf [RClf]` | +31, 60508, −55.4 |
| 10 | 60508 | `000B0F5A` | `OBJECT ROOT` | +23, 53360, −54.6 |
| 11 | 60508 | `000B0F5A` | `NPC R Thigh [RThg]` | +24, 58924, −45.4 |
| 12 | 53360 | `000B0F5A` | `NPC R Thigh [RThg]` | +29, 53360, −39.4 |

Impacts 1, 7 and 9 hit non-actors (`ref` null or a static, layers 17 and 1, `damageRoot="<none>"`).

Conclusions:

* **Ordering:** in every matched case `AddImpact` came **18–31 ms before** the player's `HandleHealthDamage` on the same target, with `attacker=00000014`. So an impact record can be attached to the damage that follows it.
* **Threads:** the impact and its damage usually ran on **different worker threads**, and seven threads appeared in total. Matching must use the target, the shooter and a short time window under a lock, never thread-local state.
* **Body parts:** `damageRootNode` names skeleton nodes (spine, thigh, calf, and the head in E5) and creature roots (`Mcrab_Body`). It sometimes reports `OBJECT ROOT` (2 of 10 actor hits), which must be treated as **Unknown**, not as the torso.
* **Return value:** in all 13 impacts the returned pointer was the first and only list entry (`impacts 0->1`), consistent with E5.
* **Unexplained:** impact 2 had no player damage within 1 s. It may have been blocked, absorbed, or hit a dead or essential target. A display feature must tolerate an impact with no damage, and the reverse.

Not yet seen: arms, crossbows, the player being hit, shields, dragons.

## Candidates

### A. Hit location: `ArrowProjectile::AddImpact` (vtable 209891 slot `0xBD`, expected target ID 43710)

Proposed use: call the original first, then read the newest `ImpactData` from `impacts` and record `{shooter handle, collidee handle, node name from colObj->sceneObject, timestamp}` in a small bounded table keyed by target handle.

Safe failure path: before patching, compare the slot's current target with `REL::ID(43710).address()`. If they differ (another plugin already hooked it, or the layout is different), log the actual value, chain normally and treat the location as `Unknown`.

Unverified:

* whether the original appends to `impacts` before returning;
* the meaning of `a_arg6` and `a_arg7`;
* whether it runs before or after damage is applied, and on which thread;
* behaviour for shield hits, ragdolls, and arrows that pass through or deflect.

### B. Damage change

**B1. Extra-damage model (no new damage hook).** In the verified `HandleHealthDamage` path, when a fresh location record matches the target and attacker, apply the extra `(m − 1) × damage` through the public actor-value API, with a re-entrancy guard.

* For: uses only the verified path and a public API.
* Against: it can only add damage. Reductions, deflection and full blocks cannot be done, because the first damage has already landed, possibly killing the target. Kill credit for the extra damage also needs checking.

**B2. Scale the projectile `HitData` before it is applied.** This is the proper approach. `HitData::Populate` (42832/44001) exists in CommonLib, but nothing here shows that arrow hits go through it (E4 prevented tracing). This needs runtime evidence before it can be considered.

## Required before use

1. **Log-only probe.** A build that hooks `ArrowProjectile::AddImpact`, changes nothing, and logs projectile form, shooter, collidee, node name, impact count, thread ID and a timestamp next to the existing `HandleHealthDamage` debug line. Expected: an `AddImpact` line before the matching `HandleHealthDamage` line, on the same thread, for every arrow that damages an actor.

   *Built, not yet run in game:* `src/ArrowImpactProbe.cpp`, enabled by `bArrowImpactProbe = true` under `[Debug]` (default off; read once at data load). It checks the slot target against ID 43710 and logs a warning on a mismatch, but still chains. It calls the original first and then only reads. Both ends of `impacts` are logged because the list order is unknown, and logging stops after 2,000 impacts. Every log line carries `[tid N]`, and `HandleHealthDamage` lines are logged while the probe is on. The procedure is `TESTING.md` item 22. Paste the resulting log excerpts into this section.
2. **Damage-site trace (for B2).** With the game running, attach a debugger (the code is decrypted in memory). Break on `HandleHealthDamage` (`base + 0x6b9950`) while an arrow hits an NPC, and record the full call stack. Then break on `base + 0x7daff0` during the same kind of hit to see whether `HitData::Populate` is involved, and record its caller and call offset.
3. **Record here.** Add the stacks, offsets, thread observations, and the order of events relative to the health change.
4. **Manual tests** in `TESTING.md`: bow and crossbow on an NPC's head, torso and limbs; arrow into a raised shield; arrow into a dragon in flight; arrow at the player; a 30-NPC battle with archers; save and load with arrows in flight.

Until steps 1–3 show the ordering, location data must stay `Unknown`, as with every other unverified attribution in this project.
