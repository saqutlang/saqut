// The data of the laboratory panel, without VS Code: node test/lab.js
'use strict';
const assert = require('assert');
const data = require('../lab/data');

assert.strictEqual(data.parseSnapshot('{"version":2,"tree":['), null);
assert.strictEqual(data.parseSnapshot('{"version":1,"tree":[]}'), null);
assert.strictEqual(data.parseSnapshot('null'), null);

assert.deepStrictEqual(data.parsePlace('a.sqt:12'), { file: 'a.sqt', line: 12 });
assert.deepStrictEqual(data.parsePlace('produce  my file.sqt:2'), { file: 'my file.sqt', line: 2 });
assert.deepStrictEqual(data.parsePlace('f  a.sqt:3 via g'), { file: 'a.sqt', line: 3 });
assert.deepStrictEqual(data.parsePlace('4 threads spawned at a.sqt:11:9'),
  { file: 'a.sqt', line: 11 });
assert.deepStrictEqual(data.parsePlace('array:161'), { module: 'array', line: 161 });
for (const none of ['runtime', 'C', '', 'main thread', '(unknown place)', undefined]) {
  assert.strictEqual(data.parsePlace(none), null);
}

const entry = (depth, name, place, calls, totalMs, waitedMs = 0) =>
  ({ depth, name, place, calls, totalMs, selfMs: totalMs, waitedMs });
const tree = [
  entry(0, 'main thread', '', 0, 10, 4),
  entry(1, 'main', 'a.sqt:9', 1, 10, 4),
  entry(2, 'walk', 'a.sqt:1', 3, 5),
  entry(3, 'walk', 'a.sqt:1', 2, 2),
  entry(2, 'print', 'runtime', 1, 1),
  entry(2, 'print', 'runtime', 1, 1),
  entry(2, 'mutex.lock', 'runtime', 4, 4, 4),
  entry(0, 'thread spawned at a.sqt:12:5', '', 0, 6, 6),
  entry(1, 'sleep', 'runtime', 1, 6, 6),
];
const root = data.buildTree(tree);
assert.deepStrictEqual(root.children.map((c) => c.kind), ['thread', 'thread']);
assert.strictEqual(root.totalMs, 16);
assert.strictEqual(root.children[1].place, 'thread spawned at a.sqt:12:5');
assert.strictEqual(root.children[1].label, 'thread :12');
const main = root.children[0].children[0];
assert.strictEqual(main.kind, 'user');
assert.deepStrictEqual(main.children.map((c) => c.kind), ['user', 'runtime', 'runtime', 'wait']);
assert.notStrictEqual(main.children[1].key, main.children[2].key);
assert.strictEqual(data.buildTree(tree).children[0].key, root.children[0].key);
// a depth that skips, and no entry at all
assert.strictEqual(data.buildTree([entry(5, 'x', 'runtime', 1, 1)]).children.length, 1);
assert.deepStrictEqual(data.buildTree([]).children, []);

// a function under itself is not counted twice
assert.deepStrictEqual(data.functionTotals(root), [
  { file: 'a.sqt', line: 9, calls: 1, totalMs: 10 },
  { file: 'a.sqt', line: 1, calls: 5, totalMs: 5 },
]);
assert.deepStrictEqual(data.locks(root), [
  { name: 'main', place: 'a.sqt:9', calls: 4, waitedMs: 4 }]);

const snapshot = (sequence, ms, running, sleep) => ({ version: 2, sequence, ms, threads: 2,
  tree: sleep ? [entry(0, 'main thread', '', 0, sleep, sleep),
    entry(1, 'sleep', 'runtime', 1, sleep, sleep)] : [],
  workers: [{ runningMs: running, idleMs: 0, idleWhileReadyMs: 0 },
    { runningMs: 0, idleMs: 0, idleWhileReadyMs: 0 }],
  memory: { residentBytes: 1000 * sequence, bytes: 10, allocations: 1 } });
const history = new data.History(6);
assert.strictEqual(data.viewModel(history), null);
assert.ok(history.add(snapshot(1, 0, 0, 0)));
assert.ok(history.add(snapshot(2, 100, 100, 50)));
assert.ok(!history.add(snapshot(2, 100, 100, 50)));
// the entry fell out of the tree: the sum does not go back
assert.ok(history.add(snapshot(3, 200, 150, 0)));
const model = data.viewModel(history);
assert.strictEqual(model.summary.peakResident, 3000);
assert.strictEqual(model.timeline.length, 2);
assert.strictEqual(model.timeline[0].running, 0.5);
assert.deepStrictEqual(model.timeline[0].waits, { sleep: 0.5 });
assert.deepStrictEqual(model.timeline[1].waits, {});
assert.strictEqual(model.timeline[1].running, 0.25);
for (let i = 4; i <= 100; i += 1) history.add(snapshot(i, i * 100, 150, 50));
assert.ok(history.samples.length <= 6);
assert.strictEqual(history.samples[0].ms, 0);
assert.strictEqual(history.samples[history.samples.length - 1].ms, 10000);
assert.strictEqual(history.peakResident, 100000);

// only the last picture was seen: the whole run is one interval
const late = new data.History();
late.add(snapshot(2, 40, 40, 20));
assert.deepStrictEqual(data.viewModel(late).timeline.map((p) => [p.from, p.to, p.running]),
  [[0, 40, 0.5]]);

assert.strictEqual(data.formatMs(0), '0 ms');
assert.strictEqual(data.formatMs(0.3544), '0.354 ms');
assert.strictEqual(data.formatMs(35.62), '35.6 ms');
assert.strictEqual(data.formatMs(2500), '2.50 s');
assert.strictEqual(data.lensTitle({ calls: 1, totalMs: 2 }), '1 call, 2.0 ms');
assert.strictEqual(data.lensTitle({ calls: 20001, totalMs: 4.378 }), '20,001 calls, 4.4 ms');
console.log('laboratory data checks passed');
