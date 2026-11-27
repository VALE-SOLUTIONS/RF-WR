
import {spawn} from 'node:child_process';
import {mkdir, readFile, writeFile, stat, readdir} from 'node:fs/promises';
import {resolve} from 'node:path';
import {pathToFileURL, fileURLToPath} from 'node:url';
process.chdir(fileURLToPath(new URL('../', import.meta.url)));
import assert from 'node:assert/strict';

const app = resolve('dist/RF-WR.html');
const tmp = resolve('.test-output/browser-' + process.pid);
await mkdir(tmp,{recursive:true});
await mkdir(resolve('.test-output'),{recursive:true});
const chrome = spawn(process.env.CHROME_PATH || (process.platform === 'win32' ? 'C:/Program Files/Google/Chrome/Application/chrome.exe' : process.platform === 'darwin' ? '/Applications/Google Chrome.app/Contents/MacOS/Google Chrome' : 'google-chrome'),[
  '--headless=new','--disable-gpu','--disable-background-networking','--disable-extensions',
  '--no-first-run','--no-default-browser-check','--remote-debugging-pipe',
  '--user-data-dir='+resolve(tmp,'profile')
],{windowsHide:true,stdio:['ignore','ignore','pipe','pipe','pipe']});

let requestId=0, buffer='';
const pending=new Map(), events=[];
chrome.stdio[4].setEncoding('utf8');
chrome.stdio[4].on('data',chunk=>{
  buffer+=chunk;
  let end;
  while((end=buffer.indexOf('\0'))>=0){
    const message=JSON.parse(buffer.slice(0,end));
    buffer=buffer.slice(end+1);
    if(message.id){
      const entry=pending.get(message.id);
      if(!entry)continue;
      pending.delete(message.id);
      clearTimeout(entry.timeout);
      if(message.error)entry.reject(Error(message.error.message));
      else entry.resolve(message.result);
    }else events.push(message);
  }
});

chrome.stderr.pipe(process.stderr);
chrome.on('exit',code=>{for(const r of pending.values())r.reject(Error('Chrome exited: '+code));});
function command(method,params={},sessionId){
  return new Promise((resolve,reject)=>{
    const id=++requestId;
    const timeout=setTimeout(()=>{pending.delete(id);reject(Error('Timed out: '+method));},15000);
    pending.set(id,{resolve,reject,timeout});
    chrome.stdio[3].write(JSON.stringify({id,method,params,sessionId})+'\0');
  });
}
async function waitFor(check,deadline=9000){
  const expiry=Date.now()+deadline;
  while(Date.now()<expiry){
    const value=await check();
    if(value)return value;
    await new Promise(r=>setTimeout(r,55));
  }
  throw Error('Condition did not become true');
}
function url(file){return pathToFileURL(file).href;}
try {
  const target = await command('Target.createTarget',{url:'about:blank'});
  const {sessionId} = await command('Target.attachToTarget',{targetId:target.targetId,flatten:true});
  const send=(method,params)=>command(method,params,sessionId);
  const val=async expression=>{
    const result=await send('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true});
    if(result.exceptionDetails)throw Error(result.exceptionDetails.exception?.description??result.exceptionDetails.text);
    return result.result.value;
  };
  const click=async selector=>{
    const box=await val(`(()=>{const e=document.querySelector(${JSON.stringify(selector)});e.scrollIntoView({block:'center'});const r=e.getBoundingClientRect();return {x:r.x+r.width/2,y:r.y+r.height/2};})()`);
    await send('Input.dispatchMouseEvent',{type:'mousePressed',...box,button:'left',clickCount:1});
    await send('Input.dispatchMouseEvent',{type:'mouseReleased',...box,button:'left',clickCount:1});
  };
  await send('Runtime.enable'); await send('Network.enable'); await send('Log.enable');
  await send('Emulation.setDeviceMetricsOverride',{width:1440,height:1150,deviceScaleFactor:1,mobile:false});
  await send('Page.navigate',{url:url(app)});
  await waitFor(()=>val('Boolean(window.rfwr)'));
  await waitFor(()=>val('rfwr.model.contacts(performance.now()).length===5'));
  assert.equal(await val('rfwr.model.tick(performance.now()).hazards.length'),0,'busy spectrum does not imply overlap');
  assert.equal(await val('document.querySelectorAll("[data-contact]").length'),5);
  await click('[data-select="digital:digital"]');
  assert.match(await val('document.getElementById("rwr-detail").textContent'),/Experimental waveform match/);
  await click('#rwr-focus');
  assert.equal(await val('document.getElementById("hud-view").classList.contains("focus")'),true);
  await click('#rwr-focus');
  await click('[data-contact="control:control"]');
  assert.match(await val('document.getElementById("rwr-detail").textContent'),/Likely ELRS/);
  // Audio synthesis is exercised, without claiming speakers were heard.
  await click('#rwr-audio');
  await waitFor(()=>val('document.getElementById("rwr-audio").getAttribute("aria-pressed")==="true"'));
  await click('#rwr-audio');
  await val('window.scrollTo(0,0)');
  const crop=await val('(()=>{const r=document.getElementById("hud-view").getBoundingClientRect();return {x:r.x,y:r.y,width:r.width,height:r.height,scale:1};})()');
  const desktop=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:true,clip:crop});
  await writeFile(resolve('.test-output/desktop.png'),Buffer.from(desktop.data,'base64'));
  await click('[data-scene="overlap"]');
  await waitFor(()=>val('rfwr.model.tick(performance.now()).hazards.length===1'));
  assert.match(await val('document.getElementById("rwr-master").textContent'),/POSSIBLE RF OVERLAP/);
  await click('#rwr-ack');
  assert.match(await val('document.getElementById("rwr-master").textContent'),/ACK/);
  assert.equal(await val('document.getElementById("rwr-master").hidden'),false);
  await click('[data-own="digital:digital"]');
  await waitFor(()=>val('document.getElementById("rwr-master").hidden'));
  await click('[data-own="digital:digital"]');
  await waitFor(()=>val('!document.getElementById("rwr-master").hidden'));
  await click('#rwr-feed');
  await waitFor(()=>val('document.getElementById("hud-feed").textContent==="STALE"'),5000);
  assert.match(await val('document.getElementById("rwr-master").textContent'),/SCANNER DATA STALE/);
  assert.equal(await val('rfwr.model.tick(performance.now()).hazards.length'),0);
  await click('#rwr-feed');
  await waitFor(()=>val('document.getElementById("hud-feed").textContent==="LIVE"'));
  await click('[data-scene="quiet"]');
  await waitFor(()=>val('rfwr.model.contacts(performance.now()).length===0'),15000);
  assert.equal(await val('rfwr.model.tick(performance.now()).stale'),false,'empty scans keep heartbeat live');
  await click('[data-scene="own"]');
  await waitFor(()=>val('rfwr.model.contacts(performance.now()).length===1'));
  assert.equal(await val('rfwr.model.tick(performance.now()).caution'),false);
  await click('[data-lab-view="original"]');
  assert.equal(await val('document.getElementById("original-device").hidden'),false);
  await click('[data-action="view-analog"]');
  await waitFor(()=>val('state.status==="Locked"'));
  assert.equal(await val('state.lock'),'r4');
  await click('[data-action="back"]');
  await click('[data-action="open-settings"]');
  await click('[data-action="orientation"]');
  assert.equal(await val('settings.orientation'),'Landscape');
  await click('[data-lab-view="rwr"]');
  await click('[data-scene="overlap"]');
  await waitFor(()=>val('rfwr.model.contacts(performance.now()).length===5'));
  await send('Emulation.setDeviceMetricsOverride',{width:390,height:844,deviceScaleFactor:1,mobile:true});
  assert.equal(await val('document.documentElement.scrollWidth<=window.innerWidth'),true,'no mobile horizontal overflow');
  await val('window.scrollTo(0,0)');
  const mobile=await send('Page.captureScreenshot',{format:'png',captureBeyondViewport:true});
  await writeFile(resolve('.test-output/mobile.png'),Buffer.from(mobile.data,'base64'));
  const overflow=await val('Array.from(document.querySelectorAll(".hud-view,.below-grid,.bench")).map(e=>({class:e.className,client:e.clientWidth,scroll:e.scrollWidth}))');
  assert(overflow.every(x=>x.scroll<=x.client+1),JSON.stringify(overflow));
  const errors=events.filter(e=>e.method==='Runtime.exceptionThrown'||e.method==='Log.entryAdded'&&e.params.entry.level==='error');
  const requests=events.filter(e=>e.method==='Network.requestWillBeSent'&&/^https?:/.test(e.params.request.url));
  assert.deepEqual(errors,[],'no script or CSP errors');
  assert.deepEqual(requests,[],'no HTTP requests');
  const summary={passed:['file:// boot','five contact types','scope and list selection','focus','audio toggle and synthesis','overlap warning','acknowledgment','own filtering','pause/stale/resume','quiet aging and expiry','own-only scene','original analog scanner','original settings','390px mobile layout','no script/CSP errors','zero HTTP requests'],screenshots:['.test-output/desktop.png','.test-output/mobile.png']};
  await writeFile(resolve('.test-output/results.json'),JSON.stringify(summary,null,2));
  console.log(JSON.stringify(summary,null,2));
} finally {
  await command('Browser.close').catch(()=>chrome.kill());
}



