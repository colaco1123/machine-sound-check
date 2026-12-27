import { $, h, s, store } from './shared/ui.js';
import { fingerprint, compare, problems, fakeFan, BANDS } from './engine.js';

const NEED = 3, SECONDS = 8;
const data = store('machines') || { list: [], at: 0 };
const status = $('#status');
const current = () => data.list[data.at];
const save = () => { if (!store('machines', data)) status.textContent = 'This browser would not save it, so it will be gone when you close the page.'; };

function render() {
  const m = current();
  $('#machine').replaceChildren(...data.list.map((x, i) => h('option', { value: i, selected: i === data.at }, x.name)), h('option', { value: 'new', selected: !m }, data.list.length ? 'Add another machine...' : 'Add your first machine...'));
  $('#new').hidden = !!m; $('#work').hidden = !m;
  $('#result').hidden = true; $('#empty').hidden = false; $('#history').replaceChildren();
  if (!m) return;
  const learning = m.healthy.length < NEED;
  $('#step').textContent = learning ? `Healthy recording ${m.healthy.length + 1} of ${NEED}` : 'Check it now';
  $('#steps').hidden = !learning;
  $('#steps').replaceChildren(...Array.from({ length: NEED }, (_, i) => h('i', { class: i < m.healthy.length ? 'on' : '' })));
  $('#advice').textContent = learning
    ? 'Run it at its normal speed. Hold the phone about 30 cm away with the microphone facing it, and keep the room quiet. Move away and come back between recordings.'
    : 'Same speed, same spot, same distance as your healthy recordings.';
  const last = m.checks.at(-1);
  if (last) show(last.print, m.healthy, last.date);
  history(m);
}

const WORDS = { same: ['Sounds the same as before', 'good'], some: ['Something has changed a little', 'warn'], different: ['This sounds clearly different', 'bad'] };
function show(print, healthy, date, name) {
  const r = compare(healthy, print);
  $('#empty').hidden = true; $('#result').hidden = false;
  $('#verdict').textContent = (name ? name + ': ' : '') + WORDS[r.level][0]; $('#verdict').className = WORDS[r.level][1];
  $('#notes').replaceChildren(...(r.notes.length ? r.notes : ['No new tones, knocks, hiss or rumble compared with your healthy recordings.']).map((n) => h('li', {}, n)),
    ...(r.level === 'some' ? [h('li', {}, 'Record it once more before worrying. If the same change shows up again, it is probably real.')] : []));
  chart(r, print);
}
function history(m) {
  if (!m.checks.length) return;
  $('#history').replaceChildren(h('h3', {}, 'Past checks'), h('div', { class: 'scroll' }, h('table', {}, h('tbody', {}, ...[...m.checks].reverse().map((c) => h('tr', {},
    h('td', {}, new Date(c.date).toLocaleString(undefined, { dateStyle: 'medium', timeStyle: 'short' })), h('td', { class: WORDS[c.level][1] }, WORDS[c.level][0])))))));
}

function chart(r, now) {
  const W = 620, H = 260, L = 6, R = 6, T = 14, B = 232, vals = [...r.usual, ...now.bands].filter((v) => v != null);
  const hi = Math.max(...vals) + 3, lo = Math.max(hi - 75, Math.min(...vals) - 3);
  const x = (i) => L + (i / (BANDS.length - 1)) * (W - L - R), y = (v) => T + ((hi - Math.max(lo, v)) / (hi - lo)) * (B - T);
  const line = (list) => list.map((v, i) => (v == null ? '' : `${x(i).toFixed(1)},${y(v).toFixed(1)}`)).filter(Boolean).join(' ');
  const usable = r.usual.map((v, i) => i).filter((i) => r.usual[i] != null);
  const edge = (sign) => usable.map((i) => `${x(i).toFixed(1)},${y(r.usual[i] + sign * Math.max(1, r.spread[i])).toFixed(1)}`);
  const svg = s('svg', { viewBox: `0 0 ${W} ${H}`, role: 'img', 'aria-label': 'Sound level by pitch, healthy against this recording. The table below has the numbers.' });
  for (const f of [100, 300, 1000, 3000, 10000]) {
    const at = x((Math.log2(f / BANDS[0])) * 6);
    svg.append(s('line', { class: 'grid-line', x1: at, x2: at, y1: T, y2: B }), s('text', { x: at, y: B + 19, 'text-anchor': 'middle', style: 'font-size:13px' }, f >= 1000 ? `${f / 1000} kHz` : `${f} Hz`));
  }
  svg.append(s('polygon', { class: 'band', points: [...edge(1), ...edge(-1).reverse()].join(' ') }), s('polyline', { class: 'usual', points: line(r.usual) }), s('polyline', { class: 'now', points: line(now.bands) }));
  const rule = s('line', { y1: T, y2: B, stroke: 'var(--ink)', 'stroke-width': 1, visibility: 'hidden' }), tip = h('div', { class: 'tip', hidden: true, 'aria-hidden': 'true' });
  svg.append(rule);
  svg.addEventListener('pointermove', (e) => {
    const b = svg.getBoundingClientRect(), i = Math.max(0, Math.min(BANDS.length - 1, Math.round((((e.clientX - b.left) / b.width) * W - L) / (W - L - R) * (BANDS.length - 1))));
    if (r.usual[i] == null || now.bands[i] == null) return;
    const d = now.bands[i] - r.usual[i];
    rule.setAttribute('x1', x(i)); rule.setAttribute('x2', x(i)); rule.setAttribute('visibility', 'visible');
    tip.hidden = false; tip.textContent = `${Math.round(BANDS[i])} Hz: ${Math.abs(d) < 1 ? 'about the same' : `${Math.abs(d).toFixed(0)} dB ${d > 0 ? 'louder' : 'quieter'}`}`;
    tip.style.left = Math.max(6, Math.min(innerWidth - tip.offsetWidth - 6, e.clientX - tip.offsetWidth / 2)) + 'px'; tip.style.top = e.clientY - 46 + 'px';
  });
  svg.addEventListener('pointerleave', () => { tip.hidden = true; rule.setAttribute('visibility', 'hidden'); });
  $('#chart').replaceChildren(svg, tip);
  $('#table').replaceChildren(h('table', {}, h('thead', {}, h('tr', {}, ...['Pitch', 'Healthy (dB)', 'Now (dB)', 'Change (dB)'].map((t) => h('th', {}, t)))),
    h('tbody', {}, ...usable.filter((i) => now.bands[i] != null).map((i) => h('tr', {}, ...[`${Math.round(BANDS[i])} Hz`, r.usual[i].toFixed(1), now.bands[i].toFixed(1), (now.bands[i] - r.usual[i]).toFixed(1)].map((t) => h('td', {}, t)))))));
}

function take(samples, rate) {
  const print = fingerprint(samples, rate), wrong = problems(print), m = current();
  if (wrong) { status.textContent = wrong; return; }
  if (m.healthy.length < NEED) {
    m.healthy.push(print);
    status.textContent = m.healthy.length < NEED ? 'Saved. Move away, come back, and record the next one.' : 'It now knows what healthy sounds like. Come back in a few weeks, or try a check right now.';
  } else {
    m.checks.push({ date: new Date().toISOString(), level: compare(m.healthy, print).level, print });
    m.checks = m.checks.slice(-30);
    status.textContent = '';
  }
  save(); render();
  if (m.checks.length && innerWidth < 860) $('#out').scrollIntoView({ behavior: 'smooth' });
}

async function record() {
  let stream, ctx;
  const button = $('#record'), meter = $('#meter');
  if (!navigator.mediaDevices?.getUserMedia) { status.textContent = 'This browser cannot record here. Try the sound file option.'; return; }
  button.disabled = true;
  try {
    // Phones normally scrub steady hum out of calls, which is exactly the part needed here.
    stream = await navigator.mediaDevices.getUserMedia({ audio: { echoCancellation: false, noiseSuppression: false, autoGainControl: false, channelCount: 1 } });
    ctx = new (window.AudioContext || window.webkitAudioContext)();
    await ctx.audioWorklet.addModule('recorder.js');
    await ctx.resume();
    const node = new AudioWorkletNode(ctx, 'recorder'), chunks = [], skip = ctx.sampleRate * 0.5, want = ctx.sampleRate * SECONDS;
    let got = 0;
    meter.hidden = false;
    await new Promise((done, fail) => {
      const guard = setTimeout(() => fail(new Error('silent microphone')), (SECONDS + 8) * 1000);
      stream.getAudioTracks()[0].addEventListener('ended', () => fail(new Error('microphone stopped')));
      node.port.onmessage = ({ data: c }) => {
        got += c.length;
        if (got > skip) chunks.push(c); // the first moment has the tap on the screen in it
        meter.firstElementChild.style.width = Math.min(100, ((got - skip) / want) * 100) + '%';
        const left = Math.ceil((want + skip - got) / ctx.sampleRate), text = `Listening... ${Math.max(0, left)}`;
        if (status.textContent !== text) status.textContent = text;
        if (got >= want + skip) { node.port.onmessage = null; clearTimeout(guard); done(); }
      };
      ctx.createMediaStreamSource(stream).connect(node);
    });
    const all = new Float32Array(chunks.reduce((n, c) => n + c.length, 0)); let at = 0;
    for (const c of chunks) { all.set(c, at); at += c.length; }
    take(all, ctx.sampleRate);
  } catch (e) {
    console.warn(e);
    status.textContent = e.name === 'NotAllowedError' ? 'The microphone is blocked. Allow it for this page in your browser settings, then try again.'
      : e.name === 'NotFoundError' ? 'No microphone was found. Try the sound file option.' : 'Recording stopped early. Please try again.';
  } finally {
    stream?.getTracks().forEach((t) => t.stop()); ctx?.close();
    meter.hidden = true; button.disabled = false;
  }
}

$('#record').addEventListener('click', record);
$('#file').addEventListener('change', async (e) => {
  const f = e.target.files[0]; if (!f) return;
  status.textContent = 'Reading the file...';
  const ctx = new (window.AudioContext || window.webkitAudioContext)();
  try {
    const b = await ctx.decodeAudioData(await f.arrayBuffer());
    take(b.getChannelData(0).slice(0, b.sampleRate * 20), b.sampleRate);
  } catch { status.textContent = 'That file could not be read as sound. Try a WAV, MP3 or M4A file.'; }
  ctx.close(); e.target.value = '';
});
$('#machine').addEventListener('change', (e) => { data.at = e.target.value === 'new' ? -1 : +e.target.value; status.textContent = ''; save(); render(); if (data.at < 0) $('#name').focus(); });
$('#new').addEventListener('submit', (e) => {
  e.preventDefault();
  const name = $('#name').value.trim(); if (!name) { $('#name').focus(); return; }
  data.list.push({ name, healthy: [], checks: [] }); data.at = data.list.length - 1; $('#name').value = ''; save(); render();
});
$('#restart').addEventListener('click', () => { if (confirm(`Forget the healthy recordings and past checks of ${current().name}?`)) { Object.assign(current(), { healthy: [], checks: [] }); status.textContent = ''; save(); render(); } });
$('#remove').addEventListener('click', () => { if (confirm(`Delete ${current().name}?`)) { data.list.splice(data.at, 1); data.at = data.list.length - 1; status.textContent = ''; save(); render(); } });
$('#demo').addEventListener('click', () => {
  const rate = 24000, make = (o) => fingerprint(fakeFan({ rate, seconds: 5, ...o }), rate);
  show(make({ seed: 9, wear: 1 }), [1, 2, 3].map((seed) => make({ seed })), null, 'Made up worn fan');
});
render();
