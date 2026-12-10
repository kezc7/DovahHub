#pragma once

#include "core/Mail.h"

// Framed keepsakes in the game (DKS-62 to DKS-64): portraits ordered from the tab and hung at home, charters that come
// with the Thane's and the new home's letters, and writing boxes set down on a table. The rules and drawing are in
// src/core/Frames.h; the tab's page is "walls" (Portraits and charters).
namespace keepsakes::walls
{
    // SKSEPlugin_Load: the co-save record (FRMS); kDataLoaded: the listeners and the tab's requests
    void Register();
    void Install();

    // game thread: a letter has gone out; the Jarl's (Thane) and the steward's (a home bought) bring a charter
    void OnLetterSent(const mail::Letter& a_letter);
}
