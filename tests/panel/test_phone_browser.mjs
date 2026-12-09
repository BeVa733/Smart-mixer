// No npm dependencies. Uses a local Chrome and the real native PhoneCatalog.
// node tests/panel/test_phone_browser.mjs /tmp/smart-mixer-panel-build/phone_tests
import {spawn} from 'node:child_process';
import {createServer} from 'node:http';
import {readFileSync,writeFileSync,mkdtempSync,rmSync} from 'node:fs';
import {createInterface} from 'node:readline';
import assert from 'node:assert/strict';

const bridge=spawn(process.argv[2]||'/tmp/smart-mixer-panel-build/phone_tests',['--bridge']);
let lines=[],waiters=[];
createInterface({input:bridge.stdout}).on('line',line=>{if(waiters.length)waiters.shift()(line);else lines.push(line)});
const nextLine=()=>lines.length?Promise.resolve(lines.shift()):new Promise(resolve=>waiters.push(resolve));
let serial=Promise.resolve();
function api(method,path,body=''){
  const task=serial.then(async()=>{bridge.stdin.write(method+'\n'+path+'\n'+body+'\n');return {status:Number(await nextLine()),body:JSON.parse(await nextLine())}});
  serial=task.catch(()=>{});return task;
}
const source=readFileSync(new URL('../../display_controller/src/PhonePage.h',import.meta.url),'utf8');
const html=source.split('R"MIXERPAGE(')[1].split(')MIXERPAGE"')[0];
const server=createServer(async(req,res)=>{
  try{
    if(req.url==='/'){res.writeHead(200,{'Content-Type':'text/html; charset=utf-8'});res.end(html);return}
    let body='';for await(const chunk of req)body+=chunk;
    if(req.method==='POST'&&req.headers['x-mixer-key']!=='test-key'){res.writeHead(403);res.end('{"error":"Bad key"}');return}
    const result=await api(req.method,req.url,body);
    if(req.url==='/api/catalog'&&result.status===200)result.body.key='test-key';
    res.writeHead(result.status,{'Content-Type':'application/json; charset=utf-8'});res.end(JSON.stringify(result.body));
  }catch(error){res.writeHead(500);res.end(JSON.stringify({error:error.message}))}
});
await new Promise(resolve=>server.listen(0,'127.0.0.1',resolve));
const url='http://127.0.0.1:'+server.address().port;
const profile=mkdtempSync('/tmp/smart-mixer-phone-chrome-');
const chrome=spawn(process.env.CHROME||'/opt/google/chrome/chrome',['--headless','--no-sandbox','--disable-gpu','--disable-dev-shm-usage','--disable-background-networking','--disable-component-update','--disable-default-apps','--disable-sync','--metrics-recording-only','--no-proxy-server','--no-first-run','--no-default-browser-check','--remote-debugging-pipe','--user-data-dir='+profile,'about:blank'],{stdio:['ignore','ignore','pipe','pipe','pipe']});
let pending=new Map(),seq=0,buffer='',errors=[];
chrome.stderr.on('data',()=>{});
chrome.stdio[4].on('data',chunk=>{buffer+=chunk.toString();let end;while((end=buffer.indexOf('\0'))>=0){const value=JSON.parse(buffer.slice(0,end));buffer=buffer.slice(end+1);if(value.id){const p=pending.get(value.id);pending.delete(value.id);if(value.error)p.reject(Error(JSON.stringify(value.error)));else p.resolve(value.result)}else if(value.method==='Runtime.exceptionThrown')errors.push(value.params.exceptionDetails)}});
function cdp(method,params={},sessionId){const id=++seq;return new Promise((resolve,reject)=>{const timeout=setTimeout(()=>{pending.delete(id);reject(Error('CDP timeout: '+method))},15000);pending.set(id,{resolve:value=>{clearTimeout(timeout);resolve(value)},reject:error=>{clearTimeout(timeout);reject(error)}});chrome.stdio[3].write(JSON.stringify({id,method,params,sessionId})+'\0')});}
async function page(){const {targetId}=await cdp('Target.createTarget',{url:'about:blank'});const {sessionId}=await cdp('Target.attachToTarget',{targetId,flatten:true});await cdp('Runtime.enable',{},sessionId);await cdp('Page.enable',{},sessionId);return sessionId}
async function evaluate(session,expression){const r=await cdp('Runtime.evaluate',{expression,returnByValue:true,awaitPromise:true},session);if(r.exceptionDetails)throw Error(JSON.stringify(r.exceptionDetails));return r.result.value}
async function until(session,expression){for(let i=0;i<100;i++){if(await evaluate(session,expression))return;await new Promise(resolve=>setTimeout(resolve,30))}throw Error('Timed out: '+expression)}
const click=(s,id)=>evaluate(s,`document.getElementById(${JSON.stringify(id)}).click()`);
const fill=(s,form,name,value)=>evaluate(s,`document.getElementById(${JSON.stringify(form)}).elements.namedItem(${JSON.stringify(name)}).value=${JSON.stringify(String(value))}`);
async function save(s,form){await evaluate(s,`document.getElementById(${JSON.stringify(form)}).requestSubmit()`);await until(s,'!saving');}
async function screenshot(s,path){const result=await cdp('Page.captureScreenshot',{format:'png'},s);writeFileSync(path,Buffer.from(result.data,'base64'))}
const timeout=setTimeout(()=>{console.error('Browser test timed out');chrome.kill();bridge.kill();process.exit(1)},60000);
try{
  const mobile=await page();await cdp('Emulation.setDeviceMetricsOverride',{width:390,height:844,deviceScaleFactor:1,mobile:true},mobile);
  await cdp('Page.navigate',{url},mobile);await until(mobile,'typeof data!=="undefined"&&data!==null');
  assert.equal(await evaluate(mobile,'getComputedStyle(document.body).backgroundColor'),'rgb(16, 24, 39)');
  await click(mobile,'ingredients-tab');
  for(const [name,color] of [['Сок','#e99a3a'],['Сироп','#c93d50'],['<img src=x onerror=alert(1)>','#6cb6ae']]){await click(mobile,'add-ingredient');await fill(mobile,'ingredient-form','name',name);await fill(mobile,'ingredient-form','color',color);await save(mobile,'ingredient-form');await until(mobile,'!document.getElementById("ingredient-dialog").open')}
  assert.equal((await api('GET','/api/catalog')).body.ingredients[0].color,'#e99a3a');
  assert.equal(await evaluate(mobile,'document.querySelectorAll("#ingredient-list img").length'),0);
  await click(mobile,'recipes-tab');
  for(let i=0;i<6;i++){
    await click(mobile,'add-recipe');await fill(mobile,'recipe-form','name',['Северное сияние','Яблочный сад','Тихий вечер','Лесная прохлада','Тёплый закат','Ночной бриз'][i]);
    await fill(mobile,'recipe-form','ingredient1',1);await fill(mobile,'recipe-form','ml1',30+i);
    await fill(mobile,'recipe-form','ingredient2',2);await fill(mobile,'recipe-form','ml2',10);
    await fill(mobile,'recipe-form','order','2,1');await fill(mobile,'recipe-form','layered',i%2);
    await save(mobile,'recipe-form');await until(mobile,'!document.getElementById("recipe-dialog").open');
  }
  assert.equal((await api('GET','/api/catalog')).body.recipes.length,6);
  assert.equal(await evaluate(mobile,'document.querySelectorAll(".card svg.shot").length'),6);
  assert.equal(await evaluate(mobile,'document.querySelectorAll(".card")[1].querySelectorAll("polygon").length'),2);
  assert.equal(await evaluate(mobile,'document.querySelector(".card").firstElementChild.tagName'),'svg');
  assert.equal(await evaluate(mobile,'document.querySelector(".card").lastElementChild.tagName'),'H2');
  assert.equal(await evaluate(mobile,'document.documentElement.scrollWidth<=innerWidth'),true);
  await screenshot(mobile,'/tmp/smart-mixer-phone-mobile.png');
  // Two editors: a stale draft must remain open and must not overwrite data.
  await evaluate(mobile,'document.querySelector(".card").click()');
  const before=await api('GET','/api/catalog');
  await api('POST','/api/ingredient/save',new URLSearchParams({revision:before.body.revision,id:0,name:'Вода',color:'#f5efe1'}).toString());
  await fill(mobile,'recipe-form','name','Устаревшее изменение');await save(mobile,'recipe-form');
  await until(mobile,'!document.getElementById("form-error").hidden');
  assert.equal(await evaluate(mobile,'document.getElementById("recipe-dialog").open'),true);
  assert.match(await evaluate(mobile,'document.getElementById("form-error").textContent'),/Каталог изменился/);
  assert.equal((await api('GET','/api/catalog')).body.recipes[0].name,'Северное сияние');
  await evaluate(mobile,'document.querySelector("[data-close=recipe-dialog]").click()');await evaluate(mobile,'refresh()');
  await evaluate(mobile,'document.querySelector(".card").click()');await fill(mobile,'recipe-form','name','Северное сияние +');await save(mobile,'recipe-form');await until(mobile,'!document.getElementById("recipe-dialog").open');
  assert.equal((await api('GET','/api/catalog')).body.recipes[0].name,'Северное сияние +');
  // Used ingredient cannot be deleted; errors remain in the dark editor.
  await click(mobile,'ingredients-tab');await evaluate(mobile,'document.querySelector("[data-edit=ingredient]").click()');await click(mobile,'delete-ingredient');await click(mobile,'confirm-delete');await until(mobile,'!saving');
  await until(mobile,'!document.getElementById("ingredient-error").hidden');assert.match(await evaluate(mobile,'document.getElementById("ingredient-error").textContent'),/используется/);
  await evaluate(mobile,'document.querySelector("[data-close=ingredient-dialog]").click()');
  await click(mobile,'recipes-tab');await evaluate(mobile,'document.querySelector(".card").click()');await screenshot(mobile,'/tmp/smart-mixer-phone-editor.png');await click(mobile,'delete-recipe');await click(mobile,'confirm-delete');await until(mobile,'!saving');await until(mobile,'!document.getElementById("recipe-dialog").open');assert.equal((await api('GET','/api/catalog')).body.recipes.length,5);
  const desktop=await page();await cdp('Emulation.setDeviceMetricsOverride',{width:1280,height:900,deviceScaleFactor:1,mobile:false},desktop);await cdp('Page.navigate',{url},desktop);await until(desktop,'typeof data!=="undefined"&&data!==null');await screenshot(desktop,'/tmp/smart-mixer-phone-desktop.png');
  assert.equal(errors.length,0,JSON.stringify(errors));console.log('Phone browser: CRUD, six cards, Cyrillic, XSS, conflicts, mobile/desktop passed');
}finally{clearTimeout(timeout);chrome.kill();bridge.kill();server.close();await new Promise(resolve=>chrome.once('exit',resolve));rmSync(profile,{recursive:true,force:true});}
