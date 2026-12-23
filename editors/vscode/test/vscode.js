// Runs the extension inside the installed VS Code, without a window: node test/vscode.js
// Its profile and extension directory are temporary; the user's own are not touched.
// SAQUT_UNDER_TEST names the saqut executable (default: ../../build-release/saqut, then PATH).
'use strict';
const fs = require('fs');
const os = require('os');
const path = require('path');
const { spawn, spawnSync } = require('child_process');
const { findExecutable } = require('../executable');

const extension = path.join(__dirname, '..');
const repository = path.join(extension, '..', '..');

function fail(message) {
  console.error(`vscode test: ${message}`);
  process.exit(1);
}

if (spawnSync('code', ['--version']).status !== 0) {
  fail('the `code` command of VS Code is not installed or not in PATH');
}
const built = path.join(repository, 'build-release', 'saqut');
const saqut = process.env.SAQUT_UNDER_TEST
  ? path.resolve(process.env.SAQUT_UNDER_TEST)
  : (fs.existsSync(built) ? built : findExecutable('saqut'));
if (!saqut || !fs.existsSync(saqut)) fail('no saqut executable: set SAQUT_UNDER_TEST');
if (!fs.existsSync(path.join(extension, 'node_modules'))) fail('run `npm ci` in editors/vscode first');

const root = fs.mkdtempSync(path.join(os.tmpdir(), 'saqut-vscode-'));
const workspace = path.join(root, 'çalışma alanı');
const user = path.join(root, 'user');
const result = path.join(root, 'result.txt');
fs.mkdirSync(workspace);
fs.mkdirSync(path.join(user, 'User'), { recursive: true });
// The settings this repository gives whoever opens it: they name ./build/saqut of the opened folder.
// REPOSITORY_SETTINGS=0 runs without them, as in a folder of its own.
if (process.env.REPOSITORY_SETTINGS === '0') {
  fs.writeFileSync(path.join(user, 'User', 'settings.json'), JSON.stringify({ 'saqut.path': saqut }));
} else {
  fs.mkdirSync(path.join(workspace, '.vscode'));
  for (const file of ['settings.json', 'launch.json']) {
    fs.copyFileSync(path.join(repository, '.vscode', file), path.join(workspace, '.vscode', file));
  }
  fs.mkdirSync(path.join(workspace, 'build'));
  fs.symlinkSync(saqut, path.join(workspace, 'build', 'saqut'));
}

const environment = { ...process.env, SAQUT_TEST_RESULT: result };
for (const name of Object.keys(environment)) {
  // set inside a VS Code terminal; they would attach to that window
  if (name === 'ELECTRON_RUN_AS_NODE' || name.startsWith('VSCODE_')) delete environment[name];
}
const child = spawn('code', [
  '--ozone-platform=headless', '--disable-gpu', '--disable-workspace-trust', '--wait',
  `--user-data-dir=${user}`, `--extensions-dir=${path.join(root, 'extensions')}`,
  `--extensionDevelopmentPath=${extension}`,
  `--extensionTestsPath=${path.join(__dirname, 'vscode', 'index.js')}`,
  workspace,
], { env: environment, detached: true, stdio: ['ignore', 'pipe', 'pipe'] });

let log = '';
child.stdout.on('data', (data) => { log += data; });
child.stderr.on('data', (data) => { log += data; });
const stop = () => { try { process.kill(-child.pid, 'SIGKILL'); } catch { /* already gone */ } };
const limit = setTimeout(() => { console.error('vscode test: timeout'); stop(); }, 180000);
child.on('close', (code) => {
  clearTimeout(limit);
  stop();
  const report = fs.existsSync(result) ? fs.readFileSync(result, 'utf8') : '';
  process.stdout.write(report);
  const passed = code === 0 && /^all passed$/m.test(report);
  if (!passed) console.error(`vscode test failed (code ${code})\n${log.slice(-4000)}`);
  fs.rmSync(root, { recursive: true, force: true, maxRetries: 5, retryDelay: 200 });
  process.exit(passed ? 0 : 1);
});
