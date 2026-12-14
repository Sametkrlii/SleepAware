// Run with Node, Playwright Chromium and the macOS Swift toolchain.
const {chromium} = require('playwright');
const assert = require('node:assert/strict');
const fs = require('node:fs');
const {execFileSync} = require('node:child_process');
const path = require('node:path');
process.chdir(path.join(__dirname,'..'));
const end=20000*86400+4*3600, start=end-480*60;
const rows=(n,values='18,45,2')=>Array.from({length:n},(_,i)=>[start+i*60,...values.split(',')]);
const cases=[
  ['empty',[],0],
  ['partial',rows(45),45],
  ['complete',rows(480),480],
  ['complete 8h15',rows(495),495,end+15*60,1380,435],
  ['missing',rows(480,'18,,2'),480],
  ['resync',[...rows(45),...rows(45),[start+5,16,40,4]],45],
  ['boundaries',[[start-1,100,100,100],[start,15.6,30,0],[end-1,19.4,50,5],[end,100,100,100]],2],
  ['outliers',[[start,15,25,6],[start+60,'',20,4]],2],
  ['before wake',rows(480),0,end-1],
  ['short midnight',[[end-7*3600-60,17,40,4],[end-7*3600,18,42,0]],2,end,1439,1]
].map(([name,data,count,epoch=end,bed=1380,wake=420])=>({name,count,epoch,bed,wake,csv:data.map(r=>r.join(',')).join('\n')+'\n'}));

// Compile the production models without starting Bluetooth or a simulator.
const source=name=>fs.readFileSync('iOS/SleepAware/'+name+'.swift','utf8');
const room=source('RoomHistory'), connection=source('SleepAwareConnection');
function section(s,from,to) {
  const a=s.indexOf(from),b=s.indexOf(to,a);
  assert(a>=0 && b>a);
  return s.slice(a,b);
}
const swift=section(connection,'import CoreBluetooth','enum DisplayMode')
  +section(room,'struct RoomSample','@MainActor')
  +section(room,'private func stamp','private func decimal')
  +section(room,'private struct NightMetric','struct NightScreen')
  +fs.readFileSync('tests/report.swift','utf8');
const temp=fs.mkdtempSync(path.join(require('node:os').tmpdir(),'sa-'));
let reports;
try {
  const archive=section(connection,'import CoreBluetooth','enum DisplayMode')
    +section(room,'import Network','private extension Measurement')
      .replace('wifi.start(queue: .main)','')
      .replace('UserDefaults.standard','defaults')
      .replace(/try FileManager[\s\S]*?\.appendingPathComponent/, 'URL(fileURLWithPath: CommandLine.arguments[1]).appendingPathComponent')
    +fs.readFileSync('tests/archive.swift','utf8');
  fs.writeFileSync(temp+'/archive.swift',archive);
  execFileSync('swift',[temp+'/archive.swift',temp],{stdio:'inherit'});
  fs.writeFileSync(temp+'/main.swift',swift);
  reports=JSON.parse(execFileSync('swift',[temp+'/main.swift'],{input:JSON.stringify(cases)}));
} finally {fs.rmSync(temp,{recursive:true});}

(async()=>{
  const browser=await chromium.launch();
  try {
    for(const [lang,width] of [['tr',390],['en',1280],['tr',1280],['en',390]]){
      const page=await browser.newPage({viewport:{width,height:844}});
      const errors=[];
      page.on('pageerror',e=>errors.push(String(e)));
      let displayReply='mismatch';
      const status={epoch:end,bed:1380,wake:420,kayitBellek:true,wifiBagli:false,mod:'day',sayfa:'clock',
        sicaklik:18,nem:42,lux:2,ekran:0,gece:0,sicaklikDurumu:2,nemDurumu:2,luxDurumu:2};
      await page.route('**/*',route=>{
        const url=new URL(route.request().url());
        if(url.pathname==='/')return route.fulfill({path:'dashboard.html',contentType:'text/html'});
        if(url.pathname==='/api/olcumler')return route.fulfill({json:status});
        if(url.pathname==='/api/history')return route.fulfill({json:{csv:'',next:0,more:false}});
        if(url.pathname.startsWith('/api/display/')){
          if(displayReply==='timeout')return new Promise(resolve=>setTimeout(resolve,3400));
          if(displayReply==='ok')return route.fulfill({json:{...status,mod:'night',applied:'night'}});
          return route.fulfill({json:status});
        }
        return route.fulfill({status:404,json:{}});
      });
      await page.goto('http://localhost:8080/?lang='+lang+'#night');
      await page.waitForFunction(()=>historyAvailable&&!loadingHistory);
      await page.evaluate(()=>{guncelle=async()=>{};});
      assert.equal(await page.locator('#gecmis-linki').getAttribute('href'),'/gecmis.csv');
      for(const [i,c] of cases.entries()){
        const result=await page.evaluate(c=>{
          renderDemoNights();
          recordDays.clear();
          recordDays.set(1,{csv:c.csv});
          roomClock=c.epoch;bedMinute=c.bed;wakeMinute=c.wake;
          renderHistory();
          const range=lastNight(roomClock,bedMinute,wakeMinute);
          return {range,count:Number(byId('night-result').textContent.match(/(\d+)\//)[1]),
            coverage:byId('night-coverage-label').textContent.split(' · ')[0],
            highlight:byId('night-highlight').textContent,
            metrics:[...byId('night-means').children].map(tile=>{
              const bar=tile.querySelector('meter');
              return bar?[bar.max,bar.value,parseFloat(tile.querySelector('strong').textContent.replace(',','.'))]:[0,0,null];
            })};
        },c);
        const expected=reports[i];
        assert.equal(result.count,c.count,c.name);
        if(lang==='en'){delete result.coverage;delete result.highlight;}
        const comparison={...expected};
        if(lang==='en'){delete comparison.coverage;delete comparison.highlight;}
        assert.deepEqual(result,comparison,c.name);
      }
      assert(await page.evaluate(()=>document.documentElement.scrollWidth<=innerWidth));
      await page.evaluate(()=>document.querySelector('[data-action=night]').click());
      await page.waitForFunction(()=>!ekranIstekGonderiliyor);
      assert.match(await page.locator('#ekran-mesaj').textContent(),/onaylamadı|unconfirmed/);
      if(width===390 && lang==='tr'){
        displayReply='timeout';
        await page.evaluate(()=>document.querySelector('[data-action=night]').click());
        await page.waitForFunction(()=>!ekranIstekGonderiliyor);
        assert.match(await page.locator('#ekran-mesaj').textContent(),/onaylamadı/);
        assert.equal(await page.locator('[data-action=day]').getAttribute('aria-pressed'),'true');
      }
      displayReply='ok';
      await page.evaluate(()=>document.querySelector('[data-action=night]').click());
      await page.waitForFunction(()=>!ekranIstekGonderiliyor);
      assert.equal(await page.locator('[data-action=night]').getAttribute('aria-pressed'),'true');
      assert.deepEqual(errors,[]);
      console.log(lang,width,cases.length,'reports + rejected command OK');
      await page.close();
    }
  }finally{await browser.close();}
})().catch(e=>{console.error(e);process.exitCode=1;});
