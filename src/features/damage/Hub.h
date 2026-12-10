#pragma once

#include <filesystem>
#include <string_view>

namespace dovah::hub
{
    // kDataLoaded, after the config is loaded: the tab, its settings and its self-test, with DovahHub's registry in-process.
    void Register(const std::filesystem::path& iniPath);
    // DovahHub on Magelight can say NotReady at kDataLoaded, so loads try again
    void Retry(std::string_view when);
    // "registered", "not found" or "not registered yet", for the start-up summary
    [[nodiscard]] std::string_view State();

    // The self-test's DovahHub calls (game thread). Without DovahHub they do nothing and say no.
    [[nodiscard]] bool Found();
    [[nodiscard]] bool Registered();
    [[nodiscard]] bool IsOpen();
    // DovahHub 0.95 and later can close its page
    [[nodiscard]] bool CanClose();
    void Close();
    // DovahHub's Result as a number, 0 for Ok
    int OpenTab(const char* id);
    void Push(const char* json);
    // DovahHub 0.98: one step of a run DovahHub started, and the end of it
    void ReportSelfTestStep(const std::string& stepJson);
    void FinishSelfTest();
    // bSelfTest back to false, in the running settings, the page's and the INI; false when the INI couldn't be written
    bool ClearSelfTestFlag();
}
