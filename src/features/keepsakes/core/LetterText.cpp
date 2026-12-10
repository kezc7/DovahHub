#include "core/LetterText.h"

#include <array>

#include "core/CarePackage.h"
#include "core/Localization.h"
#include "core/Writers.h"

namespace keepsakes::mail
{
    namespace
    {
        struct Template
        {
            Trigger                         trigger;
            Voice                           voice;
            std::array<std::string_view, 2> variants;  // "" for none
        };

        // clang-format off
        constexpr std::array<Template, 37> kTemplates{ {
            { Trigger::Married, Voice::Warm, { "I heard you married {2}. I am so glad for you both. May your home be warm and your table always full.",
                                               "Word reached me that you and {2} are wed! Bring {2} to see me when you can. I want to hear everything." } },
            { Trigger::Married, Voice::Rough, { "So you married {2}. Good. Someone to watch your back when I can't.", "" } },
            { Trigger::Adopted, Voice::Warm, { "I heard you took {2} into your home. Children need someone who comes back to them. Be that for {2}.",
                                               "{2} is lucky to have you. If you ever need someone to keep an eye on the little one, send word." } },
            { Trigger::BoughtHome, Voice::Formal, { "The hold's records now show {2} in your name. The Jarl is pleased to count you among the landholders of {3}.",
                                                    "This is to confirm that {2} is yours. Keep it well, and keep the peace of {3}." } },
            { Trigger::Thane, Voice::Formal, { "By the Jarl's word you are now a Thane of {3}. Wear the title with honour; its weight is real.",
                                               "{3} has named you its Thane. The Jarl trusts you. See that the trust is earned again every day." } },
            { Trigger::KilledKin, Voice::Grieving, { "You killed {2}. I have read those words a hundred times and they still make no sense. {2} was my family.",
                                                     "{2} is in the ground because of you. I don't want your reasons. I only want you to know that someone is left to grieve." } },
            { Trigger::KilledKin, Voice::Threat, { "You killed {2}. Sleep lightly. I know your face now.",
                                                   "{2} was my blood. You won't see me coming, but you will know why." } },
            { Trigger::FollowerDied, Voice::Grieving, { "They tell me {2} died at your side. Was it quick? Did {2} say anything? Write to me, if you can bear to.",
                                                        "{2} followed you because {2} believed in you. Don't let that be for nothing." } },
            { Trigger::LongAway, Voice::Warm, { "It has been a month. The house misses you, and so do I. Come home, even for a night.",
                                                "I keep your place at the table set. Come home soon." } },
            { Trigger::LongAway, Voice::Child, { "When are you coming home? I made something for you. Please come back soon.",
                                                 "Everyone says you are busy. Come home anyway. I helped around the house all month." } },
            { Trigger::FriendRankRose, Voice::Warm, { "I don't say it enough, but I'm glad our paths crossed. You have a friend in me.",
                                                      "You once heard me say, \"{4}\" You listened. That meant more than you know." } },
            { Trigger::FriendRankRose, Voice::Rough, { "You fight well and you don't talk too much. That's rare. Call on me if you need a sword.", "" } },
            { Trigger::Milestone, Voice::Warm, { "Everyone here is talking about you: {4}! I always said you'd go far.", "" } },
            { Trigger::Milestone, Voice::Formal, { "Word of you has reached {3}: {4}. The hold is proud to have known you.", "" } },
            { Trigger::Milestone, Voice::Rough, { "Heard about it in {3}: {4}. Not bad. Not bad at all.", "" } },
            { Trigger::Posters, Voice::Warm, { "Your face is on the walls of {3}! What have you done? Write back and tell me it's a mistake.",
                                               "There's a price on your head here: {4} gold. One poster has been torn down already, but there are more. Be careful." } },
            { Trigger::Posters, Voice::Rough, { "Your face is on every wall in {3}. Lie low. The guards here have long memories.", "" } },
            // DKS-17: played straight, by a stablemaster who has heard of spam calls from no one
            { Trigger::Warranty, Voice::Rough, { "I've been trying to reach you about your horse's extended warranty. {2} is covered for thrown shoes, lame legs and a bad temper. Not dragons. Never dragons. Come by the stables before your coverage runs out.",
                                                 "This is my final notice about the extended warranty on {2}. I've sent riders. I've shouted at the road. The coverage includes hooves and the odd bandit arrow. It does not cover dragons, giants, or whatever you were doing on that mountain. Act now." } },
            // DKS-18: our own lines; they point at the famous one without repeating it
            { Trigger::Nazeem, Voice::Snob, { "So the Jarl has taken notice of you. Congratulations, I suppose. Everyone has to start somewhere, even in the Plains District. You really must come up to the Cloud District one day and see how things are done. Though you don't get up there much, do you? No. I didn't think so.",
                                              "Word in the Cloud District is that you've done rather well for yourself. By Plains District standards, of course. I would invite you up to dine, but you never seem to make it up the steps, do you? No. I suppose you wouldn't." } },
            // DKS-20: an advert, not a letter; it nods to his famous line without repeating it
            { Trigger::Belethor, Voice::Merchant, { "FOR SALE: one sister. Just kidding, I don't have a sister. But if I did... Everything's for sale at Belethor's General Goods, friend. This week only: a bucket, slightly helmet-shaped. A cheese wheel, barely rolled. Half a tankard of mead, the good half. A soul gem that is almost certainly empty. Come down to the Plains District, and bring gold. Then bring more gold.",
                                                    "FOR SALE: one sister. Just kidding, I don't have a sister. But if I did... Everything's for sale, friend. New in at Belethor's General Goods: a broom that once swept Dragonsreach, a sweet roll nobody stole, and one boot worn by a Companion. Prices are low. Morals are flexible. See you at the counter." } },
            // DKS-22: answers to the player's own letters ({4}: the first words the player wrote, or the gold sent)
            { Trigger::ReplyKeepInTouch, Voice::Warm, { "It warmed me to get your letter. Life here goes on as it always does, but it's better for knowing you think of me. Write again when the road allows.",
                                                        "Your letter found me well. You wrote, \"{4}\" I've read it twice already. Write again when the road allows." } },
            { Trigger::ReplyKeepInTouch, Voice::Formal, { "Your letter has been received, and I thank you for it. It is not every day that someone takes the trouble to write.", "" } },
            { Trigger::ReplyThank, Voice::Warm, { "There was no need to thank me, but I'm glad you did. Your letter is on my table where I can see it.",
                                                  "You wrote, \"{4}\" I'll remember that. Thank you for taking the time." } },
            { Trigger::ReplyThank, Voice::Formal, { "Your thanks are received and gladly accepted. It was no more than anyone should do.", "" } },
            { Trigger::ReplyApology, Voice::Warm, { "I read your apology. It means more than you know. Let's put it behind us.", "" } },
            { Trigger::ReplyApology, Voice::Formal, { "Your apology has been received. Words on paper are a start; I will judge the rest by what you do.", "" } },
            { Trigger::ReplyGift, Voice::Warm, { "Your gift of {4} gold arrived with your letter. You shouldn't have, but I'm grateful, and I'll put it to good use.", "" } },
            { Trigger::ReplyGift, Voice::Formal, { "I have received your letter and the {4} gold that came with it. It is generous of you, and I thank you.", "" } },
            { Trigger::Returned, Voice::Formal, { "Your letter to {2} couldn't be delivered, so I've brought it back to you, with anything you sent with it.", "" } },
            // DKS-24: an invitation ({3}: the home, {4}: the day they'll come) and a visit nobody was home for
            { Trigger::ReplyInvite, Voice::Warm, { "I'd be glad to come. I'll be at {3} on the {4}. Keep a seat by the fire for me.", "" } },
            { Trigger::ReplyInvite, Voice::Formal, { "I accept your invitation with thanks. You may expect me at {3} on the {4}.", "" } },
            { Trigger::ReplyInviteDeclined, Voice::Formal, { "I thank you for the invitation to {3}, but I must decline.", "" } },
            { Trigger::MissedVisit, Voice::Warm, { "I came to {3} on the {4}, as I said I would, but nobody was home. Another time, perhaps.", "" } },
            { Trigger::MissedVisit, Voice::Formal, { "I called at {3} on the {4}, as arranged, and found nobody at home.", "" } },
            // the voices a trigger falls back to when the writer's own has no template
            { Trigger::Adopted, Voice::Rough, { "{2} is lucky to have you. If you ever need someone to keep an eye on the little one, send word.", "" } },
            { Trigger::LongAway, Voice::Rough, { "I keep your place at the table set. Come home soon.", "" } },
            { Trigger::FollowerDied, Voice::Warm, { "{2} followed you because {2} believed in you. Don't let that be for nothing.", "" } },
        } };
        // clang-format on

        std::string_view Greeting(Voice a_voice)
        {
            switch (a_voice) {
            case Voice::Formal: return "To {0},";
            case Voice::Warm:
            case Voice::Child: return "Dear {0},";
            case Voice::Threat: return "{0}.";
            case Voice::Snob: return "My dear {0},";
            case Voice::Merchant: return "Valued customer,";
            default: return "{0},";
            }
        }

        std::string_view Signoff(const Letter& a_letter)
        {
            switch (a_letter.voice) {
            case Voice::Formal: return "Respectfully, {1}";
            case Voice::Warm: return a_letter.trigger == Trigger::LongAway ? "With love, {1}" : "Your friend, {1}";
            case Voice::Child: return "Love, {1}";
            case Voice::Rough: return "Yours, {1}";
            case Voice::Grieving: return "{1}, in grief";
            case Voice::Threat: return "Someone who remembers.";
            case Voice::Snob: return "From the Cloud District, {1}";
            case Voice::Merchant: return "{1}, Belethor's General Goods";
            }
            return "Your friend, {1}";
        }

        // DKS-24: the line an answer adds about the player's own words ({0}: the question, the name or the place)
        std::string_view AboutKey(Topic a_topic, Voice a_voice)
        {
            const bool warm = a_voice != Voice::Formal;
            switch (a_topic) {
            case Topic::Question:
                return warm ? "You asked, \"{0}\" I've thought about it, and I'd rather answer you face to face. Come and see me." :
                              "As to your question, \"{0}\", I will answer it when next we meet.";
            case Topic::Person: return warm ? "Give my regards to {0}. Tell them I asked after them." : "Please pass my respects to {0}.";
            case Topic::Place:
                return warm ? "{0}! I haven't been there in years. Tell me how it is when you write again." : "I note that you wrote of {0}. I trust it treated you well.";
            case Topic::None: break;
            }
            return {};
        }

        Writer& TheWriter()
        {
            static Writer writer;
            return writer;
        }
    }

    std::string_view BodyKey(const Letter& a_letter)
    {
        for (const auto& t : kTemplates) {
            if (t.trigger != a_letter.trigger || t.voice != a_letter.voice) continue;
            auto v = t.variants[a_letter.variant % 2];
            if (v.empty()) v = t.variants[0];
            // DKS-48: a horse with no name reads as "your horse", which only the second warranty letter can take (the
            // first opens a sentence with it)
            if (a_letter.trigger == Trigger::Warranty && a_letter.subject.empty() && !t.variants[1].empty()) v = t.variants[1];
            // a quoted line needs the line: without one, the first variant
            if (v.find("{4}") != std::string_view::npos && a_letter.extra.empty() && (a_letter.trigger == Trigger::FriendRankRose || IsAnswer(a_letter.trigger))) v = t.variants[0];
            return v;
        }
        return {};
    }

    std::vector<std::string_view> AllKeys()
    {
        std::vector<std::string_view> out;
        for (const auto& t : kTemplates)
            for (const auto v : t.variants)
                if (!v.empty()) out.push_back(v);
        out.push_back(kNoHorseName);
        for (const auto line : MilestoneLines()) out.push_back(line);
        for (const auto voice : { Voice::Formal, Voice::Warm, Voice::Rough, Voice::Child, Voice::Grieving, Voice::Threat, Voice::Snob, Voice::Merchant }) {
            out.push_back(Greeting(voice));
            Letter l;
            l.voice = voice;
            out.push_back(Signoff(l));
            l.trigger = Trigger::LongAway;
            out.push_back(Signoff(l));
        }
        for (const auto topic : { Topic::Question, Topic::Person, Topic::Place })
            for (const auto voice : { Voice::Warm, Voice::Formal }) out.push_back(AboutKey(topic, voice));
        return out;
    }

    Text Compose(const Letter& a_letter, std::string_view a_language, std::string_view a_player)
    {
        Text              text;
        const std::string horse = a_letter.trigger == Trigger::Warranty && a_letter.subject.empty() ? std::string(Translate(kNoHorseName, a_language)) : std::string();
        const std::initializer_list<std::string_view> slots = { a_player, a_letter.fromName, horse.empty() ? std::string_view(a_letter.subject) : std::string_view(horse),
            a_letter.place, a_letter.extra };
        text.greeting = Format(Greeting(a_letter.voice), a_language, slots);
        text.signoff = Format(Signoff(a_letter), a_language, slots);
        if (const auto& writer = TheWriter())
            if (auto body = writer(a_letter, a_language, a_player)) {
                text.body = std::move(*body);
                return text;
            }
        auto key = BodyKey(a_letter);
        // DKS-71: a milestone worth a letter has words of its own (src/core/Writers.cpp)
        if (a_letter.trigger == Trigger::Milestone)
            if (const auto line = MilestoneLine(a_letter.key); !line.empty()) key = line;
        if (key.empty()) {
            // a voice with no template for this news: the warm one, else the first that exists
            Letter warm = a_letter;
            warm.voice = Voice::Warm;
            key = BodyKey(warm);
            for (const auto voice : { Voice::Formal, Voice::Grieving, Voice::Rough }) {
                if (!key.empty()) break;
                warm.voice = voice;
                key = BodyKey(warm);
            }
        }
        text.body = Format(key, a_language, slots);
        // an answer shows it read the letter: what it asked, whom or where it named
        if (IsAnswer(a_letter.trigger) && a_letter.about.topic != Topic::None && !a_letter.about.what.empty())
            text.body += " " + Format(AboutKey(a_letter.about.topic, a_letter.voice), a_language, { a_letter.about.what });
        // DKS-65: a care package says what came with it
        if (a_letter.care)
            if (const auto gift = GiftOf(static_cast<Trade>(a_letter.care))) text.body += " " + Format(gift->line, a_language, {});
        return text;
    }

    std::string About(const Letter& a_letter, std::string_view a_language)
    {
        if (a_letter.about.topic == Topic::None || a_letter.about.what.empty()) return {};
        return Format(AboutKey(a_letter.about.topic, a_letter.voice), a_language, { a_letter.about.what });
    }

    namespace
    {
        std::string Escape(std::string_view a_text)
        {
            std::string out;
            for (const auto c : a_text) {
                switch (c) {
                case '&': out += "&amp;"; break;
                case '<': out += "&lt;"; break;
                case '>': out += "&gt;"; break;
                case '\n': out += "<br>"; break;
                case '\r': break;
                default: out += c; break;
                }
            }
            return out;
        }
    }

    std::string SealedPage(const Outgoing* a_letter, std::string_view a_language, std::string_view a_player)
    {
        if (!a_letter || a_letter->state != Outgoing::State::Sealed) return "<p align='center'>~</p>";
        const auto words = a_letter->text.empty() ? std::string(Translate(PurposeKey(a_letter->purpose), a_language)) : a_letter->text;
        return "<font face='$HandwrittenFont' size='20'><p align='left'>" + Escape(Format("To {0},", a_language, { a_letter->toName })) + "<br><br>" +
               Escape(words) + "<br><br>" + Escape(a_player) + "</p></font>";
    }

    std::string NotePage(const Letter* a_letter, std::string_view a_language, std::string_view a_player)
    {
        if (!a_letter || a_letter->book == Letter::kNoBook) return "<p align='center'>~</p>";
        const auto text = Compose(*a_letter, a_language, a_player);
        const auto escape = [](std::string_view a_text) { return Escape(a_text); };
        return "<font face='$HandwrittenFont' size='20'><p align='left'>" + escape(text.greeting) + "<br><br>" +
               escape(text.body) + "<br><br>" + escape(text.signoff) + "</p></font>";
    }

    void SetWriter(Writer a_writer) { TheWriter() = std::move(a_writer); }

    std::string BookName(const Letter* a_letter, std::string_view a_language)
    {
        if (!a_letter || a_letter->book == Letter::kNoBook) return std::string(Translate("Sealed letter", a_language));
        return Title(*a_letter, a_language);
    }

    std::string Title(const Letter& a_letter, std::string_view a_language)
    {
        if (a_letter.trigger == Trigger::Belethor) return Format("An advert from {0}", a_language, { a_letter.fromName });
        return Format("A letter from {0}", a_language, { a_letter.fromName });
    }

    std::string StoryLine(const Letter& a_letter, std::string_view a_language)
    {
        switch (a_letter.trigger) {
        case Trigger::Married: return Format("{0} wrote to congratulate me on my wedding.", a_language, { a_letter.fromName });
        case Trigger::Adopted: return Format("{0} wrote about the child I took in.", a_language, { a_letter.fromName });
        case Trigger::BoughtHome: return Format("{0} wrote about my new home.", a_language, { a_letter.fromName });
        case Trigger::Thane: return Format("{0} wrote to me as Thane.", a_language, { a_letter.fromName });
        case Trigger::KilledKin:
        case Trigger::FollowerDied: return Format("{0} wrote to me about the death of {1}.", a_language, { a_letter.fromName, a_letter.subject });
        case Trigger::LongAway: return Format("{0} wrote asking me to come home.", a_language, { a_letter.fromName });
        case Trigger::FriendRankRose: return Format("{0} wrote to me as a friend.", a_language, { a_letter.fromName });
        case Trigger::Milestone: return Format("{0} wrote about my deeds.", a_language, { a_letter.fromName });
        case Trigger::Posters: return Format("{0} wrote about my wanted posters.", a_language, { a_letter.fromName });
        case Trigger::Warranty: return Format("{0} wrote to me about my horse's extended warranty.", a_language, { a_letter.fromName });
        case Trigger::Nazeem: return Format("{0} wrote to congratulate me, after a fashion.", a_language, { a_letter.fromName });
        case Trigger::Belethor: return Format("{0} sent me an advert. Everything's for sale, apparently.", a_language, { a_letter.fromName });
        case Trigger::ReplyKeepInTouch:
        case Trigger::ReplyThank:
        case Trigger::ReplyApology:
        case Trigger::ReplyGift:
        case Trigger::ReplyInvite:
        case Trigger::ReplyInviteDeclined: return Format("{0} wrote back.", a_language, { a_letter.fromName });
        case Trigger::MissedVisit: return Format("{0} came to visit, but I wasn't home.", a_language, { a_letter.fromName });
        case Trigger::Returned: return Format("My letter to {0} came back undelivered.", a_language, { a_letter.subject });
        }
        return {};
    }
}
