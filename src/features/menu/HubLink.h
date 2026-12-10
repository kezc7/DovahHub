#pragma once
// DovahHub link: DovahMenu's settings on DovahHub's Settings tab (DovahHub_API.h AddSettings), and from
// DovahHub 0.98.0 its self-test in DovahHub's Diagnostics (DHUB-74).
// Optional: without DovahHub, or with one older than API version 1, nothing happens.

#include <string>

namespace DovahMenu::HubLink
{
    // SKSE kDataLoaded, after Settings::Load and Hub::Init (the hub key must be bound first).
    void Connect();
    void Refresh();

    // A self-test run that DovahHub started: each step's JSON, then the end. Nothing without DovahHub 0.98.0.
    void ReportSelfTestStep(const std::string& a_stepJson);
    void FinishSelfTest();
}
