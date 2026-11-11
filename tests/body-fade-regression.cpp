#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include <cstdint>
#include <iostream>
#include <vector>

namespace RE {
struct NiAVObject {
    enum class Flag : std::uint32_t { kHidden = 1, kPreProcessedNode = 1 << 12, kIgnoreFade = 1 << 15, kNotVisible = 1 << 20, kOther = 1 << 23 };
    struct Flags {
        std::uint32_t value = 0;
        void set(Flag flag) { value |= static_cast<std::uint32_t>(flag); }
        void reset(Flag flag) { value &= ~static_cast<std::uint32_t>(flag); }
        bool all(Flag flag) const { return (value & static_cast<std::uint32_t>(flag)) != 0; }
    } flags;
    float fadeAmount = 1;
    Flags& GetFlags() { return flags; }
};
struct BSFadeNode : NiAVObject {
    struct Runtime { float currentFade = 0; } runtime;
    Runtime& GetRuntimeData() { return runtime; }
};
}

#include "body-fade-production.inc"

// Model of the observed AE 1.6.1170 BSFadeNode::OnVisible early branch:
// IgnoreFade + both fades 1 bypasses its later distance calculation.
bool DrawAfterCull(RE::BSFadeNode& node, float distanceResult) {
    if (!(node.flags.all(RE::NiAVObject::Flag::kIgnoreFade) &&
        node.fadeAmount == 1 && node.runtime.currentFade == 1)) {
        node.runtime.currentFade = distanceResult;
    }
    return !node.flags.all(RE::NiAVObject::Flag::kHidden) && node.fadeAmount != 0 && node.runtime.currentFade > 0;
}

// Observed BSCullingProcess::Process1 cache branch precedes OnVisible.
bool CullInMenu(RE::BSFadeNode& node, bool inMenuFrustum) {
    if (node.flags.all(RE::NiAVObject::Flag::kHidden)) return false;
    if (node.flags.all(RE::NiAVObject::Flag::kPreProcessedNode)) {
        if (node.flags.all(RE::NiAVObject::Flag::kNotVisible)) return false;
    } else if (!inMenuFrustum) return false;
    return DrawAfterCull(node, 0);
}

int main() {
    RE::BSFadeNode old, copy, nested, hidden, live;
    old.runtime.currentFade = 1;
    CHECK(!DrawAfterCull(old, 0)); // Previous pre/post-Update-only hold is too early.
    copy.fadeAmount = 0;
    copy.flags.set(RE::NiAVObject::Flag::kOther);
    hidden.flags.set(RE::NiAVObject::Flag::kHidden);
    const auto liveFlags = live.flags.value;
    HoldPreviewFades({ &copy, nullptr, &nested, &hidden });
    CHECK(DrawAfterCull(copy, 0) && DrawAfterCull(nested, 0));
    CHECK(copy.flags.all(RE::NiAVObject::Flag::kOther));
    CHECK(!DrawAfterCull(hidden, 0)); // Intentional culls are not cleared.
    CHECK(live.flags.value == liveFlags && live.runtime.currentFade == 0);
    copy.fadeAmount = 0.25f; copy.runtime.currentFade = 0.3f;
    copy.flags.value &= ~static_cast<std::uint32_t>(RE::NiAVObject::Flag::kIgnoreFade);
    HoldPreviewFades({ &copy }); // Reassert after a copied controller's changes.
    CHECK(DrawAfterCull(copy, 0));
    const auto flags = copy.flags.value;
    HoldPreviewFades({ &copy });
    CHECK(flags == copy.flags.value);
    HoldPreviewFades({});
    RE::BSFadeNode cached, source;
    cached.flags.set(RE::NiAVObject::Flag::kPreProcessedNode);
    cached.flags.set(RE::NiAVObject::Flag::kNotVisible);
    cached.flags.set(RE::NiAVObject::Flag::kOther);
    source.flags = cached.flags;
    const auto sourceFlags = source.flags.value;
    HoldPreviewFades({ &cached });
    CHECK(!CullInMenu(cached, true));  // the old build still rejected this before the fade fix
    ClearPreviewCullCache(cached);
    CHECK(CullInMenu(cached, true));
    CHECK(cached.flags.all(RE::NiAVObject::Flag::kNotVisible));
    CHECK(cached.flags.all(RE::NiAVObject::Flag::kOther));
    CHECK(source.flags.value == sourceFlags);
    CHECK(!CullInMenu(cached, false)); // A fresh frustum test is not AlwaysDraw.
    cached.flags.set(RE::NiAVObject::Flag::kHidden);
    ClearPreviewCullCache(cached);
    CHECK(!CullInMenu(cached, true)); // Hidden clothing/effects still stay hidden.
    const auto cachedFlags = cached.flags.value;
    ClearPreviewCullCache(cached);
    CHECK(cached.flags.value == cachedFlags);
    std::cout << "PASS copied world-cull cache: late-fade-only failure, fresh menu frustum, hidden/NotVisible/other flag preservation, source immutability\n";
    std::cout << "PASS copied preview fade: late cull bypass, both fade values, nested nodes, hidden/other flags, source immutability, controller reassertion\n";
}
