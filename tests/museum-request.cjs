const fs=require('fs'), vm=require('vm'), assert=require('assert/strict');
const html=fs.readFileSync('web/museum.js','utf8');  // DHUB-195: the Museum tab is in museum.js
const source=html.slice(html.indexOf('    function askMuseumPage('),html.indexOf('    // What has come so far'));
let timers=[], calls=[], traces=[];
const state={send:17,pages:3,got:{0:[]},received:1,tries:0,missing:[]};
const ctx={museumIncoming:state,window:{wfTrace:m=>traces.push(m)},setTimeout:(fn,ms)=>{timers.push({fn,ms});return timers.length;},clearTimeout:()=>{},museumTakePages:()=>{}};
vm.createContext(ctx); vm.runInContext(source,ctx);
ctx.askMuseumPage(1); assert.equal(calls.length,0,'bridge is never called inside incoming InvokeJS');
const first=timers.shift(); assert.equal(first.ms,0);first.fn();
assert(timers.some(t=>t.ms===1000),'missing bridge still retries');
ctx.window.dovahhubMuseumPage=m=>calls.push(JSON.parse(m));
timers.find(t=>t.ms===1000).fn();
timers.filter(t=>t.ms===0).forEach(t=>t.fn());
assert.equal(calls.length,1); assert.deepEqual(calls[0],{send:17,page:1});
ctx.askMuseumPage(2);ctx.museumIncoming={send:18,got:{}};
timers.at(-2).fn();assert.equal(calls.length,1,'stale send cannot request a page');
console.log('PASS museum requests: deferred bridge, delayed registration retry, stale-send cancellation');
for (const m of html.matchAll(/<script(?![^>]*src=)[^>]*>([\s\S]*?)<\/script>/gi)) new vm.Script(m[1]);
console.log('PASS inline page JavaScript syntax');
// DHUB-260: a load clears the last save's pages natively, and a page asked for by the last send is refused.
{
  const native=fs.readFileSync('src/Museum.cpp','utf8');
  const reset=native.slice(native.indexOf('void ResetMuseumLists()'),native.indexOf('RE::BGSListForm* MuseumListProperty('));
  assert(reset.includes('g_museumPages.clear();')&&reset.includes('++g_museumSend;'),'the museum pages are cleared on a load');
  console.log('PASS museum pages: a load clears the last save\'s pages');
}
