// Turns the pictures `saqut lab --live` writes (docs/research/lab-live.md) into what the panel
// shows. No VS Code here: test/lab.js runs it in Node.
'use strict';

const MOST_SAMPLES = 2000;

function parseSnapshot(text) {
  let value;
  try {
    value = JSON.parse(text);
  } catch {
    return null;
  }
  if (!value || value.version !== 2 || !Array.isArray(value.tree)) return null;
  return value;
}

// Where a place of the report points: {file, line} of the user's source, {module, line} of the
// standard library, or null ("runtime", "C", a thread without a place).
// "a.sqt:12" · "produce  a.sqt:12 via x" · "thread spawned at a.sqt:28:5" · "array:161"
function parsePlace(text) {
  if (typeof text !== 'string') return null;
  let rest = text.split(' via ')[0];
  const spawned = rest.indexOf('spawned at ');
  if (spawned >= 0) rest = rest.slice(spawned + 'spawned at '.length);
  else if (rest.includes('  ')) rest = rest.slice(rest.lastIndexOf('  ') + 2);
  let match = /^(.+\.sqt):(\d+)(?::\d+)?$/.exec(rest);
  if (match) return { file: match[1], line: Number(match[2]) };
  match = /^([A-Za-z_][A-Za-z0-9_/]*):(\d+)$/.exec(rest);
  return match ? { module: match[1], line: Number(match[2]) } : null;
}

function kindOf(name, place, depth, waitedMs) {
  if (depth === 0) return 'thread';
  if (place === 'runtime') return waitedMs > 0 ? 'wait' : 'runtime';
  if (place === 'C') return 'c';
  const where = parsePlace(place);
  if (where && where.file) return 'user';
  return 'std';
}

// The preorder list with depths as a tree under one root. `key` stays the same from picture to
// picture, so that zoom and focus survive an update.
function buildTree(entries) {
  const root = { key: '', name: 'all threads', label: 'all threads', place: '', kind: 'root', calls: 0,
    totalMs: 0, selfMs: 0, waitedMs: 0, children: [] };
  const open = [root];
  for (const entry of entries || []) {
    const depth = Math.max(0, Math.min(entry.depth | 0, open.length - 1));
    open.length = depth + 1;
    const parent = open[depth];
    let key = `${parent.key}\u0001${entry.name}\u0002${entry.place}`;
    const twins = parent.children.filter((c) => c.name === entry.name && c.place === entry.place);
    if (twins.length) key += `\u0003${twins.length}`;
    // a thread's entry has no place of its own; its name says where it was spawned
    const place = entry.place || (parsePlace(entry.name) ? entry.name : '');
    // "4 threads spawned at a.sqt:11:9" is too long for a frame: "4 threads :11"
    const spawned = depth === 0 && /^(?:(\d+) threads|thread) spawned at .*:(\d+):\d+$/.exec(entry.name);
    const label = spawned
      ? `${spawned[1] ? `${spawned[1]} threads` : 'thread'} :${spawned[2]}` : entry.name;
    const node = { key, name: entry.name, label, place, kind: kindOf(entry.name, entry.place, depth, entry.waitedMs),
      calls: entry.calls, totalMs: entry.totalMs, selfMs: entry.selfMs,
      waitedMs: entry.waitedMs, children: [] };
    parent.children.push(node);
    open.push(node);
  }
  for (const thread of root.children) {
    root.totalMs += thread.totalMs;
    root.waitedMs += thread.waitedMs;
  }
  return root;
}

// What the time axis needs of one picture; every number is "since the start".
function sampleOf(snapshot, previous) {
  const waits = {};
  for (const entry of snapshot.tree) {
    if (entry.place === 'runtime' && entry.waitedMs > 0) {
      waits[entry.name] = (waits[entry.name] || 0) + entry.waitedMs;
    }
  }
  // the tree of a picture is cut at 200 entries: a sum must not go back
  for (const [name, ms] of Object.entries(previous ? previous.waits : {})) {
    waits[name] = Math.max(ms, waits[name] || 0);
  }
  const workers = snapshot.workers || [];
  const sum = (field) => workers.reduce((total, worker) => total + worker[field], 0);
  const memory = snapshot.memory || {};
  return {
    ms: snapshot.ms,
    resident: memory.residentBytes || 0,
    bytes: memory.bytes || 0,
    workers: workers.length,
    running: sum('runningMs'),
    idle: sum('idleMs'),
    idleReady: sum('idleWhileReadyMs'),
    waits,
  };
}

// The pictures of one run, oldest first.
class History {
  constructor(limit = MOST_SAMPLES) {
    this.limit = limit;
    this.samples = [];
    this.latest = null;
    this.peakResident = 0;
  }

  // false: not newer than what is already there
  add(snapshot) {
    if (this.latest && snapshot.sequence <= this.latest.sequence) return false;
    this.latest = snapshot;
    // a short run overwrites the picture of the start before it is read: the sums start at zero
    if (!this.samples.length && snapshot.ms > 0) {
      this.samples.push({ ms: 0, resident: (snapshot.memory || {}).residentBytes || 0, bytes: 0,
        workers: 0, running: 0, idle: 0, idleReady: 0, waits: {} });
    }
    this.samples.push(sampleOf(snapshot, this.samples[this.samples.length - 1]));
    this.peakResident = Math.max(this.peakResident, (snapshot.memory || {}).residentBytes || 0);
    // a long run: every other old picture goes; the numbers are sums, so differences stay right
    if (this.samples.length > this.limit) {
      const half = this.samples.length >> 1;
      this.samples = this.samples.filter((_, i) => i === 0 || i >= half || i % 2 === 0);
    }
    return true;
  }
}

// What happened between two pictures, for the time axis.
function intervals(samples) {
  const result = [];
  for (let i = 1; i < samples.length; i += 1) {
    const before = samples[i - 1];
    const now = samples[i];
    const length = now.ms - before.ms;
    if (length <= 0) continue;
    // worker-milliseconds there were in this interval
    const room = Math.max(1, now.workers) * length;
    const share = (ms) => Math.min(1, Math.max(0, ms / room));
    const running = share(now.running - before.running);
    const idleReady = Math.min(1 - running, share(now.idleReady - before.idleReady));
    // how many threads were waiting on average, by what they waited for
    const waits = {};
    for (const [name, ms] of Object.entries(now.waits)) {
      const waited = ms - (before.waits[name] || 0);
      if (waited > 0) waits[name] = waited / length;
    }
    result.push({ from: before.ms, to: now.ms, resident: now.resident, bytes: now.bytes,
      workers: now.workers,
      running, idleReady, idle: 1 - running - idleReady, waits });
  }
  return result;
}

// Lock entries of the tree by the function that calls them; a picture says nothing about each
// mutex on its own.
function locks(root) {
  const rows = new Map();
  const walk = (node, parent) => {
    if (node.kind !== 'thread' && /^mutex\.lock/.test(node.name) && parent) {
      const id = `${parent.name}\u0002${parent.place}`;
      const row = rows.get(id) || { name: parent.name, place: parent.place, calls: 0, waitedMs: 0 };
      row.calls += node.calls;
      row.waitedMs += node.waitedMs;
      rows.set(id, row);
    }
    for (const child of node.children) walk(child, node);
  };
  walk(root, null);
  return [...rows.values()];
}

// Calls and time of each function of the user's source: what stands above it in the editor.
// A function under itself is not counted twice.
function functionTotals(root) {
  const rows = new Map();
  const walk = (node, inside) => {
    let within = inside;
    if (node.kind === 'user') {
      const where = parsePlace(node.place);
      const id = `${where.file}:${where.line}`;
      const row = rows.get(id) || { file: where.file, line: where.line, calls: 0, totalMs: 0 };
      row.calls += node.calls;
      if (!inside.has(id)) row.totalMs += node.totalMs;
      rows.set(id, row);
      within = new Set(inside).add(id);
    }
    for (const child of node.children) walk(child, within);
  };
  walk(root, new Set());
  return [...rows.values()];
}

function formatMs(ms) {
  if (!(ms > 0)) return '0 ms';
  if (ms < 0.001) return '<0.001 ms';
  if (ms < 1) return `${ms.toFixed(3)} ms`;
  if (ms < 100) return `${ms.toFixed(1)} ms`;
  if (ms < 1000) return `${Math.round(ms)} ms`;
  if (ms < 60000) return `${(ms / 1000).toFixed(2)} s`;
  return `${Math.floor(ms / 60000)} min ${Math.round((ms % 60000) / 1000)} s`;
}

// What stands above a function.
function lensTitle(row) {
  const calls = `${row.calls.toLocaleString('en-US')} ${row.calls === 1 ? 'call' : 'calls'}`;
  return `${calls}, ${formatMs(row.totalMs)}`;
}

// Everything the panel draws.
function viewModel(history) {
  const latest = history.latest;
  if (!latest) return null;
  const root = buildTree(latest.tree);
  const memory = latest.memory || {};
  return {
    summary: {
      ms: latest.ms,
      threads: latest.threads,
      resident: memory.residentBytes || 0,
      peakResident: history.peakResident,
      bytes: memory.bytes || 0,
      allocations: memory.allocations || 0,
      cut: latest.tree.length >= 200,
    },
    tree: root,
    timeline: intervals(history.samples),
    channels: latest.channels || [],
    otherChannels: latest.otherChannels || null,
    locks: locks(root),
    externs: latest.externTotals || [],
  };
}

module.exports = { parseSnapshot, parsePlace, buildTree, History, intervals, locks,
  functionTotals, viewModel,
  formatMs, lensTitle };
