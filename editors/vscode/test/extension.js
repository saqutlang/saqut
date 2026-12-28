// Checks what can be checked without VS Code: the manifest and the executable lookup.
const assert = require('assert');
const fs = require('fs');
const os = require('os');
const path = require('path');
const { findExecutable } = require('../executable');
const manifest = require('../package.json');

const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'saqut ext '));
const binary = path.join(directory, 'saqut');
fs.writeFileSync(binary, '#!/bin/sh\n', { mode: 0o755 });
fs.writeFileSync(path.join(directory, 'plain'), '', { mode: 0o644 });
assert.strictEqual(findExecutable('saqut', `/nowhere:${directory}`), binary);
assert.strictEqual(findExecutable('', directory), binary);
assert.strictEqual(findExecutable(binary, ''), binary);
assert.strictEqual(findExecutable('plain', directory), null);
assert.strictEqual(findExecutable('saqut', ''), null);
assert.strictEqual(findExecutable(directory, ''), null);
assert.strictEqual(findExecutable('./saqut', directory), null);
assert.strictEqual(findExecutable('./saqut', '', ['/nowhere', directory]), binary);
assert.strictEqual(findExecutable('./plain', '', [directory]), null);
assert.strictEqual(findExecutable('../saqut', '', [path.join(directory, 'inner')]), binary);
fs.rmSync(directory, { recursive: true });

const commands = manifest.contributes.commands.map((c) => c.command);
assert.deepStrictEqual(commands, ['saqut.runFile', 'saqut.measure', 'saqut.clearMeasurement',
  'saqut.restartServer']);
assert.strictEqual(manifest.contributes.debuggers[0].type, 'saqut');
assert.strictEqual(manifest.dependencies['vscode-languageclient'], '9.0.1');

// `<` is also "less than": as a bracket pair VS Code paints it red wherever it has no partner.
const language = require('../language-configuration.json');
for (const list of [language.brackets, language.colorizedBracketPairs || []])
  assert.deepStrictEqual(list.filter((pair) => /[<>]/.test(pair.join(''))), []);
console.log('extension checks passed');
