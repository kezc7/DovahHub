// DHUB-93: DovahIcons ids for a loadout's wheel slice (src/IconKey.h), against SHA-1's standard vectors and the ids
// DovahWheel c36f651's tests/icon_tests.cpp checks (ids the DovahIcons library computed). Never Skyrim proof.
// Build: xmake build dhub-test-icon-key (runs it).
#include <cstdlib>
#include <iostream>
// Always on, whatever the build defines: a failed check prints its line and exits 1.
#define CHECK(x) do { if (!(x)) { std::cerr << "FAILED line " << __LINE__ << ": " #x << std::endl; std::exit(1); } } while (0)
#include "IconKey.h"

using namespace DovahHub::IconKey;

int main()
{
    CHECK(Sha1Hex("") == "da39a3ee5e6b4b0d3255bfef95601890afd80709");
    CHECK(Sha1Hex("abc") == "a9993e364706816aba3e25717850c26c9cd0d89d");
    CHECK(Sha1Hex("abcdbcdecdefdefgefghfghighijhijkijkljklmklmnlmnomnopnopq") == "84983e441c3bd26ebaae4aa1f95129e5e54670f1");
    CHECK(Sha1Hex(std::string(1000000, 'a')) == "34aa973cd4c4daa4f61eeb2bdbad27316534016f");
    std::cout << "PASS SHA-1 against its standard vectors" << std::endl;

    const auto alt = [](std::string shape, std::array<std::string, 8> textures) { return AltTexture{ std::move(shape), true, std::move(textures) }; };
    CHECK(VariantId("plants\\gourd01.nif", {}) == "abb1559bb53d");
    CHECK(VariantId("weapons\\ebony\\ebonydagger.nif", { alt("ebonydagger:0", { "weapons\\nettlebane\\nettlebane.dds", "weapons\\nettlebane\\nettlebane_n.dds",
                                                                               "weapons\\nettlebane\\nettlebane_m.dds", "", "", "cubemaps\\shinybright_e.dds", "", "" }) }) == "e0eb5e1d2b7b");
    CHECK(VariantId("clothes\\mageapprentice\\mageapprobesgnd.nif",
                    { alt("robegnd:1", { "clothes\\mageapprentice\\m\\robe_variant2.dds", "clothes\\mageapprentice\\m\\robe_n.dds", "", "", "", "", "", "" }),
                      alt("robegnd:0", { "clothes\\mageapprentice\\m\\robe_variant2.dds", "clothes\\mageapprentice\\m\\robe_n.dds", "", "", "", "", "", "" }) }) == "08794e97a456");
    CHECK(VariantId("Weapons/X.NIF", { alt("B", { "z.dds", "", "", "", "", "", "", "" }), alt("a", { "y.dds", "", "", "", "", "", "", "" }) }) == "417dd6431b5c");
    CHECK(VariantText("weapons\\x.nif", { alt("B", { "z.dds", "", "", "", "", "", "", "" }), alt("a", { "y.dds", "", "", "", "", "", "", "" }) }) ==
          R"(["weapons\\x.nif", [["a", ["y.dds", "", "", "", "", "", "", ""]], ["b", ["z.dds", "", "", "", "", "", "", ""]]]])");
    CHECK(VariantId("test\\caf\xE9 blade.nif", { alt("Blade \x93" "Edge\x94", { "test\\a.dds", "", "", "", "", "", "", "" }),
                                                 alt("Hilt", { "test\\b.dds", "test\\b_n.dds", "", "", "", "", "", "" }), AltTexture{ "Empty", false, {} } }) == "0b6039515c49");
    CHECK(PythonJsonString(FromCp1252("a\"b\\c\x80")) == "\"a\\\"b\\\\c\\u20ac\"");
    CHECK((LowerCodePoints(FromCp1252("\xC9\x8A\xDE\xD7")) == std::u32string{ 0xE9, 0x161, 0xFE, 0xD7 }));  // e acute, s caron, thorn, and the times sign unchanged
    std::cout << "PASS DovahIcons ids match DovahWheel's (the library's) for the same meshes and texture swaps" << std::endl;
    return 0;
}
