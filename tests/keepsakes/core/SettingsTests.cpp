#include "Harness.h"

#include "core/Settings.h"

using keepsakes::Settings;

TEST("settings: an empty file gives the defaults")
{
    const auto s = Settings::FromIni("");
    CHECK(s.posters && s.trophies && s.letters);
    CHECK(s.posterWanted == 1000 && s.posterDeadOrAlive == 3000);
    CHECK(s.lettersPerDay == 1 && s.lettersPerWeek == 3);
    CHECK(!s.warrantyEveryHorse);  // once a playthrough
    CHECK(s.language == "follow");
    CHECK(s.Effective() == "en");
}

TEST("settings: what ToIni writes, FromIni reads back")
{
    Settings a;
    a.posters = false;
    a.letters = false;
    a.posterWanted = 500;
    a.posterDeadOrAlive = 2500;
    a.lettersPerDay = 2;
    a.lettersPerWeek = 5;
    a.warrantyEveryHorse = true;
    a.language = "de";
    a.lastHubLanguage = "fr";
    const auto b = Settings::FromIni(a.ToIni());
    CHECK(!b.posters && b.trophies && !b.letters);
    CHECK(b.posterWanted == 500 && b.posterDeadOrAlive == 2500);
    CHECK(b.lettersPerDay == 2 && b.lettersPerWeek == 5);
    CHECK(b.warrantyEveryHorse);
    CHECK(!b.selfTest);
    CHECK(b.language == "de" && b.lastHubLanguage == "fr");
    CHECK(b.ToIni() == a.ToIni());
}

TEST("settings: bad values and unknown keys are ignored")
{
    const auto s = Settings::FromIni("[General]\nbPosters=yes\nbTrophies=0\nsLanguage=Klingon\niWanted=-5\nwhatever=1\n");
    CHECK(s.posters);
    CHECK(!s.trophies);
    CHECK(s.language == "follow");
    CHECK(s.posterWanted == 1000);
}

TEST("settings: values are kept in range")
{
    const auto s = Settings::FromIni("iWanted=5000\niDeadOrAlive=10\niPerDay=9\niPerWeek=1\n");
    CHECK(s.posterWanted == 5000);
    CHECK(s.posterDeadOrAlive == 5000);  // never below "Wanted"
    CHECK(s.lettersPerDay == 5);
    CHECK(s.lettersPerWeek == 5);  // never below a day's
}

TEST("settings: older language values map to the suite's codes")
{
    CHECK(Settings::FromIni("sLanguage=zh-Hans").language == "zh-CN");
    CHECK(Settings::FromIni("sLanguage=German").language == "de");
    CHECK(Settings::FromIni("sLanguage=follow\nsLastHubLanguage=Japanese").Effective() == "ja");
    CHECK(Settings::FromIni("sLanguage=ko\nsLastHubLanguage=fr").Effective() == "ko");
}

TEST("settings: Windows line ends and spaces around the equals sign")
{
    const auto s = Settings::FromIni("[General]\r\n  bLetters = 0 \r\niPerWeek=4\r\n");
    CHECK(!s.letters);
    CHECK(s.lettersPerWeek == 4);
}

TEST("settings: the self-test flag is off unless [Debug] bSelfTest=1")
{
    CHECK(!Settings::FromIni("").selfTest);
    CHECK(Settings::FromIni("[Debug]\nbSelfTest=1\n").selfTest);
    CHECK(!Settings::FromIni("[Debug]\nbSelfTest=yes\n").selfTest);
    Settings a;
    a.selfTest = true;
    CHECK(Settings::FromIni(a.ToIni()).selfTest);
    CHECK(a.ToIni().find("[Debug]") != std::string::npos);
}
