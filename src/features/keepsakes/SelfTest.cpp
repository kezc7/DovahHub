#include "pch.h"

#include "SelfTest.h"
#include "GameThread.h"

#include <chrono>
#include <set>
#include <thread>

#include "Bounties.h"
#include "Hub.h"
#include "Letters.h"
#include "Notice.h"
#include "Placement.h"
#include "PosterWalls.h"
#include "Posters.h"
#include "Reading.h"
#include "Records.h"
#include "Saves.h"
#include "Textures.h"
#include "Trophies.h"
#include "Util.h"
#include "core/Bounty.h"
#include "core/Forms.h"

namespace keepsakes::selftest
{
    namespace
    {
        using Clock = std::chrono::steady_clock;

        // DovahHub gives each module kSelfTestTimeoutSeconds (180); cleanup needs the last twenty
        constexpr auto           kBudget = std::chrono::seconds(DOVAHHUB_API::kSelfTestTimeoutSeconds - 20);
        constexpr RE::FormID     kTestPerson = 0x1034E4;               // Skyrim.esm WEFarmerMale: a farmer on the road
        constexpr RE::FormID     kThaneQuest = 0x087E24;               // Skyrim.esm FavorJarlsMakeFriends
        constexpr std::string_view kWords = "Thank you for your help on the road. I won't forget it.";
        constexpr std::string_view kQuestion = "Will you come and see me soon?";  // the invitation asks it; the answer must pick it up

        struct Run
        {
            std::uint32_t                           id = 0;
            std::string                             by;
            bool                                    hosted = false;     // DovahHub's Diagnostics started it
            bool                                    closedHub = false;  // and we closed DovahHub for our turn
            Report                                  report;
            Clock::time_point                       began;
            saves::Snapshot                         snapshot;
            std::set<std::uint32_t>                 placedBefore;  // the placed table's ids when it began
            std::vector<RE::FormID>                 made;          // what the run put in the world itself
            std::vector<letters::TestBook>          books;         // letter books it handed the player
            std::function<void(const std::string&)> done;
            // the poster step's hold and its bounty before
            std::string  hold;
            RE::FormID   faction = 0;
            std::int32_t violent = 0, nonViolent = 0;
            bool         bountyChanged = false;
        };

        std::unique_ptr<Run>     g_run;  // game thread
        std::atomic<bool>        g_running{ false };
        std::uint32_t            g_nextRun = 1;
        bool                     g_host = false;  // DovahHub serves the self-test calls (HasSelfTest) and took ours
        bool                     g_iniStarted = false;

        bool Alive(std::uint32_t a_run) { return g_run && g_run->id == a_run; }

        void Say(std::string_view a_step, Result a_result, std::string_view a_detail)
        {
            if (!g_run) return;
            logger::info("{}", g_run->report.Add(a_step, a_result, a_detail));
            // NotReady when it isn't DovahHub's run on our module: safe either way (DovahHub_API.h)
            if (g_run->hosted && g_host) hub::Api()->ReportSelfTestStep(hub::Module(), StepJson(a_step, a_result, a_detail).c_str());
        }

        // a_ready asked every other frame until it answers true or a_seconds pass; then a_then(answered)
        void Poll(std::uint32_t a_run, Clock::time_point a_until, std::function<bool()> a_ready, std::function<void(bool)> a_then)
        {
            if (!Alive(a_run)) return;
            if (a_ready()) return a_then(true);
            if (Clock::now() >= a_until) return a_then(false);
            gamethread::Later("self-test wait", [=] { Poll(a_run, a_until, a_ready, a_then); });
        }
        void WaitFor(double a_seconds, std::function<bool()> a_ready, std::function<void(bool)> a_then)
        {
            Poll(g_run->id, Clock::now() + std::chrono::milliseconds(static_cast<int>(a_seconds * 1000)), std::move(a_ready), std::move(a_then));
        }

        RE::PlayerCharacter* Player() { return RE::PlayerCharacter::GetSingleton(); }

        // a wall a_ahead units before the player, a_up above their feet, facing them (as a placement on a wall faces out)
        wall::Placement Ahead(float a_ahead, float a_up)
        {
            auto*       player = Player();
            const auto  at = player->GetPosition();
            const float a = player->GetAngleZ();
            return { { at.x + std::sin(a) * a_ahead, at.y + std::cos(a) * a_ahead, at.z + a_up }, a + RE::NI_PI };
        }

        RE::TESObjectREFR* Ref(RE::FormID a_id) { return a_id ? RE::TESForm::LookupByID<RE::TESObjectREFR>(a_id) : nullptr; }
        bool               Gone(RE::FormID a_id)
        {
            auto* ref = Ref(a_id);
            return !ref || ref->IsDisabled() || ref->IsDeleted();
        }

        bool BookOpen(RE::FormID a_form)
        {
            auto*       ui = RE::UI::GetSingleton();
            const auto* book = RE::BookMenu::GetTargetForm();
            return ui && ui->IsMenuOpen(RE::BookMenu::MENU_NAME) && book && book->GetFormID() == a_form;
        }
        bool AnyBookOpen()
        {
            auto* ui = RE::UI::GetSingleton();
            return ui && ui->IsMenuOpen(RE::BookMenu::MENU_NAME);
        }
        void CloseBook()
        {
            if (auto* queue = RE::UIMessageQueue::GetSingleton()) queue->AddMessage(RE::BookMenu::MENU_NAME, RE::UI_MESSAGE_TYPE::kHide, nullptr);
        }

        // Actor.GetRelationshipRank(player), the game's own, through the script VM: the answer comes on the VM's thread
        class RankAnswer final : public RE::BSScript::IStackCallbackFunctor
        {
        public:
            explicit RankAnswer(std::shared_ptr<std::atomic<int>> a_out) : _out(std::move(a_out)) {}
            void operator()(RE::BSScript::Variable a_result) override { _out->store(a_result.IsInt() ? a_result.GetSInt() : kNone); }
            void SetObject(const RE::BSTSmartPointer<RE::BSScript::Object>&) override {}
            static constexpr int kNone = -99;

        private:
            std::shared_ptr<std::atomic<int>> _out;
        };

        void AskRank(RE::Actor* a_actor, std::shared_ptr<std::atomic<int>> a_out)
        {
            a_out->store(RankAnswer::kNone);
            auto* vm = RE::BSScript::Internal::VirtualMachine::GetSingleton();
            auto* policy = vm ? vm->GetObjectHandlePolicy() : nullptr;
            if (!policy || !a_actor) return;
            const auto handle = policy->GetHandleForObject(RE::Actor::FORMTYPE, a_actor);
            if (handle == policy->EmptyHandle()) {
                logger::info("Self-test: no script handle yet for {:08X}; GetRelationshipRank asked again shortly", a_actor->GetFormID());
                return;
            }
            std::unique_ptr<RE::BSScript::IFunctionArguments> arguments{ RE::MakeFunctionArguments(static_cast<RE::Actor*>(Player())) };
            RE::BSTSmartPointer<RE::BSScript::IStackCallbackFunctor> callback{ new RankAnswer(std::move(a_out)) };
            if (!vm->DispatchMethodCall(handle, "Actor", "GetRelationshipRank", arguments.get(), callback))
                logger::info("Self-test: the script VM turned down GetRelationshipRank for {:08X}; asked again shortly", a_actor->GetFormID());
        }

        void Next(std::size_t a_step);

        // ---- 1. trophy -------------------------------------------------------------------------------------------

        void StepTrophy()
        {
            if (!hub::Current().trophies) {
                Say("trophy", Result::Skip, "trophies are switched off in Settings");
                return Next(1);
            }
            std::string why;
            const auto  id = trophies::MountForTest(Ahead(140.0f, 150.0f), why);
            if (!why.empty()) {
                Say("trophy", Result::Fail, why);
                return Next(1);
            }
            WaitFor(6.0, [id] { return trophies::CheckMounted(id).empty(); }, [id](bool a_ok) {
                if (a_ok) Say("trophy", Result::Pass, std::format("a dragon priest mask on its mount, with its plaque, before the player in {}: placed, loaded, held still",
                                                         Player()->GetParentCell() && Player()->GetParentCell()->GetName() ? Player()->GetParentCell()->GetName() : "this cell"));
                else Say("trophy", Result::Fail, trophies::CheckMounted(id));
                Next(1);
            });
        }

        // ---- 2. poster -------------------------------------------------------------------------------------------

        RE::TESFaction* Faction(std::string_view a_hold)
        {
            const auto* info = bounties::Info(a_hold);
            auto*       data = RE::TESDataHandler::GetSingleton();
            return info && data ? data->LookupForm<RE::TESFaction>(info->faction, "Skyrim.esm") : nullptr;
        }

        std::int32_t Total(const RE::TESFaction* a_faction) { return a_faction->GetCrimeGoldViolent() + a_faction->GetCrimeGoldNonViolent(); }

        void PutBountyBack()
        {
            auto* faction = g_run && g_run->bountyChanged ? RE::TESForm::LookupByID<RE::TESFaction>(g_run->faction) : nullptr;
            if (!faction) return;
            faction->ModCrimeGold(g_run->nonViolent - faction->GetCrimeGoldNonViolent(), false);
            faction->ModCrimeGold(g_run->violent - faction->GetCrimeGoldViolent(), true);
            g_run->bountyChanged = faction->GetCrimeGoldNonViolent() != g_run->nonViolent || faction->GetCrimeGoldViolent() != g_run->violent;
        }

        void StepPoster()
        {
            const auto settings = hub::Current();
            if (!settings.posters) {
                Say("poster", Result::Skip, "posters are switched off in Settings");
                return Next(2);
            }
            const std::int32_t wanted = std::max<std::int32_t>(1000, static_cast<std::int32_t>(settings.posterWanted));
            // the hold the player is in, else the first without posters yet
            std::vector<std::string> holds;
            if (const auto here = bounties::PlayerHold(); !here.empty()) holds.push_back(here);
            for (const auto& h : bounties::Holds()) holds.emplace_back(h.key);
            std::string     hold;
            RE::TESFaction* faction = nullptr;
            for (const auto& h : holds) {
                auto*       f = Faction(h);
                const auto* row = bounties::Table().Find(h);
                if (f && Total(f) < wanted && (!row || row->tier == bounty::Tier::None)) {
                    hold = h, faction = f;
                    break;
                }
            }
            if (!faction) {
                Say("poster", Result::Skip, "every hold already has posters up or a bounty past the first tier");
                return Next(2);
            }
            auto& run = *g_run;
            run.hold = hold;
            run.faction = faction->GetFormID();
            run.violent = faction->GetCrimeGoldViolent();
            run.nonViolent = faction->GetCrimeGoldNonViolent();
            const auto before = Total(faction);
            faction->ModCrimeGold(wanted - before, false);
            run.bountyChanged = true;
            if (Total(faction) != wanted) {
                const auto read = Total(faction);
                PutBountyBack();
                Say("poster", Result::Fail, std::format("{}: the bounty read {} after adding {} to {}", hold, read, wanted - before, before));
                return Next(2);
            }
            logger::info("Self-test: {} bounty {} -> {}", hold, before, wanted);
            bounties::Poll("the self-test");
            WaitFor(25.0, [hold] { return posters::ArtFor(hold) && posters::Texture(hold); }, [hold, before, wanted](bool a_drawn) {
                const auto* row = bounties::Table().Find(hold);
                const auto  tier = row ? bounty::Name(row->tier) : std::string_view("none");
                if (!a_drawn) {
                    PutBountyBack();
                    Say("poster", Result::Fail, std::format("{}: bounty {}, tier {}, but no poster was drawn in 25 s", hold, wanted, tier));
                    return Next(2);
                }
                const bool portrait = posters::ArtFor(hold)->portrait;
                auto*      base = records::Form(forms::kPoster) ? records::Form(forms::kPoster)->As<RE::TESBoundObject>() : nullptr;
                auto*      ref = placement::PlaceIn(base, Player(), Ahead(110.0f, 150.0f), "the self-test's poster");
                if (!ref) {
                    PutBountyBack();
                    Say("poster", Result::Fail, std::format("{}: the poster ({}) was drawn but couldn't be hung", hold, portrait ? "portrait" : "silhouette"));
                    return Next(2);
                }
                const auto id = ref->GetFormID();
                g_run->made.push_back(id);
                WaitFor(6.0, [id] { return Ref(id) && Ref(id)->Get3D(); }, [=](bool a_loaded) {
                    const auto first = a_loaded ? posterwalls::DressForTest(Ref(id), hold) : std::string("its 3D never loaded");
                    const auto again = a_loaded ? posterwalls::DressForTest(Ref(id), hold) : std::string();
                    const bool dressed = (first == "dressed" || first == "already") && again == "already";
                    PutBountyBack();
                    placement::Remove(Ref(id), "the self-test's poster");
                    auto*      faction = RE::TESForm::LookupByID<RE::TESFaction>(g_run->faction);
                    const auto now = faction ? Total(faction) : -1;
                    const bool back = !g_run->bountyChanged && now == before;
                    const bool down = Gone(id);
                    const auto detail = std::format("{}: bounty {} -> {} (tier {}), the poster drawn with the {} and hung: {}; the bounty back to {}, the poster {}",
                        hold, before, wanted, tier, portrait ? "portrait" : "silhouette", dressed ? "it shows it" : "not dressed (" + first + ")", now,
                        down ? "taken down" : "still up");
                    Say("poster", dressed && back && down ? Result::Pass : Result::Fail, detail);
                    Next(2);
                });
            });
        }

        // ---- 3. letter-open --------------------------------------------------------------------------------------

        void Opened(const letters::TestBook& a_book, std::string_view a_how)
        {
            const auto shown = reading::LastShown();
            const auto text = reading::Text(a_book.form);
            std::string wrong;
            if (shown.form != a_book.form) wrong = "the note reader didn't lay out our text (another book's, or none)";
            else if (!text || shown.text != *text) wrong = "the note showed a different text from the letter's";
            else if (HasPlaceholder(shown.text)) wrong = "the note has a {n} left in it";
            const auto bytes = shown.text.size();
            WaitFor(3.0, [letter = a_book.letter] { return letters::WasRead(letter); }, [=](bool a_read) {
                CloseBook();
                WaitFor(4.0, [] { return !AnyBookOpen(); }, [=](bool a_closed) {
                    auto why = wrong;
                    if (why.empty() && !a_read) why = "the letters never heard it was opened";
                    if (why.empty() && !a_closed) why = "the note didn't close";
                    Say("letter-open", why.empty() ? Result::Pass : Result::Fail,
                        why.empty() ? std::format("a Thane letter in book {}: in the pack, named, opened as a note {}, {} bytes of text, marked read, closed", a_book.book,
                                          a_how, bytes) :
                                      why);
                    Next(3);
                });
            });
        }

        void StepLetterOpen()
        {
            if (!hub::Current().letters) {
                Say("letter-open", Result::Skip, "letters are switched off in Settings");
                return Next(3);
            }
            if (!reading::NativeNotes()) {
                Say("letter-open", Result::Fail, "the note reader's hook isn't installed (the log says why): letters open in the tab, not as notes");
                return Next(3);
            }
            std::string why;
            auto        hold = bounties::PlayerHold();
            if (hold.empty()) hold = "Whiterun";
            const auto letter = letters::QueueThaneForTest(hold, why);
            if (!letter) {
                Say("letter-open", Result::Fail, "the test letter wasn't queued: " + why);
                return Next(3);
            }
            const auto book = letters::HandOverForTest(letter);
            if (!book.why.empty()) {
                Say("letter-open", Result::Skip, book.why);
                return Next(3);
            }
            g_run->books.push_back(book);
            if (const auto wrong = letters::CheckBook(book); !wrong.empty()) {
                Say("letter-open", Result::Fail, wrong);
                return Next(3);
            }
            // a menu that pauses the game (the console, Chronicle's bar) is let close first
            WaitFor(15.0, [] { return !RE::UI::GetSingleton() || !RE::UI::GetSingleton()->GameIsPaused(); }, [book](bool a_free) {
                if (!a_free) logger::info("Self-test: a menu is still open; the letter is opened over it");
                letters::OpenForTest(book, false);
                WaitFor(4.0, [form = book.form] { return BookOpen(form); }, [book](bool a_open) {
                    if (a_open) return Opened(book, "(read from the pack)");
                    logger::info("Self-test: the letter didn't open from the pack; opening it through the reader's own entry");
                    letters::OpenForTest(book, true);
                    WaitFor(4.0, [form = book.form] { return BookOpen(form); }, [book](bool a_direct) {
                        if (a_direct) return Opened(book, "(through the reader directly: reading it from the pack didn't open it)");
                        Say("letter-open", Result::Fail, std::format("book {} never opened (BookMenu {})", book.book, AnyBookOpen() ? "open on another book" : "closed"));
                        Next(3);
                    });
                });
            });
        }

        // ---- 4. letter-write -------------------------------------------------------------------------------------

        void StepLetterWrite()
        {
            if (!hub::Current().letters) {
                Say("letter-write", Result::Skip, "letters are switched off in Settings");
                return Next(4);
            }
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* npc = data ? data->LookupForm<RE::TESNPC>(kTestPerson, "Skyrim.esm") : nullptr;
            const auto placed = npc ? Player()->PlaceObjectAtMe(npc, false) : RE::NiPointer<RE::TESObjectREFR>();
            auto*      actor = placed.get() ? placed->As<RE::Actor>() : nullptr;
            if (!actor) {
                Say("letter-write", Result::Fail, "the test person (Skyrim.esm WEFarmerMale) couldn't be placed");
                return Next(4);
            }
            const auto where = Ahead(220.0f, 0.0f);
            static_cast<RE::TESObjectREFR*>(actor)->SetPosition(RE::NiPoint3{ where.position.x, where.position.y, where.position.z });
            const auto person = actor->GetFormID();
            g_run->made.push_back(person);
            const auto rank = std::make_shared<std::atomic<int>>(RankAnswer::kNone);
            AskRank(actor, rank);
            // DKS-28: asked in the frame the farmer was placed, the game may not answer (the 13 Nov run waited 5 s for
            // nothing, then the letter's own change was the first rank it heard): asked again until it answers
            const auto firstAsk = std::make_shared<Clock::time_point>(Clock::now());
            WaitFor(5.0, [person, rank, firstAsk] {
                if (rank->load() != RankAnswer::kNone) return true;
                if (Clock::now() - *firstAsk > std::chrono::milliseconds(700)) {
                    *firstAsk = Clock::now();
                    AskRank(RE::TESForm::LookupByID<RE::Actor>(person), rank);
                }
                return false;
            }, [person, rank](bool) {
                auto*      actor = RE::TESForm::LookupByID<RE::Actor>(person);
                const auto before = rank->load();
                std::string why;
                const auto  out = letters::WriteForTest(actor, kWords, why);
                if (!out) {
                    Say("letter-write", Result::Fail, "not written: " + why);
                    return Next(4);
                }
                if (const auto wrong = letters::DeliverNowForTest(out); !wrong.empty()) {
                    Say("letter-write", Result::Fail, "written, then by the shortcut: " + wrong);
                    return Next(4);
                }
                const auto answer = letters::AnswerForTest(out);
                if (!answer) {
                    Say("letter-write", Result::Fail, "delivered, but no answer was queued");
                    return Next(4);
                }
                // the rank is set through the script VM: asked again until it shows (or 6 s)
                const auto ask = std::make_shared<Clock::time_point>(Clock::now());
                AskRank(actor, rank);
                WaitFor(6.0, [=] {
                    const auto now = rank->load();
                    if (now != RankAnswer::kNone && now != before) return true;
                    if (Clock::now() - *ask > std::chrono::milliseconds(700)) {
                        *ask = Clock::now();
                        AskRank(RE::TESForm::LookupByID<RE::Actor>(person), rank);
                    }
                    return false;
                }, [=](bool) {
                    const auto after = rank->load();
                    const auto book = letters::HandOverForTest(answer);
                    std::string why;
                    if (!book.why.empty()) why = "the answer couldn't be handed over: " + book.why;
                    else {
                        g_run->books.push_back(book);
                        why = letters::CheckBook(book);
                    }
                    const bool rose = before == 0 ? after == 1 : true;  // a thank-you lifts an acquaintance to a friend, no further
                    if (why.empty() && (before == RankAnswer::kNone || after == RankAnswer::kNone))
                        why = "the game never answered GetRelationshipRank for the test person (no script handle?)";
                    else if (why.empty() && !rose) why = std::format("the relationship stayed {} (a thank-you should make an acquaintance a friend)", after);
                    auto*      person_ = RE::TESForm::LookupByID<RE::Actor>(person);
                    const auto name = person_ && person_->GetDisplayFullName() ? person_->GetDisplayFullName() : "the test person";
                    Say("letter-write", why.empty() ? Result::Pass : Result::Fail,
                        why.empty() ? std::format("thanked {} (a spawned farmer); delivered by the shortcut (the days on the road skipped, logged); relationship {} -> {}; "
                                                  "their answer back in book {}, readable",
                                          name, before, after, book.book) :
                                      why);
                    Next(4);
                });
            });
        }

        // ---- 5. correspondence (DKS-24) --------------------------------------------------------------------------

        RE::Actor* SpawnPerson()
        {
            auto* data = RE::TESDataHandler::GetSingleton();
            auto* npc = data ? data->LookupForm<RE::TESNPC>(kTestPerson, "Skyrim.esm") : nullptr;
            const auto placed = npc ? Player()->PlaceObjectAtMe(npc, false) : RE::NiPointer<RE::TESObjectREFR>();
            auto*      actor = placed.get() ? placed->As<RE::Actor>() : nullptr;
            if (!actor) return nullptr;
            const auto where = Ahead(260.0f, 0.0f);
            static_cast<RE::TESObjectREFR*>(actor)->SetPosition(RE::NiPoint3{ where.position.x, where.position.y, where.position.z });
            g_run->made.push_back(actor->GetFormID());
            return actor;
        }

        void Correspond(std::uint32_t a_out, RE::FormID a_person, bool a_desk, std::string a_how)
        {
            if (const auto wrong = letters::DeliverNowForTest(a_out); !wrong.empty()) {
                Say("correspondence", Result::Fail, "posted, then by the shortcut: " + wrong);
                return Next(5);
            }
            const auto answer = letters::AnswerForTest(a_out);
            const auto text = letters::AnswerTextForTest(answer);
            std::string why;
            if (!answer) why = "delivered, but no answer was queued";
            else if (text.trigger != "reply (invitation accepted)") why = "the answer was a " + text.trigger + ", not a yes";
            else if (text.about != kQuestion) why = "the answer didn't pick up the question (it picked up \"" + text.about + "\")";
            else if (text.aboutLine.empty() || text.body.find(text.aboutLine) == std::string::npos) why = "the answer's words don't mention the question";
            if (!why.empty()) {
                Say("correspondence", Result::Fail, why);
                return Next(5);
            }
            const auto book = letters::HandOverForTest(answer);
            if (book.why.empty()) g_run->books.push_back(book);
            if (const auto wrong = book.why.empty() ? letters::CheckBook(book) : "the answer couldn't be handed over: " + book.why; !wrong.empty()) {
                Say("correspondence", Result::Fail, wrong);
                return Next(5);
            }
            if (const auto wrong = letters::VisitNowForTest(a_out); !wrong.empty()) {
                Say("correspondence", Result::Fail, "the invitation was accepted, then: " + wrong);
                return Next(5);
            }
            WaitFor(6.0, [a_person] {
                auto* guest = RE::TESForm::LookupByID<RE::Actor>(a_person);
                return guest && guest->GetPosition().GetDistance(Player()->GetPosition()) < 500.0f && letters::GuestWandersForTest(a_person);
            }, [=](bool a_near) {
                const bool wanders = letters::GuestWandersForTest(a_person);
                const auto left = letters::EndVisitForTest(a_out);
                std::string bad = !a_near && !wanders ? "the guest never came near the player, or isn't on the sandbox package (DKS_GuestQuest)" : left;
                Say("correspondence", bad.empty() ? Result::Pass : Result::Fail,
                    bad.empty() ? std::format("{}; an invitation sealed in the pack as \"Letter to ...\", posted {}, delivered by the shortcut; the answer said yes and "
                                              "picked up the question; read in book {}; the guest came by the shortcut, wandered on the game's sandbox package, and went",
                                      a_desk ? "at a desk" : "no desk here", a_how, book.book) :
                                  bad);
                Next(5);
            });
        }

        void StepCorrespondence()
        {
            if (!hub::Current().letters) {
                Say("correspondence", Result::Skip, "letters are switched off in Settings");
                return Next(5);
            }
            const bool desk = letters::AtDeskForTest();
            auto*      actor = SpawnPerson();
            if (!actor) {
                Say("correspondence", Result::Fail, "the test person (Skyrim.esm WEFarmerMale) couldn't be placed");
                return Next(5);
            }
            std::string why;
            const auto  out = letters::InviteForTest(actor, std::string(kQuestion) + " I'll keep the fire lit.", why);
            if (!out) {
                Say("correspondence", Result::Fail, "not sealed: " + why);
                return Next(5);
            }
            // DKS-70: sealed and sent with the courier at once, as the tab does: no mailbox to post it at
            if (letters::StateForTest(out) != "on its way") {
                Say("correspondence", Result::Fail, "the letter wasn't sent when it was sealed (" + letters::StateForTest(out) + ")");
                return Next(5);
            }
            Correspond(out, actor->GetFormID(), desk, "sent with the courier when it was sealed");
        }

        // ---- 6. courier (DKS-70) -----------------------------------------------------------------------------------

        void StepCourier()
        {
            if (!hub::Current().letters) {
                Say("courier", Result::Skip, "letters are switched off in Settings");
                return Next(6);
            }
            std::string why;
            const auto  letter = letters::QueueAnswerForTest(why);
            if (!letter) {
                Say("courier", Result::Fail, "the test letter wasn't queued: " + why);
                return Next(6);
            }
            letters::TrySendForTest();  // wherever the player stands, at home too: the courier comes
            const bool sent = letters::SentForTest(letter);
            Say("courier", sent ? Result::Pass : Result::Fail,
                sent ? std::string("a waiting letter went out with the courier at once, at home too (no mailbox keeps it back)") :
                       std::string("a waiting letter wasn't sent"));
            Next(6);
        }

        // ---- 6. home-mailbox (DKS-25) ----------------------------------------------------------------------------

        // ---- 7. sealed-drop (DKS-27) -----------------------------------------------------------------------------

        std::int32_t Gold() { return util::Gold(Player()); }

        // ---- 7. noticed (DKS-25) ---------------------------------------------------------------------------------

        void StepNoticed()
        {
            if (!hub::Current().trophies) {
                Say("noticed", Result::Skip, "trophies are switched off in Settings");
                return Next(7);
            }
            const auto shown = trophies::MountedHere();
            if (shown.empty()) {
                Say("noticed", Result::Skip, "no mounted trophy here (the trophy step didn't mount one)");
                return Next(7);
            }
            auto* piece = Ref(shown.front().piece);
            auto* actor = piece ? SpawnPerson() : nullptr;
            if (!actor) {
                Say("noticed", Result::Fail, "the test person couldn't be placed");
                return Next(7);
            }
            // beside the trophy, between it and the player
            const auto at = piece->GetPosition() + (Player()->GetPosition() - piece->GetPosition()) * 0.3f;
            static_cast<RE::TESObjectREFR*>(actor)->SetPosition(RE::NiPoint3{ at.x, at.y, Player()->GetPositionZ() });
            const auto person = actor->GetFormID();
            const auto name = shown.front().name;
            WaitFor(5.0, [person] { auto* a = RE::TESForm::LookupByID<RE::Actor>(person); return a && a->Is3DLoaded(); }, [person, name](bool) {
                bool       said = false;
                const auto line = notice::RemarkNowForTest(person, said);
                Say("noticed", said ? Result::Pass : Result::Fail,
                    said ? std::format("a farmer beside the {} turned to it (the game's SetLookAt, asked) and said: \"{}\"", name, line) : line);
                Next(7);
            });
        }

        // ---- 8. guesses ------------------------------------------------------------------------------------------

        std::string Lower(std::string a_text)
        {
            std::ranges::transform(a_text, a_text.begin(), [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
            return a_text;
        }

        // the words a hold's name is known by in a sentence: "The Reach" also as "Reach", "Whiterun Hold" as "Whiterun"
        std::vector<std::string> Names(const std::string& a_name)
        {
            std::vector<std::string> out{ Lower(a_name) };
            auto                     n = out.front();
            if (n.starts_with("the ")) n = n.substr(4);
            if (n.ends_with(" hold")) n.resize(n.size() - 5);
            if (n != out.front()) out.push_back(n);
            return out;
        }
        bool Names(const std::string& a_text, const std::string& a_hold)
        {
            const auto text = Lower(a_text);
            return std::ranges::any_of(Names(a_hold), [&](const std::string& n) { return text.find(n) != std::string::npos; });
        }

        void StepGuesses()
        {
            auto*       data = RE::TESDataHandler::GetSingleton();
            auto*       quest = data ? data->LookupForm<RE::TESQuest>(kThaneQuest, "Skyrim.esm") : nullptr;
            const auto  guesses = letters::ThaneForTest();
            std::size_t named = 0, agree = 0, silent = 0;
            std::vector<std::string> disagree;
            for (const auto& g : guesses) {
                std::string objective;
                if (quest)
                    for (const auto* o : quest->objectives)
                        if (o && o->index == g.stage - 5) objective = o->displayText.c_str() ? o->displayText.c_str() : "";
                const bool letterNames = Names(g.body, g.holdName);
                named += letterNames;
                // the objective names our hold, another one, or none
                std::string other;
                for (const auto& h : bounties::Holds())
                    if (h.key != g.hold && Names(objective, bounties::HoldName(h.key))) other = bounties::HoldName(h.key);
                const bool ours = Names(objective, g.holdName);
                if (ours) ++agree;
                else if (!other.empty()) disagree.push_back(std::format("stage {} picks {}, its objective reads \"{}\"", g.stage, g.holdName, objective));
                else ++silent;
                logger::info("Self-test: Thane guess: FavorJarlsMakeFriends stage {} -> {} ({}); objective {}: \"{}\" ({}); the Jarl's letter {} it: \"{}\"",
                    g.stage, g.hold, g.holdName, g.stage - 5, objective, ours ? "agrees" : other.empty() ? "names no hold" : "names " + other,
                    letterNames ? "names" : "doesn't name", g.body);
            }
            std::string detail = std::format("{} stages, {} holds; each Jarl's letter names its hold {}/{}; the quest's objectives agree {}/{}", guesses.size(),
                guesses.size(), named, guesses.size(), agree, guesses.size());
            if (silent) detail += std::format(" ({} name no hold)", silent);
            if (!quest) detail += " (FavorJarlsMakeFriends not found)";
            for (const auto& d : disagree) detail += "; " + d;
            Say("guesses", named == guesses.size() && disagree.empty() ? Result::Pass : Result::Fail, detail);
            Next(8);
        }

        // ---- 6. cleanup ------------------------------------------------------------------------------------------

        void Finish();

        void StepCleanup()
        {
            auto&                    run = *g_run;
            std::vector<std::string> left;
            if (AnyBookOpen()) CloseBook();
            // the letter books handed over
            for (const auto& b : run.books) {
                auto* bound = RE::TESForm::LookupByID<RE::TESBoundObject>(b.form);
                if (bound) Player()->RemoveItem(bound, 1, RE::ITEM_REMOVE_REASON::kRemove, nullptr, nullptr);
            }
            // everything placed while it ran: the trophy's three parts, any poster a nearby spot put up, the run's own
            std::vector<RE::FormID> refs = run.made;
            for (const auto& p : saves::Placed().items)
                if (!run.placedBefore.contains(p.id)) refs.push_back(p.ref);
            for (const auto id : refs)
                if (!Gone(id)) placement::Remove(Ref(id), "the self-test's");
            PutBountyBack();
            if (run.bountyChanged) left.push_back(std::format("{}'s bounty couldn't be put back", run.hold));
            // the records, as they were
            const auto failed = saves::PutBack(run.snapshot);
            if (!failed.empty()) left.push_back("records not put back: " + failed);
            std::string differ;
            for (const auto& now : saves::Take().records) {
                const auto it = std::ranges::find(run.snapshot.records, now.type, &saves::Snapshot::Record::type);
                if (it == run.snapshot.records.end() || it->bytes != now.bytes) {
                    std::string tag;
                    for (int i = 3; i >= 0; --i) tag += static_cast<char>((now.type >> (8 * i)) & 0xFF);
                    differ += (differ.empty() ? "" : ", ") + tag;
                }
            }
            if (!differ.empty()) left.push_back("records differ from before: " + differ);
            if (!run.hold.empty() && !posters::ArtFor(run.hold)) textures::Forget("poster:" + run.hold);  // no poster of this save's
            posterwalls::Update("the self-test's clean-up");
            hub::Refresh();
            WaitFor(3.0, [refs] { return std::ranges::all_of(refs, Gone); }, [refs, left, books = run.books](bool a_gone) mutable {
                if (!a_gone)
                    for (const auto id : refs)
                        if (!Gone(id)) left.push_back(std::format("{:08X} is still in the world", id));
                for (const auto& b : books) {
                    auto* bound = RE::TESForm::LookupByID<RE::TESBoundObject>(b.form);
                    const auto counts = Player()->GetInventoryCounts();
                    if (const auto it = counts.find(bound); bound && it != counts.end() && it->second > 0) left.push_back(std::format("letter book {} is still in the pack", b.book));
                }
                Say("cleanup", left.empty() ? Result::Pass : Result::Fail,
                    left.empty() ? std::format("{} placed thing{} gone, {} letter book{} taken back, every Keepsakes record as it was", refs.size(), refs.size() == 1 ? "" : "s",
                                       books.size(), books.size() == 1 ? "" : "s") :
                                   [&] {
                                       std::string s;
                                       for (const auto& l : left) s += (s.empty() ? "" : "; ") + l;
                                       return s;
                                   }());
                Finish();
            });
        }

        void Finish()
        {
            if (!g_run) return;
            const auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now() - g_run->began).count();
            const auto line = g_run->report.Done(static_cast<std::uint64_t>(ms));
            logger::info("{}", line);
            if (g_run->hosted && g_host) {
                // DovahHub writes its own DONE line from our reports, then moves on
                hub::Api()->FinishSelfTest(hub::Module());
                if (g_run->closedHub) hub::Api()->OpenTab("settings");  // back where the run was started
            }
            if (g_run->done) g_run->done(line);
            g_run.reset();
            g_running = false;
        }

        // the step after a_done (its index in kSteps): run unless the time is spent, when only cleanup is left
        void Next(std::size_t a_done)
        {
            if (!g_run) return;
            const auto run = g_run->id;
            // a frame between steps, so what one placed or opened settles before the next looks
            gamethread::Later("self-test step", [run, a_done] {
                if (!Alive(run)) return;
                for (std::size_t i = a_done; i < kSteps.size(); ++i) {
                    const auto step = kSteps[i].id;
                    if (step != "cleanup" && Clock::now() - g_run->began > kBudget) {
                        Say(step, Result::Skip, "out of time: the run has a 180 s limit");
                        continue;
                    }
                    logger::info("Self-test: {} ({})", step, kSteps[i].what);
                    try {
                        if (step == "trophy") StepTrophy();
                        else if (step == "poster") StepPoster();
                        else if (step == "letter-open") StepLetterOpen();
                        else if (step == "letter-write") StepLetterWrite();
                        else if (step == "correspondence") StepCorrespondence();
                        else if (step == "courier") StepCourier();
                        else if (step == "noticed") StepNoticed();
                        else if (step == "guesses") StepGuesses();
                        else StepCleanup();
                    } catch (const std::exception& e) {
                        Say(step, Result::Fail, std::string("stopped by an error: ") + e.what());
                        if (step == "cleanup") Finish();
                        else Next(i + 1);
                    }
                    return;
                }
            });
        }

        // DovahHub's Diagnostics: on the game thread
        void OnHostStart(const char* a_runJson, void*)
        {
            const auto info = ParseRun(a_runJson ? a_runJson : "");
            gamethread::Run("self-test (DovahHub)", [info] {
                std::string why;
                if (!Start(std::format("DovahHub's Diagnostics (run {}, {})", info.runId.empty() ? "?" : info.runId, info.lang.empty() ? "en" : info.lang), why)) {
                    logger::info("{}", Line("start", Result::Fail, why));
                    if (g_host) {
                        hub::Api()->ReportSelfTestStep(hub::Module(), StepJson("start", Result::Fail, why).c_str());
                        if (!g_run || !g_run->hosted) hub::Api()->FinishSelfTest(hub::Module());
                    }
                    return;
                }
                g_run->hosted = true;
                // DovahHub's page is open (runJson's hubOpen) and pauses the game: the letter has to open as a note
                // in front of it, so DovahHub is closed for our turn and Settings opened again after (DovahHub_API.h
                // allows this; the run carries on while it is closed)
                auto* hub = hub::Api();
                if ((info.hubOpen || hub->IsOpen()) && hub->Close() == DOVAHHUB_API::Result::Ok) {
                    g_run->closedHub = true;
                    logger::info("Self-test: DovahHub closed for Keepsakes' turn; Settings opens again at the end");
                }
            });
        }
    }

    bool Running() { return g_running.load(); }

    bool Start(std::string_view a_by, std::string& a_why, std::function<void(const std::string&)> a_done)
    {
        if (g_run) {
            a_why = "a run started by " + g_run->by + " is still going";
            return false;
        }
        auto* player = Player();
        if (!player || !player->GetParentCell() || !player->Is3DLoaded()) {
            a_why = "no game is loaded";
            return false;
        }
        g_run = std::make_unique<Run>();
        g_run->id = g_nextRun++;
        g_run->by = std::string(a_by);
        g_run->began = Clock::now();
        g_run->done = std::move(a_done);
        g_run->snapshot = saves::Take();
        for (const auto& p : saves::Placed().items) g_run->placedBefore.insert(p.id);
        g_running = true;
        logger::info("Self-test: started by {}; {} Keepsakes records copied to be put back at the end. Use a save you can throw away.", g_run->by,
            g_run->snapshot.records.size());
        // DKS-30: every step drives Keepsakes' own calls, not the tab, so the run is the same without DovahHub
        if (!hub::Available()) logger::info("Self-test: DovahHub isn't running for Keepsakes; every step still runs (none needs the tab)");
        Next(0);
        return true;
    }

    void Install()
    {
        auto* hub = hub::Api();
        if (hub && hub::Module() && DOVAHHUB_API::HasSelfTest(hub)) {
            const auto result = hub->RegisterSelfTest(hub::Module(), &OnHostStart, nullptr);
            g_host = result == DOVAHHUB_API::Result::Ok;
            logger::info("Self-test: DovahHub's Diagnostics {} ({})", g_host ? "can run it" : "refused it", static_cast<int>(result));
        } else {
            logger::info("Self-test: not listed in DovahHub's Diagnostics ({}); /keepsakes selftest or [Debug] bSelfTest=1 start it",
                !hub ? "DovahHub isn't installed" : !hub::Module() ? "the Keepsakes module wasn't registered" : "DovahHub before 0.98.0 has no self-test runner");
        }
        // a save loading mid-run: its steps are dropped with the last save's jobs, so the run ends here
        saves::OnForget([] {
            if (!g_run) return;
            Say("cleanup", Result::Fail, "another save began loading during the run: nothing was put back (that save was left as it was)");
            Finish();
        });
        if (hub::Current().selfTest) {
            logger::info("Self-test: [Debug] bSelfTest=1: it runs once, ten seconds after the first save loads");
            saves::OnLoaded([] {
                if (g_iniStarted) return;
                g_iniStarted = true;
                std::thread([] {
                    std::this_thread::sleep_for(std::chrono::seconds(10));
                    gamethread::Run("self-test (INI)", [] {
                        std::string why;
                        if (!Start("DovahHubKeepsakes.ini [Debug] bSelfTest=1", why)) {
                            logger::info("Self-test: not started: {}", why);
                            return;
                        }
                        hub::ClearSelfTestFlag();  // one run per setting of the flag (the suite's rule)
                    });
                }).detach();
            });
        }
    }
}
