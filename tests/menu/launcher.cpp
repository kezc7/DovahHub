// Exercise the production launcher against a fake VM and input backend, without Skyrim.
#define DOVAHMENU_API_NO_LOADER
#include <functional>
#include <memory>
#include <string>
#include <type_traits>
#include <vector>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdint>
#include <format>
#include <string_view>
namespace logger { template<class... T> void warn(const char*, T&&...) {} template<class... T> void info(const char*, T&&...) {} }
namespace RE {
    struct BSFixedString { explicit BSFixedString(const std::string&) {} };
    struct TESForm { std::uint32_t id = 0; };
    // DMN-33: Devotion.esp is "loaded" while devotionLoaded is true.
    inline bool devotionLoaded = true;
    inline TESForm managerQuest{ 0x0100C325 };
    inline TESForm mcmQuest{ 0x0103AFBE };  // DMN-34: the quest PDV_MCM is on
    // DMN-36: BecomeKingofSkyrimTNG.esp's AABecomeKingSkyrim, with BHKSCrownsLedgerQuest attached.
    inline bool kingLoaded = true;
    inline TESForm kingQuest{ 0x05000D64 };
    struct TESDataHandler {
        static TESDataHandler* GetSingleton() { static TESDataHandler data; return &data; }
        TESForm* LookupForm(std::uint32_t a_id, std::string_view a_plugin)
        {
            if (a_plugin == "BecomeKingofSkyrimTNG.esp") return kingLoaded && a_id == 0x000D64 ? &kingQuest : nullptr;
            if (!devotionLoaded || a_plugin != "Devotion.esp") return nullptr;
            return a_id == 0x00C325 ? &managerQuest : a_id == 0x03AFBE ? &mcmQuest : nullptr;
        }
    };
    namespace BSScript { struct IFunctionArguments { virtual ~IFunctionArguments() = default; }; }
    template<class... T> BSScript::IFunctionArguments* MakeFunctionArguments(T...) { return new BSScript::IFunctionArguments; }
}
#include "../../src/features/menu/Launcher.cpp"

namespace {
    std::vector<std::string> routeCalls;  // DMN-33: the Papyrus calls a route made, in order
    bool openResult = true;
    // DMN-34: the Book of Days overlay. journalLag: how many IsJournalVisible calls still say false after it opened;
    // closeIgnored: ClosePrismaJournal does nothing.
    bool journalShowing = false, closeIgnored = false;
    int journalLag = 0;
    std::string failAt;
    bool refuseUI=false, visible=false, registered=true, hold=false;
    int relayCalls=0, visibilityCalls=0;
    DovahMenu::Papyrus::Done delayed;
    // DMN-36: Magelight's FindView answer, High King's OpenKey (nullopt: unreadable), and the keys pressed.
    int findViewResult = 1;
    std::optional<std::int32_t> ledgerKey = 0xD2;
    bool keyOpens = true, pressRefused = false;
    std::vector<std::uint32_t> pressedKeys;
}
namespace DovahMenu::Settings { const Values& Get() { static Values values; return values; } }  // hotkey: Home
namespace DovahMenu::Papyrus {
    std::optional<std::int32_t> ReadInt(RE::TESForm* form, const char* script, const char* property, std::string& why)
    {
        routeCalls.push_back(std::format("read {}.{}@{:08X}", script, property, form ? form->id : 0));
        if (!ledgerKey) { why = "BHKSCrownsLedgerQuest has no OpenKey property"; }
        return ledgerKey;
    }
}
namespace DovahMenu::Registry { bool Invoke(DOVAHMENU_API::EntryId) { return registered; } }
namespace { int launchChecks = 0; }
namespace DovahMenu::GameThread { bool Check(const char*) { ++launchChecks; return true; } }
namespace { int wakes = 0; }
namespace DovahMenu::Input {
    void SendChord(const Core::Keys::Chord&, Done done) { ++relayCalls; done(true); }
    void Wake() { ++wakes; }
    bool PressGameKey(std::uint32_t code, KeyDone done)
    {
        if (pressRefused) return false;
        pressedKeys.push_back(code);
        if (keyOpens) visible = true;
        done(true, "key-down and key-up sent");
        return true;
    }
    bool GameKeyBusy() { return false; }
}
namespace DovahMenu::Papyrus::detail {
    bool DispatchMethod(RE::TESForm* form, const char* script, const char* function, RE::BSScript::IFunctionArguments*, Done done)
    {
        const std::string name=function;
        if (name==failAt || !form) return false;
        routeCalls.push_back(std::format("{}.{}@{:08X}", script, name, form->id));
        Value value;
        if (name=="PushDevotionPanel") { value.isBool=true; value.b=true; }  // PushDevotionPanel(True) returns true
        else if (name=="OpenBookOfDaysFromMcm") { journalShowing=true; }     // no return value
        else if (name=="ClosePrismaJournal") { if (!closeIgnored) journalShowing=false; }
        done(value); return true;
    }
    bool Dispatch(const char* script, const char* function, RE::BSScript::IFunctionArguments*, Done done)
    {
        const std::string name=function;
        if (name==failAt) return false;
        Value value;
        if (name=="OpenDevotionPanel") { routeCalls.push_back(std::string(script)+"."+name); value.isBool=true; value.b=openResult; done(value); return true; }
        if (name=="IsJournalVisible") {
            routeCalls.push_back(std::string(script)+"."+name);
            value.isBool=true; value.b=journalShowing && journalLag==0;
            if (journalLag>0) --journalLag;
            done(value); return true;
        }
        if (name=="FindView") {
            if (hold) { delayed=std::move(done); return true; }
            value.isInt=true; value.i=findViewResult;
        } else if (name=="ReleaseUIMode") { routeCalls.push_back("Magelight.ReleaseUIMode"); } else if (name=="RequestUIMode") { value.isBool=true; value.b=!refuseUI; }
        else if (name=="GetLastError") { value.isString=true; value.s="refused"; }
        else if (name=="IsVisible") {
            ++visibilityCalls;
            if (failAt=="verify" && visibilityCalls==2) return false;
            value.isBool=true; value.b=visible;
        } else if (name=="ShowView") { visible=!visible; }
        done(value); return true;
    }
}
int RunLauncherTests()
{
    using namespace DovahMenu;
    int failures=0;
    const auto check=[&](bool ok,const char* label){ if(!ok){++failures;std::printf("FAIL launcher: %s\n",label);} };
    Core::Entry entry;entry.id="Fake";entry.modId="Fake";entry.viewName="settings";
    entry.method=Core::OpenMethod::MagelightUIMode;entry.relay=*Core::Keys::ParseChord("F3");
    for(const auto* name:{"FindView","RequestUIMode","GetLastError","IsVisible","ShowView","verify"}) {
        failAt=name;refuseUI=failAt=="GetLastError";relayCalls=0;visibilityCalls=0;
        entry.method=failAt=="IsVisible"||failAt=="ShowView"||failAt=="verify" ? Core::OpenMethod::MagelightToggleVisible : Core::OpenMethod::MagelightUIMode;
        int replies=0;
        Launcher::Launch(entry,false,[&](bool ok,std::string){check(ok,"eligible failure uses relay");++replies;});
        check(replies==1 && relayCalls==1,"every failed dispatch completes once through relay");
    }
    failAt="";refuseUI=false;relayCalls=0;visibilityCalls=0;
    entry.method=Core::OpenMethod::MagelightToggleVisible;
    int replies=0;
    Launcher::Launch(entry,false,[&](bool ok,std::string){check(ok,"HUD confirmation succeeds");++replies;});
    check(replies==1 && visibilityCalls==2 && relayCalls==0,"HUD success requires visibility verification");
    failAt="FindView";entry.relay={};replies=0;
    Launcher::Launch(entry,false,[&](bool ok,std::string){check(!ok,"unlaunchable mod reports failure");++replies;});
    check(replies==1,"failure with no relay still completes");
    failAt="";hold=true;entry.method=Core::OpenMethod::MagelightUIMode;replies=0;
    const int wakesBefore=wakes;
    Launcher::Launch(entry,false,[&](bool ok,std::string){check(!ok,"VM timeout reports failure");++replies;});
    check(wakes==wakesBefore+1 && Launcher::Busy(),"a pending launch wakes the tick that checks its deadline");
    int busy=0;
    Launcher::Launch(entry,false,[&](bool ok,std::string code){check(!ok&&code=="error.busy","overlapping launch refused");++busy;});
    check(busy==1,"busy launch answers immediately");
    std::this_thread::sleep_for(std::chrono::milliseconds(5100));Launcher::Tick();
    Papyrus::Value view;view.isInt=true;view.i=1;delayed(view);delayed={};hold=false;
    check(replies==1,"late VM response after timeout cannot complete or launch twice");
    check(!Launcher::Busy(),"nothing is pending afterwards, so the tick can go idle");
    check(launchChecks>0,"every launch checks that it runs on the game thread");

    // DMN-33: Devotion opens through the two calls its own panel key makes, with no key pressed.
    Core::Entry devotion; devotion.id="Devotion"; devotion.method=Core::OpenMethod::PapyrusRoute; devotion.route="Devotion";
    failAt=""; relayCalls=0; routeCalls.clear(); replies=0;
    std::string code;
    Launcher::Launch(devotion,true,[&](bool ok,std::string c){check(ok,"the direct route opens Devotion");code=c;++replies;});
    check(replies==1 && code=="launch.accepted" && relayCalls==0, "accepted once, with no key press");
    check(routeCalls==std::vector<std::string>{"PDV__ManagerQuest.PushDevotionPanel@0100C325","PDV_PrismaBridge.OpenDevotionPanel"},
          "first the panel data on Devotion's manager quest, then the bridge opens the panel");
    check(!Launcher::Busy(), "nothing is left pending after the route");

    openResult=false; routeCalls.clear(); replies=0;
    Launcher::Launch(devotion,true,[&](bool ok,std::string c){check(!ok,"a panel that won't open is a failure");code=c;++replies;});
    check(replies==1 && code=="error.notOpened" && relayCalls==0 && Launcher::LastFailure()=="PDV_PrismaBridge.OpenDevotionPanel returned false",
          "OpenDevotionPanel returning false fails, with no key to fall back on; DMN-36: the page names the screen, and the log says why");

    devotion.relay=*Core::Keys::ParseChord("F3"); replies=0;
    Launcher::Launch(devotion,true,[&](bool ok,std::string c){check(ok,"a [RelayKeys] key is the fallback");code=c;++replies;});
    check(replies==1 && relayCalls==1 && code=="launch.relay", "the fallback presses the player's key once");
    openResult=true; relayCalls=0; devotion.relay={};

    for (const char* name : {"PushDevotionPanel","OpenDevotionPanel"}) {
        failAt=name; routeCalls.clear(); replies=0;
        Launcher::Launch(devotion,true,[&](bool ok,std::string){check(!ok,"a call that can't start fails");++replies;});
        check(replies==1 && !Launcher::Busy(), "a call that can't start completes once and leaves nothing pending");
    }
    failAt="";
    RE::devotionLoaded=false; routeCalls.clear(); replies=0;
    Launcher::Launch(devotion,true,[&](bool ok,std::string){check(!ok,"no manager quest, no open");++replies;});
    check(replies==1 && routeCalls.empty(), "without Devotion's quest no call is made at all");
    RE::devotionLoaded=true;
    devotion.route="Nobody"; replies=0;
    Launcher::Launch(devotion,true,[&](bool ok,std::string){check(!ok,"an unknown route fails");++replies;});
    check(replies==1, "an unknown route completes once");

    // DMN-34: the Book of Days, an overlay: opened by Devotion's MCM call, then checked with IsJournalVisible.
    Core::Entry journal; journal.id="Devotion.BookOfDays"; journal.method=Core::OpenMethod::PapyrusRoute; journal.route="Devotion.BookOfDays";
    routeCalls.clear(); replies=0; relayCalls=0; journalShowing=false; journalLag=0;
    Launcher::Launch(journal,true,[&](bool ok,std::string c){check(ok,"the Book of Days opens");code=c;++replies;});
    check(replies==1 && code=="launch.accepted" && relayCalls==0, "accepted once Devotion says the journal is showing, with no key press");
    check(routeCalls==std::vector<std::string>{"PDV_MCM.OpenBookOfDaysFromMcm@0103AFBE","PDV_PrismaBridge.IsJournalVisible"},
          "it calls OpenBookOfDaysFromMcm on the MCM quest, then asks IsJournalVisible");

    journalShowing=false; journalLag=2; routeCalls.clear(); replies=0;
    Launcher::Launch(journal,true,[&](bool ok,std::string c){check(ok,"a journal that takes a moment still opens");code=c;++replies;});
    check(replies==0 && Launcher::Busy(), "while the journal isn't showing yet, the launch waits");
    for (int i=0; i<2 && replies==0; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(270)); Launcher::Tick(); }
    check(replies==1 && code=="launch.accepted" && routeCalls.size()==4 && !Launcher::Busy(),
          "it asks again every 250 ms until Devotion says the journal is up, and answers once");

    replies=0; routeCalls.clear();
    Launcher::Close(journal,[&](bool ok,std::string c){check(ok,"Devotion's own close hides the journal");code=c;++replies;});
    check(replies==1 && code=="close.done" && !journalShowing &&
              routeCalls==std::vector<std::string>{"PDV__ManagerQuest.ClosePrismaJournal@0100C325","PDV_PrismaBridge.IsJournalVisible"},
          "the self-test's close is ClosePrismaJournal on the manager quest, then IsJournalVisible says false");

    replies=0;
    Launcher::Close(devotion,[&](bool ok,std::string c){check(!ok,"the panel has no close calls");code=c;++replies;});
    check(replies==1 && code=="error.unavailable" && !Launcher::Busy(), "closing the panel this way is refused at once (Esc closes it)");

    journalShowing=true; closeIgnored=true; replies=0; relayCalls=0;
    Launcher::Close(journal,[&](bool ok,std::string c){check(!ok,"a journal that won't close is a failure");code=c;++replies;});
    for (int i=0; i<14 && replies==0; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(250)); Launcher::Tick(); }
    check(replies==1 && code=="error.close" && relayCalls==0 && !Launcher::Busy(),
          "after 3 s a close that didn't work fails once, and never presses a key");
    closeIgnored=false; journalShowing=false;

    // DMN-36: Crown's Ledger has no open function: Magelight's FindView finds its view, DovahMenu reads the key High King
    // bound from its ledger quest and presses it, then Magelight's IsVisible says whether the ledger came up.
    Core::Entry king; king.id="BHKSCrownsLedger"; king.name="Crown's Ledger"; king.method=Core::OpenMethod::PapyrusRoute; king.route="BHKSCrownsLedger";
    const auto reset=[&]{ failAt=""; hold=false; visible=false; visibilityCalls=0; relayCalls=0; routeCalls.clear(); pressedKeys.clear();
                          findViewResult=7; ledgerKey=0xD2; keyOpens=true; pressRefused=false; RE::kingLoaded=true; replies=0; code.clear(); };
    const auto has=[](const std::string& text, const char* part){ return text.find(part)!=std::string::npos; };
    reset();
    Launcher::Launch(king,true,[&](bool ok,std::string c){check(ok,"DMN-36: the ledger opens when its own key shows its view");code=c;++replies;});
    check(replies==1 && code=="launch.accepted" && pressedKeys==std::vector<std::uint32_t>{0xD2} && relayCalls==0 && visibilityCalls==1 &&
              Launcher::LastFailure().empty() && !Launcher::Busy(),
          "it presses the key High King bound (here Insert) once, then Magelight's IsVisible says the ledger is up");
    check(routeCalls==std::vector<std::string>{"read BHKSCrownsLedgerQuest.OpenKey@05000D64"},
          "the key is read from BHKSCrownsLedgerQuest's OpenKey on quest 000D64, with no call into High King's scripts");

    reset(); findViewResult=0;
    Launcher::Launch(king,true,[&](bool ok,std::string c){check(!ok,"no view, no ledger");code=c;++replies;});
    check(replies==1 && code=="error.notOpened" && pressedKeys.empty() && routeCalls.empty(),
          "when Magelight has no ledger view, nothing is read or pressed, and the page says Crown's Ledger didn't open");
    check(has(Launcher::LastFailure(),"Magelight has no view BHKSCrownsLedger/ledger-v3") && has(Launcher::LastFailure(),"RegisterListener \"bhksMarch\""),
          "the log says there's no view, and gives High King's known setup hang as the likely reason");

    reset(); ledgerKey=0xC7;
    Launcher::Launch(king,true,[&](bool ok,std::string c){check(!ok,"Home is DovahMenu's");code=c;++replies;});
    check(replies==1 && code=="error.notOpened" && pressedKeys.empty() &&
              has(Launcher::LastFailure(),"BHKSCrownsLedgerQuest.OpenKey holds 199: its key is Home, which is also DovahMenu's own key") &&
              !has(Launcher::LastFailure(),"bhksMarch"),
          "High King's default key, Home, is never pressed while DovahMenu is on Home: it would toggle DovahMenu, and the log says so");

    reset(); ledgerKey=std::nullopt;
    Launcher::Launch(king,true,[&](bool ok,std::string c){check(!ok,"unreadable key");code=c;++replies;});
    check(replies==1 && pressedKeys.empty() && has(Launcher::LastFailure(),"couldn't read the key in BHKSCrownsLedgerQuest.OpenKey"),
          "a key that can't be read fails with the reason");

    reset(); RE::kingLoaded=false;
    Launcher::Launch(king,true,[&](bool ok,std::string c){check(!ok,"no quest");code=c;++replies;});
    check(replies==1 && pressedKeys.empty() && has(Launcher::LastFailure(),"BecomeKingofSkyrimTNG.esp has no form 000D64"),
          "without High King's quest nothing is pressed");

    reset(); pressRefused=true;
    Launcher::Launch(king,true,[&](bool ok,std::string c){check(!ok,"no input hook");code=c;++replies;});
    check(replies==1 && has(Launcher::LastFailure(),"Insert wasn't pressed: DovahMenu's input hook isn't installed"),
          "a key that can't be pressed says why");

    reset(); findViewResult=0; king.relay=*Core::Keys::ParseChord("F8");
    Launcher::Launch(king,true,[&](bool ok,std::string c){check(ok,"a [RelayKeys] key is still the fallback");code=c;++replies;});
    check(replies==1 && code=="launch.relay" && relayCalls==1, "with a [RelayKeys] line, that key is pressed when the route can't open it");
    king.relay={};

    reset(); keyOpens=false;
    Launcher::Launch(king,true,[&](bool ok,std::string c){check(!ok,"a key that opens nothing");code=c;++replies;});
    check(replies==0 && pressedKeys.size()==1 && Launcher::Busy(), "after the press, the launch waits for the ledger to show");
    for (int i=0; i<40 && replies==0; ++i) { std::this_thread::sleep_for(std::chrono::milliseconds(250)); Launcher::Tick(); }
    check(replies==1 && code=="error.notOpened" && visibilityCalls>=20 && !Launcher::Busy(),
          "when the ledger never shows, it asks every 250 ms until the 8 s deadline, then fails once");
    check(has(Launcher::LastFailure(),"its key was pressed, but Magelight.IsVisible(BHKSCrownsLedger/ledger-v3) still says false when the wait ran out") &&
              has(Launcher::LastFailure(),"RegisterListener \"bhksMarch\" never returns"),
          "and the log says the key went but the view never showed, with High King's known hang as the likely reason");

    reset(); visible=true;
    Launcher::Close(king,[&](bool ok,std::string c){check(ok,"Magelight closes the ledger");code=c;++replies;});
    check(replies==1 && code=="close.done" && !visible && routeCalls==std::vector<std::string>{"Magelight.ReleaseUIMode"} && pressedKeys.empty(),
          "the self-test closes the ledger through Magelight: hand back UI mode, hide the view, then IsVisible says false");
    return failures;
}
