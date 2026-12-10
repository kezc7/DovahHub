#include <string>

#include "Harness.h"
#include "core/Json.h"
#include "core/heraldry/Arms.h"

using namespace dovah;
using namespace dovah::heraldry;

namespace
{
    Arms Plain(Tincture a_field)
    {
        Arms a;
        a.tinctures = { a_field, Tincture::Argent };
        Normalise(a);
        return a;
    }

    bool Has(const std::vector<std::string>& a_list, std::string_view a_code)
    {
        for (const auto& s : a_list)
            if (s == a_code) return true;
        return false;
    }
}

TEST("json: parses and dumps objects, arrays, strings and numbers")
{
    const auto v = json::Parse(R"( {"b":[1,2.5,-3e2,true,false,null],"a":"x\"yé😀","c":{}} )");
    CHECK(v.has_value());
    CHECK((*v)["a"].AsString() == "x\"y\xc3\xa9\xf0\x9f\x98\x80");
    CHECK((*v)["b"].Size() == 6);
    CHECK((*v)["b"][1].AsNumber() == 2.5);
    CHECK((*v)["b"][2].AsNumber() == -300);
    CHECK((*v)["b"][3].AsBool());
    CHECK((*v)["b"][5].IsNull());
    CHECK((*v)["missing"]["deeper"].IsNull());
    CHECK(v->Dump() == R"({"a":"x\"y)" "\xc3\xa9\xf0\x9f\x98\x80" R"(","b":[1,2.5,-300,true,false,null],"c":{}})");
}

TEST("json: refuses broken text")
{
    CHECK(!json::Parse(""));
    CHECK(!json::Parse("{"));
    CHECK(!json::Parse(R"({"a":1,})"));
    CHECK(!json::Parse(R"({"a" 1})"));
    CHECK(!json::Parse("[1] trailing"));
    CHECK(!json::Parse("\"bad \\q escape\""));
    CHECK(!json::Parse("\"control\x01char\""));
    CHECK(!json::Parse("01x"));
    std::string deep(100, '[');
    deep += std::string(100, ']');
    CHECK(!json::Parse(deep));
}

TEST("json: copies don't share changes")
{
    auto a = json::Value::Arr();
    a.Push(json::Value::Num(1));
    auto b = a;
    b.Push(json::Value::Num(2));
    CHECK(a.Size() == 1);
    CHECK(b.Size() == 2);
}

TEST("arms: names round-trip for every table")
{
    for (int i = 0; i < static_cast<int>(Charge::kCount); ++i) CHECK(FromName<Charge>(Name(static_cast<Charge>(i))) == static_cast<Charge>(i));
    for (int i = 0; i < static_cast<int>(Division::kCount); ++i) CHECK(FromName<Division>(Name(static_cast<Division>(i))) == static_cast<Division>(i));
    for (int i = 0; i < static_cast<int>(OrdinaryType::kCount); ++i) CHECK(FromName<OrdinaryType>(Name(static_cast<OrdinaryType>(i))) == static_cast<OrdinaryType>(i));
    CHECK(!FromName<Charge>("unicorn"));
    CHECK(Name(Charge::SabreCat) == "sabreCat");
}

TEST("arms: JSON round trip, as DESIGN.md §4 writes it")
{
    Arms a = Plain(Tincture::Azure);
    a.shape = Shape::Kite;
    a.ordinaries = { { OrdinaryType::Chevron, Tincture::Or }, { OrdinaryType::Chief, Tincture::Argent }, { OrdinaryType::Bordure, Tincture::Or } };
    a.groups = { { Charge::Wolf, Tincture::Argent, false, 3, Arrangement::Single, Place::Field }, { Charge::Crown, Tincture::Gules, false, 3, Arrangement::InFess, Place::OnChief } };
    const auto text = ToJson(a).Dump();
    CHECK(text.find(R"("field":{"division":"plain","line":"straight","tinctures":["azure"]})") != std::string::npos);
    CHECK(text.find(R"({"arrangement":"single","count":3,"id":"wolf","place":"field","tincture":"argent"})") != std::string::npos);
    std::string why;
    const auto back = FromJson(text, &why);
    CHECK(back.has_value());
    CHECK(back && *back == a);
}

TEST("arms: JSON refuses unknown parts and malformed arms")
{
    std::string why;
    CHECK(!FromJson(R"({"v":2,"shape":"heater","field":{"division":"plain","tinctures":["or"]}})", &why));
    CHECK(why == "unknown version");
    CHECK(!FromJson(R"({"v":1,"shape":"oval","field":{"division":"plain","tinctures":["or"]}})"));
    CHECK(!FromJson(R"({"v":1,"shape":"heater","field":{"division":"perPale","tinctures":["or"]}})"));
    // a line where none can go is dropped (DHR-33: the page may keep one while the division changes); a made-up one isn't
    CHECK(FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","line":"wavy","tinctures":["or"]}})")->line == Line::Straight);
    CHECK(!FromJson(R"({"v":1,"shape":"heater","field":{"division":"perPale","line":"curly","tinctures":["or","gules"]}})", &why));
    CHECK(why == "unknown line");
    CHECK(!FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["or"]},"charges":[{"id":"wolf","tincture":"gules","count":2,"place":"field"}]})", &why));
    CHECK(why == "malformed: count");
    CHECK(!FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["or"]},"charges":[{"id":"wolf","tincture":"gules","count":1,"place":"onChief"}]})", &why));
    CHECK(why == "malformed: on-chief-without-chief");
    CHECK(!FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["or"]},"ordinaries":[{"type":"fess","tincture":"gules"},{"type":"pale","tincture":"gules"}]})", &why));
    CHECK(why == "malformed: two-main-ordinaries");
    // unknown extra keys are ignored
    CHECK(FromJson(R"({"v":1,"shape":"heater","field":{"division":"plain","tinctures":["or"]},"finish":"painted"})").has_value());
}

TEST("arms: the rule of tincture catches each kind of break")
{
    Arms a = Plain(Tincture::Azure);
    a.groups = { { Charge::Wolf, Tincture::Argent, false, 1, Arrangement::Single, Place::Field } };
    CHECK(Problems(a).empty());
    a.groups[0].tincture = Tincture::Gules;
    CHECK(Has(Problems(a), "charges-on-field"));

    Arms d = Plain(Tincture::Or);
    d.division = Division::PerPale;
    d.tinctures = { Tincture::Or, Tincture::Argent };
    CHECK(Has(Problems(d), "field-same-class"));
    d.tinctures = { Tincture::Or, Tincture::Azure };
    d.ordinaries = { { OrdinaryType::Fess, Tincture::Azure } };
    CHECK(Has(Problems(d), "ordinary-on-field:fess"));
    d.ordinaries = { { OrdinaryType::Fess, Tincture::Gules } };
    d.groups = { { Charge::Sun, Tincture::Argent, true, 3, Arrangement::Single, Place::Field } };
    CHECK(Problems(d).empty());
    CHECK(Structure(d).empty());

    Arms c = Plain(Tincture::Vert);
    c.ordinaries = { { OrdinaryType::Chief, Tincture::Or }, { OrdinaryType::Bordure, Tincture::Or } };
    c.groups = { { Charge::Crown, Tincture::Argent, false, 3, Arrangement::InFess, Place::OnChief } };
    CHECK(Has(Problems(c), "charges-on-chief"));
    CHECK(Has(Problems(c), "bordure-on-chief"));
}

TEST("arms: counts follow the main ordinary or the arrangement")
{
    CHECK(CountAround(OrdinaryType::Chevron) == 3);
    CHECK(CountAround(OrdinaryType::Saltire) == 4);
    CHECK(CountOf(Arrangement::ThreeTwoAndOne) == 3);
    Arms a = Plain(Tincture::Gules);
    a.ordinaries = { { OrdinaryType::Bend, Tincture::Or } };
    a.groups = { { Charge::Sword, Tincture::Or, false, 2, Arrangement::Single, Place::Field } };
    CHECK(Structure(a).empty());
    a.groups[0].count = 3;
    CHECK(Has(Structure(a), "count"));
}
