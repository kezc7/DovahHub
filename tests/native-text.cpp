// DHUB-57: text native shows outside the page (HUD lines, the pairing page) reads the page's own
// catalogue files in DovahHub's language; a Ui() sentence is translated from its template and parts.
#include "NativeText.h"
#undef NDEBUG
#include <cassert>
#include <iostream>

namespace fs = std::filesystem;
using DovahHub::Ui;
namespace NativeText = DovahHub::NativeText;

int main()
{
    const auto root = fs::temp_directory_path() / "dovahhub-native-text-test";
    fs::remove_all(root);
    fs::create_directories(root / "translations");
    std::ofstream(root / "translations" / "en.js") << R"(window.DovahHubTranslations = {"source":{"s_1":"Connect","s_2":"DovahHub: couldn't change into {0}. {1}","s_3":"Not carried: {0}","s_4":"Your Story: a new event was recorded."},"locales":{}};)";
    std::ofstream(root / "translations" / "fr.js") << R"(window.DovahHubTranslations.locales["fr"] = {"s_1":"Connexion","s_2":"DovahHub : impossible de passer à {0}. {1}","s_3":"Pas sur vous : {0}"};)";
    std::string language = "fr";
    NativeText::Configure({ [&] { return root; }, [&] { return language; } });

    assert(NativeText::Phrase("Connect") == "Connexion" && NativeText::Language() == "fr");
    assert(NativeText::Phrase("Your Story: a new event was recorded.") == "Your Story: a new event was recorded.");  // no French yet
    assert(NativeText::Phrase("Sweetroll") == "Sweetroll");
    std::cout << "PASS native-text: phrases from the page's catalogue files, English where it has none\n";

    const auto line = Ui("DovahHub: couldn't change into {0}. {1}", "Bed clothes", Ui("Not carried: {0}", "Linen Wrap"));
    assert(line == "DovahHub: couldn't change into Bed clothes. Not carried: Linen Wrap");
    assert(NativeText::Text(line) == "DovahHub : impossible de passer à Bed clothes. Pas sur vous : Linen Wrap");
    assert(NativeText::Text("Something nobody built") == "Something nobody built");
    std::cout << "PASS native-text: a Ui() sentence is translated from its template, parts that are sentences too, names kept\n";

    language = "en";
    assert(NativeText::Text(line) == line && NativeText::Phrase("Connect") == "Connect");
    language = "de";  // no file
    assert(NativeText::Phrase("Connect") == "Connect");
    language = "../fr";
    assert(NativeText::Language() == "en" && NativeText::Phrase("Connect") == "Connect");
    std::cout << "PASS native-text: English, a language without its file and a bad code all show English\n";
    fs::remove_all(root);
}
