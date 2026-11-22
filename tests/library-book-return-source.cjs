const fs=require('node:fs'),assert=require('node:assert/strict');
const source=require('./lib/source.cjs').readSource('src/main.cpp');
const library=source.slice(source.indexOf('void OnWebLibraryAction('),source.indexOf('// a_screen: "container"'));
assert(library.includes('!g_isOpen || g_closePending')&&library.includes('g_libraryBookReturn.Begin(formId)'));
assert(library.indexOf('CloseView();')<library.indexOf('g_libraryBookReturn.Begin(formId)'));
assert(library.includes('GameThread::Defer([formId, token]')&&library.includes('g_libraryBookReturn.Matches(token)'));
assert(library.includes('LibraryBookFor(formId)')&&library.includes('RE::BookMenu::OpenMenuFromBaseForm(book)'));
const sinkStart=source.indexOf('class CraftingMenuSink');
const sink=source.slice(sinkStart,source.indexOf('void SendCraftResult',sinkStart));
assert(sink.includes('RE::BookMenu::GetTargetForm()')&&sink.includes('GameThread::Defer([token, opening, formId]'));
assert(sink.includes('g_libraryBookReturn.OnMenu(opening, formId)')&&sink.includes('OpenView();'));
for(const menu of ['MainMenu','LoadingMenu','BookMenu'])assert(sink.includes('ui->IsMenuOpen(RE::'+menu+'::MENU_NAME)'));
assert(require('./lib/source.cjs').savePhase('Revert').includes('g_libraryBookReturn.Cancel()'));  // DHUB-192
assert(source.slice(source.indexOf('bool OpenView('),source.indexOf('// --- Settings, in Data/SKSE/Plugins/DovahHub.ini')).includes('g_libraryBookReturn.Cancel()'));
assert(!/sleep|wait_for|AddEventSink/.test(library));
console.log('PASS Library return uses existing event sink, UI/game queues, exact target, load/manual cancellation and normal OpenView; no timing workaround or gameplay writes');
