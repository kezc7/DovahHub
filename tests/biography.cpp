#include "BiographyState.h"
#include <iostream>
#include <limits>
#include <stdexcept>
using namespace DovahHub::Biography;
int checks=0;
void Check(bool value,const char* label) { if(!value) throw std::runtime_error(label); ++checks; }
Event Make(std::string kind="level",unsigned value=5) {
    Event e; e.kind=kind; e.value=value; e.subject="A Mod Quest"; e.subjectId="Mod.esp|0x00000800";
    e.locationId="Mod.esp|0x00000801"; e.location="A Mod Town"; e.region="A Mod Region";
    e.days=10; e.date="Morndas, 1st of Last Seed"; return e;
}
void Run() {
    Check(ClassifyQuest({true,true,false,false,0})==QuestClass::PlayerFacing,"journal quest is player-facing");
    Check(ClassifyQuest({true,false,false,false,8})==QuestClass::Background,"a quest type alone isn't the journal");
    Check(ClassifyQuest({true,false,true,false,0})==QuestClass::Background,"a named Story Manager quest off the journal is background");
    // A mod's hidden quest: named, typed misc or none, never in the journal ("MCM Quest Menu").
    Check(IsHiddenQuest(ClassifyQuest({true,false,false,false,6})) && IsHiddenQuest(ClassifyQuest({true,false,false,false,0})),"a hidden mod quest stays out");
    Check(ClassifyQuest({true,true,true,false,6})==QuestClass::PlayerFacing,"a misc quest in the journal counts");
    Check(IsHiddenQuest(ClassifyQuest({false,false,true,false,0})),"an unnamed story-manager encounter is hidden");
    Check(ClassifyQuest({false,false,false,true,0})==QuestClass::Technical,"excluded technical quest is hidden");
    Check(ClassifyQuest({true,true,false,true,0})==QuestClass::PlayerFacing,"a journal entry outweighs the export flag");
    Check(ClassifyQuest({true,false,false,false,0})==QuestClass::Background,"off the journal is background");
    Check(ClassifyQuest({true,true,false,false,8})==QuestClass::PlayerFacing,"child wording does not hide a real quest");
    Check(ClassifyQuest({true,true,false,false,6})==QuestClass::PlayerFacing,"animal and bandit wording does not hide a real quest");
    Check(ClassifyQuest({true,true,false,false,0})==QuestClass::PlayerFacing,"alias wording alone does not hide a quest");
    Check(NaturalQuestName("  The Golden Claw  ")=="The Golden Claw","quest names are trimmed");
    Check(NaturalQuestName("Quest Alias NPC")=="Quest Alias NPC","names are not guessed to be technical");
    {
        Store historical; historical.options.enabled=true;
        auto internal=Make("quest-start"); internal.subject="Quest Alias NPC"; internal.subjectId="Skyrim.esm|0x42"; internal.questClass="technical";
        Check(historical.Record(internal),"historical technical quest remains stored");
        Book filtered; filtered.Sync(historical,"Ada");
        Check(filtered.Entries().size()==1 && filtered.Chapters().empty() && filtered.Entries()[0]["hidden"],"historical technical quest is hidden from chapters");
        Check(filtered.Markdown(historical,"Ada").find("Quest Alias NPC")==std::string::npos,"Markdown omits hidden technical identifiers");
        internal.questClass="unknown"; Store legacy; Check(legacy.Record(internal),"legacy event remains recordable");
        Book legacyBook; legacyBook.Sync(legacy,"Ada"); Check(!legacyBook.Entries()[0]["hidden"],"legacy event without classification is preserved");
        auto reclassified=Json::parse(legacy.Encode()); reclassified["events"][0]["questClass"]="background";
        Store migrated; Check(migrated.Decode(reclassified.dump()),"historical classification reloads");
        Book migratedBook; migratedBook.Sync(migrated,"Ada"); Check(migrated.events[0].id==legacy.events[0].id && migrated.events[0].days==legacy.events[0].days && migratedBook.Chapters().empty(),"reclassification keeps event identity and hides only presentation");
    }
    Store store; Book book;
    Check(Store{}.options.enabled && !Store{}.options.chosen,"on by default");
    store.options.enabled=false; Check(!store.Record(Make()),"turned off stops recording"); book.Sync(store,"Ada"); Check(book.Chapters().empty(),"empty book");
    store.options.enabled=true; store.options.categories=Quests;
    Check(!store.Record(Make()),"category exclusion");
    auto e=Make("begin",20); e.key="begin"; e.race="Nord"; e.subject="Ada";
    Check(store.Record(e),"identity baseline independent of categories"); Check(!store.Record(e),"baseline deduplicated");
    Check(Narrate(e,"first","Ada").find("Earlier adventures are not reconstructed")!=std::string::npos,"no retrospective fiction");
    Check(store.Record(Make("quest-start")),"mod-added quest start"); Check(!store.Record(Make("quest-start")),"duplicate start");
    e=Make("quest-stage",30); e.detail="A journal entry.";
    Check(store.Record(e),"journal stage"); Check(!store.Record(e),"duplicate stage");
    Check(store.Record(Make("quest-complete")),"completion distinct from progression"); Check(!store.Record(Make("quest-complete")),"duplicate completion");
    Check(store.Record(Make("quest-start")),"repeatable quest new run"); Check(store.Record(e),"stage in repeated run");
    Check(store.Record(Make("quest-complete")),"completion in repeated run");
    e=Make("quest-stop"); e.subjectId="Other.esp|0x00000800"; Check(store.Record(e),"unexplained stop");
    Check(Narrate(e,"third","Ada").find("No reason")==std::string::npos && Narrate(e,"third","Ada").find("reported")==std::string::npos,"stop avoids diagnostic wording");
    e.kind="quest-fail"; Check(store.Record(e),"explicit failure");
    Check(Narrate(e,"first","Ada").find("ended in failure")!=std::string::npos,"failure wording");
    store.options.categories=All;
    e=Make(); e.key="test-level"; Check(store.Record(e),"level milestone"); Check(!store.Record(e),"key duplicate");
    e.key="invalid"; e.days=std::numeric_limits<double>::infinity(); Check(!store.Record(e),"nonfinite days rejected");
    e.days=-1; Check(!store.Record(e),"negative days rejected"); e.days=0; e.subject=std::string(193,'x'); Check(!store.Record(e),"bounded name");
    e=Make("made-up"); Check(!store.Record(e),"unknown kind");
    e=Make(); e.detail=std::string("a\0b",3); Check(!store.Record(e),"embedded NUL rejected");
    e=Make("soul"); e.subjectId.clear(); Check(store.Record(e),"unknown source still recorded");
    Check(Narrate(e,"first","Ada")=="I claimed another dragon soul.","soul wording states only the observed gain");
    Check(Narrate(e,"third","Ada")=="Ada claimed another dragon soul.","third-person soul wording");
    Check(Narrate(e,"chronicle","Ada")=="Another dragon soul was claimed.","chronicle soul wording");
    auto resurrected=Make("named-death"); resurrected.subject="A Resurrected NPC"; resurrected.key="death-recorded";
    Check(Narrate(resurrected,"first","Ada")=="I killed A Resurrected NPC.","death text uses what was recorded, not the actor now");
    Store unknownQuest; unknownQuest.options.enabled=true; auto modQuest=Make("quest-start"); modQuest.subject="A Child of the North"; modQuest.questClass="unknown";
    Check(unknownQuest.Record(modQuest),"unknown mod quest remains recorded"); Book unknownBook; unknownBook.Sync(unknownQuest,"Ada");
    Check(!unknownBook.Entries()[0]["hidden"],"unknown mod quest is not silently excluded");
    e=Make("discovery"); e.days=1; Check(store.Record(e),"clock rewind retains arrival order");
    book.Sync(store,"Ada"); Check(book.Entries().size()==store.events.size(),"all ordered records generated");
    for(std::size_t i=0;i<store.events.size();++i) Check(book.Entries()[i]["id"]==i+1,"stable contiguous observation ordering");
    const auto original=book.Entries(); book.Sync(store,"Ada"); Check(original==book.Entries(),"unchanged sync stable");
    e=Make("level",40); e.key="new-level"; Check(store.Record(e),"incremental append"); book.Sync(store,"Ada");
    Check(book.Entries()[original.size()-1]==original.back(),"append leaves earlier prose unchanged");
    store.options.perspective="third"; book.Sync(store,"Ada"); Check(book.Entries().back()["text"]=="Ada reached level 40.","third person regeneration");
    store.options.perspective="chronicle"; book.Sync(store,"Ada"); Check(book.Entries().back()["text"]=="Ada reached level 40.","chronicle regeneration");
    book.Sync(store,"Bryn"); Check(book.Entries().back()["text"]=="Bryn reached level 40.","name change rebuilds generated view only");
    const auto wire=store.Encode(); Store loaded; Check(loaded.Decode(wire),"schema-one roundtrip"); Check(loaded.Encode()==wire,"events and options kept");
    auto oldWire=Json::parse(wire); for(auto& row:oldWire["events"]) row.erase("questClass"); Store oldLoaded;
    Check(oldLoaded.Decode(oldWire.dump()) && oldLoaded.events.front().questClass=="unknown","old story records migrate without inventing classification");
    e=Make("quest-start"); Check(loaded.Record(e),"quest cycles survive load"); Check(loaded.Record(Make("quest-complete")),"repeat completion survives load");
    auto bad=Json::parse(wire); const auto before=loaded.Encode();
    const auto reject=[&](const Json& value,const char* label) { Check(!loaded.Decode(value.dump()) && loaded.Encode()==before,label); };
    bad["schema"]=2; reject(bad,"unsupported schema atomic rejection"); bad=Json::parse(wire);
    bad["events"][0]["id"]=-1; reject(bad,"negative ID rejected"); bad=Json::parse(wire);
    bad["events"][1]["id"]=1; reject(bad,"duplicate IDs rejected"); bad=Json::parse(wire);
    bad["events"][1]["key"]="begin"; reject(bad,"duplicate keys rejected"); bad=Json::parse(wire);
    bad["events"][1]["days"]="today"; reject(bad,"nonnumeric clock rejected"); bad=Json::parse(wire);
    bad["options"]["enabled"]=1; reject(bad,"options type validation"); bad=Json::parse(wire);
    bad["options"]["categories"]=-1; reject(bad,"negative category rejected"); bad=Json::parse(wire);
    bad["options"]["perspective"]="bogus"; reject(bad,"unknown provider rejected");
    Check(!loaded.Decode("{") && loaded.Encode()==before,"corrupt JSON leaves state intact");
    Check(!loaded.Decode(std::string(kMaxBytes+1,' ')),"oversized record rejected before parse");
    // Missing/deleted forms never need to be resolved when reading an old biography.
    Store index; index.options.enabled=true;
    e=Make("named-death"); e.subject="Same Name"; e.race="Breton"; e.affiliation="A Guild"; e.key="death-one"; Check(index.Record(e),"named death metadata");
    e.subjectId="Different.esp|0x00000800"; e.key="death-two"; Check(index.Record(e),"namesake separate stable identity");
    e=Make("discovery"); e.key="marker-one"; Check(index.Record(e),"unknown marker one"); e.key="marker-two"; Check(index.Record(e),"unknown marker two");
    Book indexed; indexed.Sync(index,"Ada"); Check(indexed.People().size()==2,"people index uses IDs not names");
    Check(indexed.Places().size()==3,"known location and unknown discovery markers not conflated");
    Check(indexed.People()[0]["context"]=="I killed this person.","natural death context");
    e=Make("quest-stage",40); e.detail="<script>*invented* [link](url)"; Check(index.Record(e),"markup kept as plain text");
    indexed.Sync(index,"Ada"); auto markdown=indexed.Markdown(index,"Ada [test]");
    Check(markdown.find("Ada \\[test\\]")!=std::string::npos && markdown.find("\\<script\\>\\*invented\\*")!=std::string::npos,"Markdown metadata escaped");
    index.options.dates=false; Check(indexed.Markdown(index,"Ada").find("Morndas")==std::string::npos,"dates option honored in export");
    index.options.enabled=false; const auto retained=index.Encode(); Check(!index.Record(Make()),"disable preserves and stops collection"); Check(index.Encode()==retained,"disable does not erase biography");
    const auto boundary=index.generation; index.Clear(); indexed.Sync(index,"Other");
    Check(index.events.empty() && index.options.enabled && index.generation>boundary && indexed.People().empty() && indexed.Places().empty(),"new character clears all own caches");
    Check(index.Decode(wire),"reload existing biography"); indexed.Sync(index,"Ada");
    auto alternate=Json::parse(wire); alternate["events"][0]["subject"]="Other";
    Check(index.Decode(alternate.dump()),"same-length alternate save"); indexed.Sync(index,"Other");
    Check(indexed.Entries()[0]["subject"]=="Other","same count load still rebuilds cache");
    Store huge; huge.options.enabled=true;
    for(unsigned i=0;i<kMaxEvents;++i) { e=Make("level",i); e.key="large:"+std::to_string(i); Check(huge.Record(e),"large history append"); }
    e.key="overflow"; Check(!huge.Record(e) && huge.dropped==1 && huge.events.front().id==1,"capacity retains oldest history");
    Check(huge.Encode().size()<kMaxBytes,"maximum-count save bounded");
    Book largeBook; largeBook.Sync(huge,"Ada"); Check(largeBook.Entries().size()==kMaxEvents && largeBook.Chapters().size()<=256,"large generation bounded");
    huge.options.chapters=false; largeBook.Sync(huge,"Ada"); Check(largeBook.Chapters().size()==1,"automatic chapters disabled");
    Store fat; fat.options.enabled=true;
    for(unsigned i=0;i<kMaxEvents;++i) {
        e=Make("level",i); e.key=std::string(700,'k')+std::to_string(i); e.detail=std::string(1024,'d'); e.subject=std::string(192,'n');
        e.race=std::string(160,'r'); e.affiliation=std::string(160,'f'); e.locationId=std::string(320,'l'); e.subjectId=std::string(320,'s');
        e.location=std::string(192,'p'); e.region=std::string(192,'h'); e.date=std::string(128,'t');
        if(!fat.Record(e)) break;
    }
    Check(fat.events.size()<kMaxEvents && fat.dropped==1 && fat.Encode().size()<kMaxBytes,"byte budget enforced independently of count");
    Store fatLoad; Check(fatLoad.Decode(fat.Encode()),"byte-budget history reloads");
    // On by default, unless the player turned it off.
    {
        auto old=Json::parse(wire); old["options"]["enabled"]=false; old["options"].erase("chosen"); old.erase("known"); old.erase("baselined");
        Store upgraded; Check(upgraded.Decode(old.dump()) && upgraded.options.enabled && !upgraded.baselined,"a story never turned on now records (old record shape)");
        old["options"]["chosen"]=true; Check(upgraded.Decode(old.dump()) && !upgraded.options.enabled,"a story you turned off stays off");
        old["options"]["categories"]=31; Check(upgraded.Decode(old.dump()) && upgraded.options.categories==All,"life bit accepted, saved mask stays at 15");
        Check(Json::parse(upgraded.Encode())["options"]["categories"]==15,"older versions can still read the options");
    }
    // Life events: facts already true when the story begins are remembered, not told.
    {
        Store life; life.options.enabled=true;
        std::vector<LifeFact> facts{ {"spouse:Skyrim.esm|0x1","marriage","Ysolda","Skyrim.esm|0x1"}, {"home:Skyrim.esm|0x2","home","Breezehome","Skyrim.esm|0x2"} };
        Check(life.Notice(facts).empty() && life.baselined && life.known.size()==2,"baseline is silent");
        Check(life.Notice(facts).empty(),"known facts are not told again");
        facts.push_back({"child:Skyrim.esm|0x3","adoption","Lucia","Skyrim.esm|0x3","adopted"});
        LifeFact joined{"companion:Skyrim.esm|0x4","companion","Lydia","Skyrim.esm|0x4"}; joined.days=3.5; joined.date="Sundas, 3rd"; joined.place="Whiterun"; facts.push_back(joined);
        LifeFact tier{"milestone:Wanderer:3","milestone","Wanderer III","","places discovered"}; tier.value=152; facts.push_back(tier);
        facts.push_back({"bad","made-up","X"});
        const auto told=life.Notice(facts);
        Check(told.size()==3 && told[0].kind=="adoption" && told[0].key=="life:child:Skyrim.esm|0x3","new facts become events");
        Check(told[1].days==3.5 && told[1].date=="Sundas, 3rd" && told[1].location=="Whiterun","the other tab's own date is kept");
        for (auto e:told) Check(life.Record(e),"life events record whatever the category mask");
        Check(!life.Record(told[0]),"life events deduplicated");
        Check(Narrate(told[0],"first","Ada")=="I adopted Lucia.","adoption wording");
        Check(Narrate(told[1],"third","Ada")=="Lydia began travelling with Ada.","companion wording");
        Check(Narrate(told[2],"first","Ada")=="I earned Wanderer III, with 152 places discovered.","milestone wording");
        Event wed; wed.kind="marriage"; wed.subject="Ysolda"; Check(Narrate(wed,"first","Ada")=="I married Ysolda.","marriage wording");
        Event home; home.kind="home"; home.subject="Breezehome"; Check(Narrate(home,"third","Ada")=="Breezehome became Ada's home.","home wording");
        Event born; born.kind="adoption"; born.subject="Erik"; Check(Narrate(born,"first","Ada")=="I welcomed Erik into the family.","a child not adopted");
        Store reloaded; Check(reloaded.Decode(life.Encode()) && reloaded.known==life.known && reloaded.baselined,"known facts survive the save");
        life.options.enabled=false; Check(life.Notice({{"spouse:New","marriage","Someone"}}).empty(),"nothing noticed while off");
    }
    // Chapters take their title from the biggest moment.
    {
        Store titled; titled.options.enabled=true; Book named;
        auto begin=Make("begin",1); begin.key="begin"; begin.subject="Ada"; Check(titled.Record(begin),"begin");
        auto level=Make("level",5); level.key="t-level"; Check(titled.Record(level),"level");
        named.Sync(titled,"Ada"); Check(named.Chapters()[0]["title"]=="A record begins","small moments keep the first chapter's name");
        auto done=Make("quest-complete"); done.subject="The Golden Claw"; done.subjectId="Skyrim.esm|0x10"; Check(titled.Record(done),"quest");
        auto dragon=Make("dragon"); dragon.subject="Mirmulnir"; dragon.key="t-dragon"; Check(titled.Record(dragon),"dragon");
        auto later=Make("named-death"); later.subject="Someone"; later.key="t-death"; Check(titled.Record(later),"lesser moment after");
        named.Sync(titled,"Ada"); Check(named.Chapters()[0]["title"]=="The Fall of Mirmulnir","biggest moment names it");
        auto generic=Make("dragon"); generic.subject="Blood Dragon"; generic.location="Kynesgrove"; Check(Title(generic)=="The Dragon at Kynesgrove","a dragon with no name");
        auto start=Make("quest-start"); start.subject="The Golden Claw"; start.questClass="player-facing";
        Check(Title(done)=="The Golden Claw" && Title(start)=="The Golden Claw" && Title(begin).empty(),"quest titles stay natural");
        auto technical=start; technical.questClass="technical"; Check(Title(technical).empty(),"technical quests cannot title chapters");
    }
    // Other mods' moments (AddStoryEvent): checked, saved as milestones an older build reads, told by kind.
    {
        std::string why;
        auto horse=ReadModuleMoment("stable",R"({"key":"horse:Skyrim.esm|0x109C5","kind":"joined","subject":"Frost","detail":"from Riften's stables","date":12.5,"photo":true})",&why);
        Check(horse && horse->kind=="joined" && horse->days==12.5 && horse->photo,"a horse joins");
        Check(horse->event.kind=="milestone" && horse->event.key=="module:stable:horse:Skyrim.esm|0x109C5" && horse->event.source=="module:stable:joined","stored as a milestone");
        Check(IsModuleEvent(horse->event) && ModuleIdOf(horse->event)=="stable" && ModuleKindOf(horse->event)=="joined","read back as the module's");
        Check(Narrate(horse->event,"first","Ada")=="Frost joined me, from Riften's stables.","first person");
        Check(Narrate(horse->event,"third","Ada")=="Frost joined Ada, from Riften's stables.","third person");
        Check(Title(horse->event)=="Frost Joins the Road" && Rank(horse->event)==50,"title and rank");
        auto forge=ReadModuleMoment("works",R"({"key":"forge:1","kind":"built","subject":"a Dwemer forge"})",&why);
        Check(forge && Narrate(forge->event,"first","Ada")=="I built a Dwemer forge." && ModuleCategory("built")==Progress,"built, a progress moment");
        auto line=ReadModuleMoment("pets",R"({"key":"pet:1","kind":"note","text":"Mittens slept on my bedroll.","subject":"Mittens"})",&why);
        Check(line && line->event.source=="module:pets:note:line" && Narrate(line->event,"third","Ada")=="Mittens slept on my bedroll." && Title(line->event).empty(),"a module's own line, used as is");
        Check(ModuleCategory("found")==Exploration && ModuleCategory("defeated")==Combat && ModuleCategory("lost")==Life && !ModuleCategory("level"),"categories");
        Check(!ReadModuleMoment("pets",R"({"kind":"joined","subject":"Mittens"})",&why) && !why.empty(),"a key is required");
        Check(!ReadModuleMoment("pets",R"({"key":"x","kind":"level","subject":"Mittens"})",&why),"DovahHub's own kinds are not a module's");
        Check(!ReadModuleMoment("pets",R"({"key":"x","kind":"note","subject":"Mittens"})",&why),"a note needs text");
        Check(!ReadModuleMoment("pets",R"({"key":"x","kind":"joined"})",&why),"no subject and no text");
        Check(!ReadModuleMoment("pets",R"({"key":"x","kind":"joined","subject":"M","value":-1})",&why),"value range");
        Check(!ReadModuleMoment("pets",R"({"key":"x","kind":"joined","subject":"M","date":"yesterday"})",&why),"date is game days");
        Check(!ReadModuleMoment("pets",std::string(5000,' '),&why) && !ReadModuleMoment("pets","[1]",&why),"size and shape");
        // Recorded and deduplicated by key; saved and read back; a book files it under its category.
        Store moments; moments.options.enabled=true; Book book;
        auto event=horse->event; event.days=12.5; event.date="Morndas"; Check(moments.Record(event),"recorded");
        Check(!moments.Record(event),"the same key is told once");
        Store again; Check(again.Decode(moments.Encode()) && again.events.size()==1 && IsModuleEvent(again.events[0]),"survives the save");
        book.Sync(again,"Ada");
        const auto& row=book.Entries()[0];
        Check(row["kind"]=="module" && row["module"]=="stable" && row["moduleKind"]=="joined" && row["category"]==Life && book.Counts().value("module",0u)==1,"the page sees the module's kind");
    }
    Check(NarrateTravel({"Riften","Shor's Stone","Fort Greenwall"},"the Rift","first","Ada")=="I explored the Rift, discovering Riften, Shor's Stone and Fort Greenwall.","three places");
    Check(NarrateTravel({"A","B","C","D","E"},"","third","Ada")=="Ada travelled on, discovering A, B, C and 2 more places.","more places, no common place");
    Check(NarrateTravel({"A","B","C","D"},"","chronicle","Ada")=="The road led on through A, B, C and 1 more place.","one more place");
    {
        // DHUB-165: a store filled to its byte cap stays there: facts noticed afterwards never push it past the cap,
        // so the next event is still refused and the story still fits the save.
        Store full; full.options.enabled=true; full.options.categories=All;
        std::size_t added=0;
        for (std::size_t i=0; i<kMaxEvents; ++i) {
            auto big=Make("level",1); big.key=std::to_string(i)+std::string(700,'k'); big.subjectId=std::string(320,'s');
            big.subject=std::string(192,'n'); big.race=std::string(160,'r'); big.affiliation=std::string(160,'a');
            big.detail=std::string(1024,'d'); big.source=std::string(256,'o'); big.locationId=std::string(320,'l');
            big.location=std::string(192,'p'); big.region=std::string(192,'g'); big.date=std::string(128,'t');
            if (!full.Record(big)) break;
            ++added;
        }
        Check(added>0 && added<kMaxEvents && full.dropped==1,"the byte cap, not the event cap, stopped it");
        std::vector<LifeFact> facts;
        for (int i=0; i<200; ++i) facts.push_back({"spouse:"+std::to_string(i)+std::string(300,'f'),"marriage","Someone","x","","","",-1,0});
        full.Notice(facts);  // the first notice remembers them
        auto more=Make("level",1); more.key="after the facts";
        Check(!full.Record(more) && full.dropped==2,"still full after facts were noticed");
        Check(full.Encode().size()<=kMaxBytes,"the story still fits the save");
        Store reread; Check(reread.Decode(full.Encode()) && reread.events.size()==added,"and reads back whole");
    }
    // DHUB-255: a life fact's text is cut on a whole UTF-8 character, so the story still loads; and a story saved with a
    // character cut in two (U+FFFD past the limit) loads with that field cut again, instead of losing every event.
    {
        Store life; life.options.enabled=true; Check(life.Notice({}).empty() && life.baselined,"an empty baseline");
        LifeFact wed{"spouse:Mod.esp|0x5","marriage",std::string(191,'x')+"\xC3\xA9","Mod.esp|0x5",std::string(1023,'d')+"\xC3\xA9"};
        wed.days=2; wed.date=std::string(127,'t')+"\xE9\xBE\x8D"; wed.place=std::string(190,'p')+"\xE9\xBE\x8D";
        const auto told=life.Notice({wed});
        Check(told.size()==1 && told[0].subject==std::string(191,'x') && told[0].detail==std::string(1023,'d') &&
            told[0].date==std::string(127,'t') && told[0].location==std::string(190,'p'),"life text cut on a whole character");
        Check(life.Record(told[0]),"the cut life event records");
        Store reread; Check(reread.Decode(life.Encode()) && reread.events.size()==life.events.size() &&
            reread.events.back().subject==std::string(191,'x'),"and the story reads back whole");
        auto old=Json::parse(life.Encode());
        old["events"].back()["subject"]=std::string(191,'x')+"\xEF\xBF\xBD";
        old["events"].back()["location"]=std::string(190,'p')+"\xEF\xBF\xBD";
        Store upgraded; Check(upgraded.Decode(old.dump()) && upgraded.events.size()==life.events.size(),"a story saved with a split character loads");
        Check(upgraded.events.back().subject==std::string(191,'x') && upgraded.events.back().location==std::string(190,'p'),
            "with the split field cut again");
    }
    std::cout<<"PASS biography: "<<checks<<" assertions (portable production store and narrative)\n";
}
int main() {
    try { Run(); } catch (const std::exception& error) { std::cerr << "FAIL biography: " << error.what() << "\n"; return 1; }
    return 0;
}
