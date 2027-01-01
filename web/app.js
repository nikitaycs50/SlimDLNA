'use strict';
// Control panel in the browser. Views, buttons and keys are the same as in the
// terminal (src/tui.cpp). All text from the server is added as text, never as HTML.

const $ = id => document.getElementById(id);
const VIEWS = ['status', 'videos', 'log', 'help'];
const LEVELS = ['important messages only', 'requests', 'details', 'everything, including full messages'];
const CONVERT = {auto: 'automatic', always: 'always', never: 'never'};
const REOPEN = '. Open the list on the TV again';
const MAX_LINES = 5000;

let status = null;
let view = 'status';
let videos = [];
let videosVersion = '';
let log = {first: 0, next: 0, lines: []};
let following = true;
let wrapped = false;
let messageTimer;
const rates = new Map();

// --- Helpers

function element(tag, className, text) {
  const e = document.createElement(tag);
  if (className) e.className = className;
  if (text !== undefined) e.textContent = text;
  return e;
}

function formatTime(seconds) {
  const two = n => String(Math.floor(n) % 60).padStart(2, '0');
  return `${Math.floor(seconds / 3600)}:${two(seconds / 60)}:${two(seconds)}`;
}

function formatSize(bytes) {
  const units = ['B', 'KB', 'MB', 'GB', 'TB'];
  let unit = 0;
  for (; bytes >= 1024 && unit < units.length - 1; ++unit) bytes /= 1024;
  return `${unit ? bytes.toFixed(2) : bytes} ${units[unit]}`;
}

function formatAgo(seconds) {
  return seconds < 5 ? 'now' : seconds < 60 ? `${seconds} s ago`
    : seconds < 3600 ? `${Math.floor(seconds / 60)} min ago` : `${Math.floor(seconds / 3600)} h ago`;
}

function showMessage(text) {
  $('message').textContent = text;
  clearTimeout(messageTimer);
  messageTimer = setTimeout(() => { $('message').textContent = ''; }, 4000);
}

async function get(url) {
  const response = await fetch(url, {cache: 'no-store'});
  if (!response.ok) throw new Error(`${url}: ${response.status}`);
  return response.json();
}

async function post(url, body = '') {
  const response = await fetch(url, {method: 'POST', body, headers: {'X-SlimDLNA': '1', 'Content-Type': 'text/plain'}});
  const answer = await response.json();
  return {ok: response.ok, status: response.status, error: answer.error};
}

// --- PIN

let afterLogin = null;

function askPin(next) {
  afterLogin = next;
  $('pin').value = '';
  $('pin-error').textContent = '';
  $('pin-dialog').showModal();
}

$('pin-dialog').querySelector('form').addEventListener('submit', async event => {
  event.preventDefault();
  try {
    const answer = await post('/api/login', $('pin').value.trim());
    if (!answer.ok) {
      $('pin-error').textContent = answer.error;
      $('pin').select();
      return;
    }
    $('pin-dialog').close();
    await refresh();
    if (afterLogin) afterLogin();
  } catch {
    $('pin-error').textContent = 'The server does not answer. Is it still running?';
  }
});
$('pin-cancel').addEventListener('click', () => $('pin-dialog').close());

// --- Commands

async function change(url, body, message) {
  if (!status) return;
  if (!status.mayChange) {
    askPin(() => change(url, body, message));
    return;
  }
  try {
    const answer = await post(url, body);
    if (answer.status === 401) askPin(() => change(url, body, message)); // The server was restarted
    else showMessage(answer.ok ? message : answer.error);
    await refresh();
  } catch {
    setLost();
  }
}

const commands = {
  level(step = 1) {
    const level = (status.level + step) % 4;
    return change('/api/level', String(level), `Log level: ${LEVELS[level]}`);
  },
  convert() {
    const next = {auto: 'always', always: 'never', never: 'auto'}[status.convert];
    return change('/api/convert', next, `Converting: ${CONVERT[next]}${REOPEN}`);
  },
  folders() {
    return change('/api/folders', status.folders ? 'off' : 'on',
                  (status.folders ? 'Showing one list, newest first' : 'Showing your folders') + REOPEN);
  },
  simple() {
    return change('/api/simple', status.simple ? 'off' : 'on', `Simple mode ${status.simple ? 'off' : 'on'}${REOPEN}`);
  },
  rescan() {
    if (status.scanning) return showMessage('Already scanning');
    return change('/api/rescan', '', 'Looking for new videos...');
  },
  quit() {
    if (!status.mayChange) return askPin(commands.quit);
    const count = status.streams.length;
    $('quit-text').textContent = (count ? `${count} ${count === 1 ? 'video is' : 'videos are'} playing. ` : '') +
      'You can only start it again on the computer.';
    $('quit-dialog').showModal();
  },
};
for (const name of Object.keys(commands)) {
  $(name).addEventListener('click', () => { if (status) commands[name](); });
}
$('quit-no').addEventListener('click', () => $('quit-dialog').close());
$('quit-yes').addEventListener('click', async () => {
  $('quit-dialog').close();
  await change('/api/quit', '', 'Stopping the server...');
});

// --- Views

function show(name) {
  view = name;
  for (const other of VIEWS) {
    $(other).hidden = other !== name;
    $(`tab-${other}`).setAttribute('aria-selected', String(other === name));
  }
  if (status) draw();
}
VIEWS.forEach(name => $(`tab-${name}`).addEventListener('click', () => show(name)));

function drawStatus() {
  const s = status;
  $('server').replaceChildren(element('span', 'good', '● running'));
  if (s.scanning) $('server').append(element('span', 'warn', '  scanning for videos...'));
  $('path').textContent = s.path;
  $('count').textContent = s.videos + (s.folderCount ? ` in ${s.folderCount} folders` : '');
  const p = s.previews;
  $('previews').textContent = !p ? 'off' : p.ready + p.failed < p.total ? `creating ${p.ready + p.failed} of ${p.total}`
    : `${p.ready} ready` + (p.failed ? `, ${p.failed} not possible` : '');
  $('converting').textContent = {auto: 'automatic, only what older TVs cannot play', always: 'every video', never: 'never'}[s.convert];

  $('streams').replaceChildren(...s.streams.map(stream => {
    const row = element('li');
    const title = element('span', 'title');
    title.append(element('span', 'good', '▶ '), stream.title);
    const rate = rates.get(stream.id);
    row.append(title, element('span', 'dim', stream.client), element('span', '', stream.mode),
               element('span', '', formatSize(stream.sent)), element('span', '', `${(rate.speed * 8 / 1e6).toFixed(1)} Mbit/s`));
    if (stream.size) {
      const bar = element('progress');
      bar.max = stream.size;
      bar.value = stream.offset + stream.sent;
      bar.setAttribute('aria-label', 'Sent');
      row.append(bar);
    } else if (stream.start) {
      row.append(element('span', '', `from ${formatTime(stream.start)}`));
    }
    return row;
  }));
  if (!s.streams.length) $('streams').append(element('li', 'dim', `Nothing. Choose “${s.name}” on your TV`));

  $('devices').replaceChildren(...s.devices.map(device => {
    const row = element('li');
    row.append(element('span', '', device.ip), element('span', 'device', device.name), element('span', 'dim', formatAgo(device.ago)));
    return row;
  }));
  if (!s.devices.length) $('devices').append(element('li', 'dim', 'None yet'));

  $('latest').replaceChildren(...log.lines.filter(line => line.replace(/\x1b\[[\d;]*m/g, '').trim()).slice(-10).map(logLine));
}

function drawControls() {
  const s = status;
  $('version').textContent = s.version;
  $('name').textContent = s.name;
  $('address').textContent = s.address;
  $('uptime').textContent = `up ${formatTime(s.uptime)}`;
  document.title = s.streams.length ? `▶ ${s.streams[0].title} - ${s.name}` : s.name;
  const label = (id, text) => { $(id).querySelector('b').textContent = text; };
  label('level', s.level ? '-' + 'v'.repeat(s.level) : 'quiet');
  label('convert', CONVERT[s.convert]);
  label('folders', s.folders ? 'folders' : 'one list');
  label('simple', s.simple ? 'on' : 'off');
  label('rescan', s.scanning ? 'Scanning...' : 'Rescan');
}

function drawVideos() {
  const wanted = $('search').value.trim().toLowerCase();
  const found = videos.filter(v => `${v.folder}/${v.name}`.toLowerCase().includes(wanted));
  $('rows').replaceChildren(...found.map(video => {
    const row = element('tr');
    const name = element('td');
    if (video.preview) {
      const picture = element(video.preview === 'ready' ? 'img' : 'span', 'picture');
      if (video.preview === 'ready') {
        picture.loading = 'lazy';
        picture.alt = '';
        picture.src = `/thumb/${video.id}`;
      }
      name.append(picture);
    }
    const text = element('span');
    if (status.folders && video.folder) text.append(element('span', 'dim', `${video.folder}/`));
    text.append(video.name);
    name.append(text);
    const color = {original: 'good', repackaged: 'accent', converted: 'warn'}[video.gets];
    row.append(name, element('td', '', formatTime(video.seconds)), element('td', '', formatSize(video.size)),
               element('td', '', video.codec), element('td', color, video.gets));
    return row;
  }));
  $('no-videos').hidden = found.length > 0;
}
$('search').addEventListener('input', drawVideos);

// --- Log

const COLORS = {90: '#8ea0b8', 91: '#ff7b7b', 92: '#5fd38d', 93: '#f2c14e', 94: '#64b5f6', 95: '#d19af0', 96: '#5fd0e6', 97: '#ffffff'};

// Turn a line with terminal colors into an element
function logLine(line) {
  const result = element('div');
  let color = '', bold = false;
  for (const part of line.split(/(\x1b\[[\d;]*m)/)) {
    if (part.startsWith('\x1b[')) {
      for (const code of part.slice(2, -1).split(';').map(Number)) {
        if (code === 0) [color, bold] = ['', false];
        else if (code === 1) bold = true;
        else if (COLORS[code]) color = COLORS[code];
      }
    } else if (part) {
      const span = element('span', '', part);
      if (color) span.style.color = color;
      if (bold) span.style.fontWeight = '700';
      result.append(span);
    }
  }
  return result;
}

const lines = $('lines');

async function updateLog() {
  const part = await get(`/api/log?from=${log.next}`);
  const restarted = part.next < log.next;
  const kept = restarted ? [] : log.lines.slice(Math.max(0, part.first - log.first));
  log = {first: 0, next: part.next, lines: kept.concat(part.lines).slice(-MAX_LINES)};
  log.first = log.next - log.lines.length;

  // Keep what is on the screen, so that selected text and the position stay
  while (lines.childElementCount > kept.length) lines.firstChild.remove();
  lines.append(...part.lines.map(logLine));
  while (lines.childElementCount > log.lines.length) lines.firstChild.remove();
}

function drawLog() {
  if (following) lines.scrollTop = lines.scrollHeight;
  $('live').textContent = following ? '● live' : 'Jump to newest line';
  $('live').className = following ? 'good' : 'warn';
}
lines.addEventListener('scroll', () => {
  following = lines.scrollHeight - lines.scrollTop - lines.clientHeight < 30;
  drawLog();
});
$('live').addEventListener('click', () => { following = true; drawLog(); });
function toggleWrap() {
  wrapped = !wrapped;
  lines.classList.toggle('wrap', wrapped);
  $('wrap').querySelector('span').textContent = wrapped ? 'Cut long lines' : 'Wrap long lines';
  drawLog();
}
$('wrap').addEventListener('click', toggleWrap);
const clearLog = () => change('/api/log/clear', '', 'Log cleared');
$('clear').addEventListener('click', clearLog);

// --- Updates

function draw() {
  drawControls();
  if (view === 'status') drawStatus();
  if (view === 'log') drawLog();
}

function setLost() {
  document.body.classList.add('lost');
  $('server').replaceChildren(element('span', 'warn', 'not running, or not reachable. This page reconnects by itself'));
  $('name').textContent = 'no connection';
  $('uptime').textContent = '';
}

function updateRates() {
  const now = performance.now() / 1000;
  const active = new Set();
  for (const {id, sent} of status.streams) {
    active.add(id);
    const last = rates.get(id);
    if (!last) rates.set(id, {time: now, sent, speed: 0});
    else if (now - last.time >= 1) rates.set(id, {time: now, sent, speed: Math.max(0, sent - last.sent) / (now - last.time)});
  }
  for (const id of rates.keys()) if (!active.has(id)) rates.delete(id);
}

let updating = null;

function update() {
  // Requests that take long must not pile up
  updating ??= (async () => {
    try {
      status = await get('/api/status');
      updateRates();
      await updateLog();
      const version = `${status.update} ${status.previews?.ready} ${status.previews?.failed}`;
      if (view === 'videos' && version !== videosVersion) {
        videos = await get('/api/videos');
        videosVersion = version;
        drawVideos();
      }
      document.body.classList.remove('lost');
      draw();
    } catch {
      setLost();
    } finally {
      updating = null;
    }
  })();
  return updating;
}
// After a change: an update that is already on its way still has the old values
async function refresh() {
  await updating;
  await update();
}
$('tab-videos').addEventListener('click', refresh);

document.addEventListener('visibilitychange', () => { if (!document.hidden) update(); });
setInterval(() => { if (!document.hidden) update(); }, 1000);
update();

// --- Keys

document.addEventListener('keydown', event => {
  if (event.metaKey || event.ctrlKey || event.altKey || document.querySelector('dialog[open]')) return;
  if (event.target.matches('input')) {
    if (event.key === 'Escape') event.target.blur();
    return;
  }
  const keys = {
    1: () => show('status'), 2: () => { show('videos'); refresh(); }, 3: () => show('log'),
    '?': () => show(view === 'help' ? 'status' : 'help'), h: () => show(view === 'help' ? 'status' : 'help'),
    v: () => commands.level(), V: () => commands.level(3),
    t: commands.convert, s: commands.simple, f: commands.folders, r: commands.rescan, q: commands.quit,
  };
  if (view === 'log') Object.assign(keys, {w: toggleWrap, c: clearLog, End: () => $('live').click()});
  const action = keys[event.key];
  if (!action || (!status && !'123?h'.includes(event.key))) return;
  event.preventDefault();
  action();
});
