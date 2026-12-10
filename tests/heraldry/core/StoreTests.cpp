#include <string>
#include <vector>

#include "Harness.h"
#include "core/ArmsStore.h"
#include "core/Json.h"
#include "core/heraldry/Drawn.h"
#include "core/heraldry/Generator.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    Arms Sample(Tincture a_field)
    {
        Arms a;
        a.tinctures = { a_field, Tincture::Argent };
        a.ordinaries = { { OrdinaryType::Bordure, IsMetal(a_field) ? Tincture::Gules : Tincture::Or } };
        a.groups = { { Charge::Wolf, IsMetal(a_field) ? Tincture::Sable : Tincture::Argent, false, 1, Arrangement::Single, Place::Field } };
        Normalise(a);
        return a;
    }
}

TEST("store: set, get and erase")
{
    ArmsStore s;
    CHECK(!s.Get("player"));
    s.Set("player", Sample(Tincture::Azure));
    CHECK(s.Get("player") == Sample(Tincture::Azure));
    s.Set("player", Sample(Tincture::Or));
    CHECK(s.Size() == 1);
    CHECK(s.Get("player") == Sample(Tincture::Or));
    CHECK(s.Erase("player"));
    CHECK(!s.Erase("player"));
    CHECK(s.Size() == 0);
}

TEST("store: co-save round trip")
{
    ArmsStore s;
    Random    r("store");
    s.Set("player", Roll(r, Arms{}, Locks{}));
    s.Set("Skyrim.esm|0x13BAB", Roll(r, Arms{}, Locks{}));
    const auto bytes = s.Write();
    ArmsStore  t;
    std::size_t skipped = 9;
    CHECK(t.Read(bytes, ArmsStore::kFormatVersion, &skipped));
    CHECK(skipped == 0);
    CHECK(t.Size() == 2);
    CHECK(t.Get("player") == s.Get("player"));
    CHECK(t.Get("Skyrim.esm|0x13BAB") == s.Get("Skyrim.esm|0x13BAB"));
}

TEST("store: painted arms (DHR-69) go through the co-save whole, with a follower's bordure and a child's mark")
{
    Arms painted;
    painted.shape = Shape::Kite;
    painted.tinctures = { Tincture::Vert, Tincture::Argent };
    painted.paint.resize(kPaintBytes);
    for (int i = 0; i < kDrawnSide * kDrawnSide; i += 37) SetPaintCell(painted.paint, i, 1 + i % 7);
    Normalise(painted);
    Arms bordured = painted;  // a follower bearing them with a difference
    bordured.ordinaries = { { OrdinaryType::Bordure, Tincture::Or } };
    Arms marked = painted;  // a child, with the mark of their birth order
    marked.cadency = Cadency::Label;
    CHECK(Structure(painted).empty() && Structure(bordured).empty() && Structure(marked).empty());
    ArmsStore s;
    s.Set("player", painted);
    s.Set("Skyrim.esm|0xA2C94", bordured);
    s.Set("Skyrim.esm|0x1A2B4", marked);
    ArmsStore   t;
    std::size_t skipped = 9;
    CHECK(t.Read(s.Write(), ArmsStore::kFormatVersion, &skipped) && skipped == 0 && t.Size() == 3);
    CHECK(t.Get("player") == s.Get("player") && t.Get("player")->paint == painted.paint);
    CHECK(t.Get("Skyrim.esm|0xA2C94") == s.Get("Skyrim.esm|0xA2C94") && t.Get("Skyrim.esm|0x1A2B4") == s.Get("Skyrim.esm|0x1A2B4"));
    for (int i = 0; i < kDrawnSide * kDrawnSide; ++i) CHECK(PaintCell(t.Get("player")->paint, i) == (i % 37 ? 0 : 1 + i % 7));
    // a damaged grid is no arms at all, never a part-painted shield
    auto json = ToJson(painted);
    json.Set("paint", json::Value::Str("0f"));
    CHECK(!FromJson(json));
}

TEST("store: damaged, newer or prototype records load as empty")
{
    ArmsStore s;
    s.Set("player", Sample(Tincture::Azure));
    auto bytes = s.Write();
    bytes.resize(bytes.size() - 3);
    ArmsStore t;
    t.Set("other", Sample(Tincture::Or));
    CHECK(!t.Read(bytes, ArmsStore::kFormatVersion));
    CHECK(t.Size() == 0);
    t.Set("other", Sample(Tincture::Or));
    CHECK(!t.Read(s.Write(), ArmsStore::kFormatVersion + 1));
    CHECK(t.Size() == 0);
    t.Set("other", Sample(Tincture::Or));
    CHECK(t.Read(s.Write(), 1));  // the prototype's format: nothing usable, not an error
    CHECK(t.Size() == 0);
    CHECK(!t.Read({}, ArmsStore::kFormatVersion));
}

TEST("store: the provisional mark (DHR-38) has its own record, and Erase and Clear drop it")
{
    ArmsStore a;
    a.Set("player", heraldry::Arms{});
    a.SetProvisional("player", true);
    CHECK(a.Provisional("player"));
    CHECK(!a.Provisional("Skyrim.esm|0x13BAB"));
    const auto bytes = a.WriteProvisional();
    ArmsStore b;
    CHECK(b.ReadProvisional(bytes, ArmsStore::kProvisionalVersion));
    CHECK(b.Provisional("player"));
    CHECK(!b.ReadProvisional(bytes, ArmsStore::kProvisionalVersion + 1));  // a newer record is refused
    auto damaged = bytes;
    damaged.pop_back();
    ArmsStore c;
    CHECK(!c.ReadProvisional(damaged, ArmsStore::kProvisionalVersion));
    CHECK(!c.Provisional("player"));
    a.SetProvisional("player", false);
    CHECK(!a.Provisional("player"));
    a.SetProvisional("player", true);
    a.Erase("player");
    CHECK(!a.Provisional("player"));
    b.Clear();
    CHECK(!b.Provisional("player"));
}

TEST("store: arms that no longer validate are skipped, the rest kept")
{
    // a whole record whose second entry is arms JSON this version refuses
    std::vector<std::uint8_t> bytes;
    const auto                put32 = [&](std::uint32_t v) { for (int i = 0; i < 4; ++i) bytes.push_back(static_cast<std::uint8_t>(v >> (8 * i))); };
    const auto                putS = [&](const std::string& s) { put32(static_cast<std::uint32_t>(s.size())); bytes.insert(bytes.end(), s.begin(), s.end()); };
    put32(2);
    putS("player");
    putS(ToJson(Sample(Tincture::Azure)).Dump());
    putS("Skyrim.esm|0x1");
    putS(R"({"v":1,"shape":"oval"})");
    ArmsStore   t;
    std::size_t skipped = 0;
    CHECK(t.Read(bytes, ArmsStore::kFormatVersion, &skipped));
    CHECK(skipped == 1);
    CHECK(t.Size() == 1);
    CHECK(t.Get("player") == Sample(Tincture::Azure));
}

TEST("store: GetArmsJson is the model with its blazon and code")
{
    const auto json = json::Parse(ArmsJson(Sample(Tincture::Azure)));
    CHECK(json.has_value());
    CHECK((*json)["blazon"].AsString() == "Azure, a wolf's head erased argent, a bordure Or");
    CHECK((*json)["code"].AsString().starts_with("DH2-"));
    CHECK(FromJson(*json) == Sample(Tincture::Azure));
}

TEST("json: top-level string values only")
{
    const std::string json = R"({"nested":{"actor":"no"},"list":["actor"],"actor":"player","svg":"<svg a=\"1\">\n</svg>","n":3})";
    CHECK(JsonString(json, "actor") == "player");
    CHECK(JsonString(json, "svg") == "<svg a=\"1\">\n</svg>");
    CHECK(!JsonString(json, "n"));
    CHECK(!JsonString(json, "missing"));
    CHECK(!JsonString(R"({"t":"unterminated)", "t"));
}
