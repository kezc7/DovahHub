// PrismaUI feasibility probe. Not part of DovahHub and never shipped.
// Opens a copy of the page (PrismaUI/views/DovahHubProbe/index.html, with the browser
// preview's test data) in PrismaUI's renderer to see what works. Shift+M shows/focuses it
// (the game pauses) and hides it again. Logs controller events the page receives, and every
// console message and uncaught error, to DovahHubPrismaProbe.log.

#include "pch.h"

#include "PrismaUI_API.h"

#include <atomic>

namespace
{
    constexpr std::string_view kName = "DovahHubPrismaProbe";
    constexpr std::uint32_t kToggleKey = 0x32;  // M, with either Shift held

    PRISMA_UI_API::IVPrismaUI1* g_prisma = nullptr;
    PRISMA_UI_API::IVPrismaUI2* g_prisma2 = nullptr;
    PrismaView g_view = 0;
    std::atomic<std::uint32_t> g_messages{ 0 };

    const char* LevelName(PRISMA_UI_API::ConsoleMessageLevel a_level)
    {
        switch (a_level) {
        case PRISMA_UI_API::ConsoleMessageLevel::Warning: return "warning";
        case PRISMA_UI_API::ConsoleMessageLevel::Error: return "ERROR";
        case PRISMA_UI_API::ConsoleMessageLevel::Debug: return "debug";
        case PRISMA_UI_API::ConsoleMessageLevel::Info: return "info";
        default: return "log";
        }
    }

    void OnConsole(PrismaView, PRISMA_UI_API::ConsoleMessageLevel a_level, const char* a_message)
    {
        if (++g_messages <= 2000) {
            SKSE::log::info("[js {}] {}", LevelName(a_level), a_message ? a_message : "");
        }
    }

    // Uncaught errors and rejected promises reach the console too, with
    // where they happened; then the test data loads; then a summary of
    // what the engine supports, for the report.
    constexpr const char* kBootScript = R"JS(
(function () {
  window.addEventListener('error', function (e) {
    console.error('uncaught: ' + e.message + ' at ' + (e.filename || '?') + ':' + e.lineno + ':' + e.colno);
  });
  window.addEventListener('unhandledrejection', function (e) {
    console.error('unhandled rejection: ' + (e.reason && e.reason.message ? e.reason.message : e.reason));
  });
  var s = document.createElement('script');
  s.src = 'probe-data.js';
  s.onload = function () { console.log('probe: test data loaded'); };
  s.onerror = function () { console.error('probe: probe-data.js failed to load'); };
  document.head.appendChild(s);
  var css = function (p, v) { try { return CSS.supports(p, v); } catch (x) { return 'n/a'; } };
  console.log('probe: engine ' + navigator.userAgent);
  console.log('probe: css mask ' + css('mask-image', 'none') + ' / -webkit-mask ' + css('-webkit-mask-image', 'none') +
    ', filter ' + css('filter', 'blur(1px)') + ', aspect-ratio ' + css('aspect-ratio', '1') + ', inset ' + css('inset', '0') +
    ', gap ' + css('gap', '1px') + ', backdrop-filter ' + css('backdrop-filter', 'blur(1px)'));
  console.log('probe: js ResizeObserver ' + (typeof ResizeObserver) + ', MutationObserver ' + (typeof MutationObserver) +
    ', DOMParser ' + (typeof DOMParser) + ', replaceChildren ' + (typeof document.body.replaceChildren) +
    ', CSS.escape ' + (window.CSS && typeof CSS.escape) + ', structuredClone ' + (typeof structuredClone) +
    ', localStorage ' + (function () { try { localStorage.setItem('probe', '1'); return 'ok'; } catch (x) { return 'blocked'; } })());
  setTimeout(function () {
    var panels = document.querySelectorAll('[data-route-panel]').length;
    var tabs = document.querySelectorAll('.hearth-route-tab').length;
    var rows = document.querySelectorAll('#inventory-list .hearth-list-row--item').length;
    console.log('probe: after 3 s -- ' + tabs + ' tabs, ' + panels + ' panels, ' + rows + ' inventory rows, page ' +
      document.documentElement.scrollWidth + 'x' + document.documentElement.scrollHeight + ', window ' + innerWidth + 'x' + innerHeight);
  }, 3000);

  // Log what PrismaUI hands the page for the controller: gamepad events, button and stick
  // changes from the Gamepad API if present, and keys in case it sends those instead.
  var budget = 400;
  var say = function (t) { if (budget-- > 0) console.log('pad: ' + t); };
  var describe = function (e) {
    var out = [];
    ['button', 'buttonIndex', 'value', 'key', 'code', 'keyCode', 'index', 'detail'].forEach(function (k) {
      try { if (e[k] !== undefined && e[k] !== null) out.push(k + '=' + (typeof e[k] === 'object' ? JSON.stringify(e[k]) : e[k])); } catch (x) {}
    });
    try { if (e.gamepad) out.push('gamepad=' + e.gamepad.index + ' ' + e.gamepad.id + ' (' + e.gamepad.mapping + ')'); } catch (x) {}
    return out.join(' ');
  };
  ['gamepadconnected', 'gamepaddisconnected', 'gamepadbuttondown', 'gamepadbuttonup', 'gamepadaxismove', 'keydown', 'keyup'].forEach(function (type) {
    window.addEventListener(type, function (e) { say(type + (e.repeat ? ' (repeat)' : '') + ' ' + describe(e)); }, true);
  });
  say('navigator.getGamepads ' + (typeof navigator.getGamepads));
  if (typeof navigator.getGamepads === 'function') {
    var last = {};
    setInterval(function () {
      var pads = navigator.getGamepads() || [];
      for (var i = 0; i < pads.length; i++) {
        var p = pads[i];
        if (!p) continue;
        var prev = last[i];
        if (!prev) {
          say('pad ' + i + ' seen: ' + p.id + ' mapping=' + p.mapping + ' buttons=' + p.buttons.length + ' axes=' + p.axes.length);
          prev = last[i] = { b: [], a: [] };
        }
        for (var b = 0; b < p.buttons.length; b++) {
          var v = p.buttons[b].pressed ? 1 : 0;
          if (prev.b[b] !== undefined && prev.b[b] !== v) say('pad ' + i + ' button ' + b + (v ? ' down' : ' up') + ' value=' + p.buttons[b].value.toFixed(2));
          prev.b[b] = v;
        }
        for (var a = 0; a < p.axes.length; a++) {
          var q = Math.round(p.axes[a] * 2) / 2;
          if (prev.a[a] !== undefined && prev.a[a] !== q) say('pad ' + i + ' axis ' + a + ' -> ' + p.axes[a].toFixed(2));
          prev.a[a] = q;
        }
      }
    }, 50);
  }
})();
)JS";

    void Toggle()
    {
        if (!g_prisma || !g_prisma->IsValid(g_view)) {
            return;
        }
        if (g_prisma->HasFocus(g_view)) {
            g_prisma->Unfocus(g_view);
            g_prisma->Hide(g_view);
            SKSE::log::info("probe hidden");
        } else {
            g_prisma->Show(g_view);
            const bool focused = g_prisma->Focus(g_view, true);
            SKSE::log::info("probe shown (focus {})", focused ? "granted" : "refused");
        }
    }

    class KeySink final : public RE::BSTEventSink<RE::InputEvent*>
    {
    public:
        RE::BSEventNotifyControl ProcessEvent(RE::InputEvent* const* a_events, RE::BSTEventSource<RE::InputEvent*>*) override
        {
            for (auto* event = a_events ? *a_events : nullptr; event; event = event->next) {
                const auto* button = event->AsButtonEvent();
                if (button && button->GetDevice() == RE::INPUT_DEVICE::kKeyboard && button->GetIDCode() == kToggleKey && button->IsDown() &&
                    (::GetAsyncKeyState(VK_SHIFT) & 0x8000) != 0) {
                    SKSE::GetTaskInterface()->AddTask([]() { Toggle(); });
                }
            }
            return RE::BSEventNotifyControl::kContinue;
        }
    };

    void OnMessage(SKSE::MessagingInterface::Message* a_message)
    {
        if (a_message->type != SKSE::MessagingInterface::kDataLoaded) {
            return;
        }
        g_prisma2 = PRISMA_UI_API::RequestPluginAPI<PRISMA_UI_API::IVPrismaUI2>();
        g_prisma = g_prisma2 ? g_prisma2 : PRISMA_UI_API::RequestPluginAPI<PRISMA_UI_API::IVPrismaUI1>();
        if (!g_prisma) {
            SKSE::log::error("PrismaUI isn't installed or didn't answer; nothing to test");
            return;
        }
        g_view = g_prisma->CreateView("DovahHubProbe/index.html", [](PrismaView a_view) {
            SKSE::log::info("DOM ready; loading the test data");
            g_prisma->Invoke(a_view, kBootScript);
        });
        if (g_prisma2) {
            g_prisma2->RegisterConsoleCallback(g_view, &OnConsole);
        } else {
            SKSE::log::warn("PrismaUI has no console interface (v1 only): JavaScript errors can't be logged");
        }
        g_prisma->Hide(g_view);
        static KeySink sink;
        if (auto* input = RE::BSInputDeviceManager::GetSingleton()) {
            input->AddEventSink(&sink);
        }
        SKSE::log::info("view created ({}); press Shift+M in game to show it", g_view);
    }
}

namespace
{
    constexpr SKSE::PluginVersionData MakePluginVersionData()
    {
        SKSE::PluginVersionData version{};
        version.PluginVersion({ 0, 2, 0, 0 });
        version.PluginName(kName);
        version.AuthorName("KezC7");
        version.UsesAddressLibrary();
        version.UsesNoStructs();
        return version;
    }
}

SKSE_PLUGIN_VERSION = MakePluginVersionData();

SKSE_EXPORT bool SKSEPlugin_Query(SKSE::QueryInterface*, SKSE::PluginInfo* a_info)
{
    a_info->infoVersion = SKSE::PluginInfo::kVersion;
    a_info->name = kName.data();
    a_info->version = 1;
    return true;
}

extern "C" __declspec(dllexport) bool SKSEAPI SKSEPlugin_Load(const SKSE::LoadInterface* a_skse)
{
    REL::Module::reset();
    SKSE::Init(a_skse);
    SKSE::log::info("{} 0.2.0 loading", kName);
    SKSE::GetMessagingInterface()->RegisterListener(&OnMessage);
    return true;
}
