// node tests/real-night.cjs <iPhone identifier> [--require-full]
// Uses only real measurements. Never writes to ESP32 storage.
const {chromium}=require('playwright');
const assert=require('node:assert/strict');
const {execFileSync}=require('node:child_process');
const fs=require('node:fs'),os=require('node:os'),path=require('node:path');
const id=process.argv[2], app='com.sametkarli.SleepAware';
if(!id) throw Error('Provide iPhone identifier');
const dir=fs.mkdtempSync(path.join(os.tmpdir(),'night-check-'));
const pause=ms=>new Promise(resolve=>setTimeout(resolve,ms));
function phone(group,verb,...options){
  execFileSync('xcrun',['devicectl','device',group,verb,'--device',id,'--timeout','15',...options],{stdio:'pipe'});
}
function copy(file){
  const dest=path.join(dir,file);
  fs.rmSync(dest,{force:true});
  phone('copy','from','--domain-type','appDataContainer','--domain-identifier',app,
        '--source','Documents/'+file,'--destination',dest);
  return fs.readFileSync(dest,'utf8');
}
function reportFromCsv(records,range){
  const samples=records.filter(r=>r[0]>=range[0]&&r[0]<range[1]);
  const minutes=(range[1]-range[0])/60;
  assert.equal(new Set(samples.map(r=>Math.floor(r[0]/60))).size,samples.length);
  let longest=0,highlight='';
  const metrics=[[15.6,19.4,'Sıcaklık'],[30,50,'Nem'],[0,5,'Işık']].map(([low,high,name],i)=>{
    const values=samples.map(r=>r[i+1]).filter(Number.isFinite);
    const below=values.filter(v=>v<low).length;
    const above=values.filter(v=>i===2?v>=high:v>high).length;
    for(const [n,word] of [[below,'altındaydı'],[above,'üzerindeydi']]){
      if(n>longest){longest=n;highlight=name+' '+n+' dakika hedefin '+word+'.';}
    }
    const tenths=values.reduce((s,v)=>s+Math.round(10*v),0);
    return [values.length,values.length-below-above,values.length?Math.round(tenths/values.length)/10:null];
  });
  const empty=metrics.every(m=>!m[0]);
  const coverage=empty?'Kayıt yok':metrics.every(m=>m[0]===minutes)?'Tam kayıt':'Kısmi kayıt';
  return {range,coverage,count:samples.length,metrics,
    highlight:highlight||(empty?'Bu gece için kayıt yok.':'Kaydedilen tüm ölçümler hedefteydi.')};
}
async function run(){
  const response=await fetch('http://127.0.0.1:8080/api/olcumler');
  const {epoch,bed,wake,wifiIp}=await response.json();
  assert(wifiIp && /^(10\.|192\.168\.|172\.(1[6-9]|2\d|3[01])\.)[\d.]+$/.test(wifiIp));
  const started=Date.now();
  phone('process','launch','--terminate-existing',app,'--','-check-night');
  let done=false;
  for(let i=0;i<45;i++){
    await pause(1400);
    const stage=copy('hardware-check.txt').trim();
    if(stage.includes('failed')||stage.startsWith('timeout'))throw Error(stage);
    if(stage==='night-synced'){done=true;break;}
  }
  assert(done,'iPhone sync did not complete');
  const mobile=JSON.parse(copy('hardware-night.json'));
  assert(mobile.generated*1000>started-10000,'Stale iPhone result');
  const csv=await fetch('http://127.0.0.1:8080/gecmis.csv');
  assert(csv.ok);
  const records=(await csv.text()).trim().split('\n').slice(1).map(line=>line.split(',').map(s=>s===''?null:Number(s)));
  const browser=await chromium.launch();
  try{
    const page=await browser.newPage();
    await page.goto('http://'+wifiIp+'/?lang=tr#night');
    await page.waitForFunction(()=>historyAvailable&&!loadingHistory&&byId('night-means').children.length===3);
    let end=Math.floor((epoch+10800)/86400)*86400-10800+wake*60;
    if(end>epoch)end-=86400;
    const duration=(wake-bed+1440)%1440;
    assert.equal(mobile.reports.length,7);
    for(const [i,phoneResult] of mobile.reports.entries()){
      const range=[end-duration*60-i*86400,end-i*86400];
      const expected=reportFromCsv(records,range);
      const web=await page.evaluate(start=>{
        location.hash='night/'+start+'/lux';
        navigate();
        const latest=lastNight(roomClock,bedMinute,wakeMinute);
        return {range:[reportStart,reportStart+latest[1]-latest[0]],
          count:Number(byId('night-result').textContent.match(/(\d+)\//)[1]),
          coverage:byId('night-coverage-label').textContent.split(' · ')[0],
          highlight:byId('night-highlight').textContent,
          metrics:[...byId('night-means').children].map(tile=>{
            const bar=tile.querySelector('meter');
            return bar?[bar.max,bar.value,parseFloat(tile.querySelector('strong').textContent.replace(',','.'))]:[0,0,null];
          })};
      },range[0]);
      assert.deepEqual(web,expected,'Web/CSV mismatch');
      assert.deepEqual(phoneResult,expected,'iPhone/CSV mismatch');
      console.log(new Date((range[1]+10800)*1000).toISOString().slice(0,10),web.coverage,web.count+'/'+duration);
      if(i===0){
        console.log(JSON.stringify(web.metrics),web.highlight);
        if(process.argv.includes('--require-full'))assert.equal(web.coverage,'Tam kayıt');
      }
    }
  } finally { await browser.close(); }
}
run().catch(e=>{console.error(e.name,e.message.split('\n')[0].replace(/(http:|Command failed:).*/,'(local)'));process.exitCode=1;})
.finally(()=>fs.rmSync(dir,{recursive:true,force:true}));
