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
