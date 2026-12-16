const el = id => document.getElementById(id);
const number = new Intl.NumberFormat('tr-TR', { maximumFractionDigits: 1 });
const date = new Intl.DateTimeFormat('tr-TR', {
  timeZone: 'Europe/Istanbul', day: 'numeric', month: 'long',
  hour: '2-digit', minute: '2-digit', second: '2-digit'
});
let sample, sampledAt;
let message = 'Bağlanıyor…';

function render() {
  const age = Math.floor((Date.now() - sampledAt) / 1000);
  el('connection').textContent = message || (age >= 120 ? 'Son kayıt · Veri eski' : 'Veri güncel');
  el('connection').classList.toggle('live', !message && age < 120);
  for (const key of ['temperature', 'humidity', 'light']) {
    el(key).textContent = Number.isFinite(sample?.[key]) ? number.format(sample[key]) : '—';
  }
  el('last-update').textContent = sample
    ? 'Son ölçüm · ' + date.format(sample.epoch * 1000)
    : 'Ölçüm bekleniyor';
  el('age').textContent = !sample ? '' : age < 60 ? age + ' sn önce' : Math.floor(age/60) + ' dk önce';
}

async function refresh() {
  if (el('refresh').disabled) return;
  el('refresh').disabled = true;
  try {
    const response = await fetch('/api/latest', {cache: 'no-store', signal: AbortSignal.timeout(10000)});
    if (!response.ok) throw new Error();
    const {measurement, ageSeconds} = await response.json();
    if (measurement !== null && (!Number.isFinite(measurement?.epoch) || !Number.isFinite(ageSeconds))) throw new Error();
    sample = measurement;
    sampledAt = Date.now() - ageSeconds * 1000;
    message = sample ? '' : 'Henüz kayıt yok';
  } catch {
    message = location.protocol === 'file:' ? 'Paneli yerel sunucudan aç' : 'Sunucuya ulaşılamıyor';
  } finally {
    render();
    el('refresh').disabled = false;
  }
}

el('refresh').onclick = refresh;
document.addEventListener('visibilitychange', () => { if (!document.hidden) refresh(); });
setInterval(render, 1000);
setInterval(() => { if (!document.hidden) refresh(); }, 30000);
refresh();

const labels = ['Saat','Ölçümler','Hava','Cihaz','Otomatik','Gündüz','Gece'];
let pending, sending = false, lastState, timer, feedback = '';
const controls = labels.map((label,target)=>{
  const button = document.createElement('button');
  button.textContent = label;
  button.disabled = true;
  button.onclick = () => updateDisplay(target);
  document.querySelectorAll('.choices')[target < 4 ? 0 : 1].append(button);
  return button;
});
async function updateDisplay(target) {
  if (sending) return;
  clearTimeout(timer);
  sending = true;
  const post = target !== undefined;
  if (post) {
    controls.forEach(b=>b.disabled=true);
    el('state').textContent='Gönderiliyor…';
    feedback='';
  }
  try {
    if (post) {
      const r=await fetch('/api/display',{method:'POST',headers:{'Content-Type':'application/json','X-SleepAware':'1'},
        body:JSON.stringify({target}),signal:AbortSignal.timeout(8000)});
      if (!r.ok) throw Error();
      pending=(await r.json()).id;
    }
    const response=await fetch('/api/display',{cache:'no-store',signal:AbortSignal.timeout(8000)});
    if (!response.ok) throw Error();
    const s=await response.json();
    lastState=s;
    if (pending && (s.id!==pending || s.status!=='pending')) {
      feedback=s.id===pending && s.status==='confirmed'?'Kart onayladı':'Komut onaylanmadı';
      pending=null;
    }
    el('state').textContent = !s.online ? 'Kart çevrimdışı · Son bilinen durum' :
      s.status==='pending'?'Kart onayı bekleniyor…':feedback || 'Kart bağlı';
    controls.forEach((b,i)=>{
      b.disabled=!s.online || s.status==='pending';
      b.setAttribute('aria-pressed',String(i===s.page || i===s.mode+4));
    });
  } catch {
    if(post) feedback='Komut onaylanmadı';
    el('state').textContent=feedback || 'Kart durumu alınamadı';
    controls.forEach(b=>b.disabled=true);
  } finally {
    sending=false;
    timer=setTimeout(()=>{if (!document.hidden) updateDisplay()},pending || lastState?.status==='pending'?2500:10000);
  }
}
document.addEventListener('visibilitychange',()=>{if(!document.hidden) updateDisplay()});
updateDisplay();
