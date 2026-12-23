// The checks that run inside VS Code (started by ../vscode.js).
'use strict';
const assert = require('assert');
const fs = require('fs');
const path = require('path');
const vscode = require('vscode');

const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const report = (line) => fs.appendFileSync(process.env.SAQUT_TEST_RESULT, `${line}\n`);

async function until(what, probe, seconds = 30) {
  for (let i = 0; i < seconds * 10; i++) {
    const value = await probe();
    if (value) return value;
    await sleep(100);
  }
  throw new Error(`timeout: ${what}`);
}

async function open(name, text) {
  const file = path.join(vscode.workspace.workspaceFolders[0].uri.fsPath, name);
  fs.writeFileSync(file, text);
  const document = await vscode.workspace.openTextDocument(file);
  const editor = await vscode.window.showTextDocument(document);
  return { document, editor };
}

const at = (document, text, offset = 0) =>
  document.positionAt(document.getText().indexOf(text) + offset);

const QUERIES = `int twice(n : int) {
    return n * 2;
}

int main() {
    let items : int[] = [1];
    print(twice(items.length));
    return 3;
}
`;

async function editing() {
  const { document, editor } = await open('sorgu.sqt', QUERIES);
  await vscode.extensions.getExtension('saqut.saqut-lang').activate();
  const errors = () => vscode.languages.getDiagnostics(document.uri)
    .filter((d) => d.severity === vscode.DiagnosticSeverity.Error);

  const definitions = await until('definition', async () => {
    const found = await vscode.commands.executeCommand(
      'vscode.executeDefinitionProvider', document.uri, at(document, 'twice(items', 2));
    return found && found.length && found;
  });
  const target = definitions[0].targetSelectionRange || definitions[0].range;
  assert.strictEqual(target.start.line, 0, 'definition of twice');
  report('ok definition');

  assert.strictEqual(errors().length, 0);
  const broken = at(document, 'return 3');
  await editor.edit((edit) => edit.insert(broken, 'missing();\n    '));
  await until('a diagnostic', () => errors().length > 0);
  await editor.edit((edit) =>
    edit.delete(new vscode.Range(broken, new vscode.Position(broken.line + 1, 4))));
  await until('the diagnostic to go', () => errors().length === 0);
  report('ok diagnostics');

  const place = at(document, 'return 3');
  await editor.edit((edit) => edit.insert(place, 'items.\n    '));
  const list = await vscode.commands.executeCommand(
    'vscode.executeCompletionItemProvider', document.uri, place.translate(0, 6), '.');
  const names = list.items.map((item) => item.label.label || item.label);
  assert(names.includes('push') && names.includes('length'), `completion: ${names.join(' ')}`);
  assert(!names.some((name) => name.startsWith('__')), 'hidden names offered');
  await editor.edit((edit) =>
    edit.delete(new vscode.Range(place, new vscode.Position(place.line + 1, 4))));
  await document.save();
  report('ok completion');

  const ended = new Promise((resolve) => {
    const listener = vscode.tasks.onDidEndTaskProcess((event) => {
      if (event.execution.task.source !== 'saQut') return;
      listener.dispose();
      resolve(event.exitCode);
    });
  });
  await vscode.commands.executeCommand('saqut.runFile');
  assert.strictEqual(await Promise.race([ended, sleep(30000)]), 3, 'exit code of Run File');
  report('ok run file');
}

// The path between the quotes of an import: the list, what an item replaces and what reopens it.
async function importPaths() {
  const folder = path.join(vscode.workspace.workspaceFolders[0].uri.fsPath, 'geo');
  fs.mkdirSync(folder, { recursive: true });
  fs.writeFileSync(path.join(folder, 'shapes.sqt'), 'export int area() { return 1; }\n');
  const { document } = await open('yol.sqt', 'import { area } from "ge";\n');
  const list = async (text, trigger) => {
    const found = await vscode.commands.executeCommand(
      'vscode.executeCompletionItemProvider', document.uri, at(document, text, text.length), trigger);
    return found.items;
  };
  const label = (item) => item.label.label || item.label;
  const items = await until('import paths', async () => {
    const found = await list('from "', '"');
    return found.some((item) => label(item) === 'geo/') && found;
  });
  assert(items.some((item) => label(item) === 'fs'), items.map(label).join(' '));
  const geo = items.find((item) => label(item) === 'geo/');
  assert.strictEqual(geo.command.command, 'editor.action.triggerSuggest');
  const range = geo.range.replacing || geo.range;
  assert.strictEqual(document.getText(range), 'ge');
  const edit = new vscode.WorkspaceEdit();
  edit.replace(document.uri, range, 'geo/');
  await vscode.workspace.applyEdit(edit);
  assert.deepStrictEqual((await list('geo/', '/')).map(label), ['shapes.sqt']);
  await document.save();
  report('ok import paths');
}

// Accepting a name that is not imported adds the import; the quick fix does the same.
async function automaticImports() {
  const { document, editor } = await open('oto.sqt', `int main() {
    let data : Result<byte[]> = readF("a");
    return 0;
}
`);
  const errors = () => vscode.languages.getDiagnostics(document.uri)
    .filter((d) => d.severity === vscode.DiagnosticSeverity.Error);
  const place = at(document, 'readF', 5);
  editor.selection = new vscode.Selection(place, place);
  await until('the automatic import to be accepted', async () => {
    await vscode.commands.executeCommand('editor.action.triggerSuggest');
    await sleep(1000);
    await vscode.commands.executeCommand('acceptSelectedSuggestion');
    await sleep(300);
    return document.getText().includes('readFile(');
  });
  assert(document.getText().startsWith('import { readFile } from "fs";\n\nint main()'),
    document.getText());
  await until('the program to be right', () => errors().length === 0);
  report('ok automatic import');

  await editor.edit((edit) => edit.delete(new vscode.Range(0, 0, 2, 0)));
  const missing = await until('the undefined name', () => errors()[0]);
  assert(missing.message.includes('import it: import { readFile } from "fs";'), missing.message);
  const actions = await vscode.commands.executeCommand(
    'vscode.executeCodeActionProvider', document.uri, missing.range);
  const fix = actions.find((action) => action.title === 'Import `readFile` from "fs"');
  assert(fix, actions.map((action) => action.title).join(' '));
  await vscode.workspace.applyEdit(fix.edit);
  await until('the quick fix to work', () => errors().length === 0);
  const call = at(document, 'readFile("a"', 'readFile('.length);
  const help = await vscode.commands.executeCommand(
    'vscode.executeSignatureHelpProvider', document.uri, call, '(');
  assert(help.signatures[0].label.startsWith('Result<byte[]> readFile('),
    help.signatures.map((signature) => signature.label).join(' '));
  await document.save();
  report('ok quick fix and signature help');
}

const PROGRAM = `int add(a : int, b : int) {
    let sum : int = a + b;
    return sum;
}
int main() {
    let items : int[] = [1, 2];
    let total : int = add(40, 2);
    print(total);
    print(items[total]);
    return 0;
}
`;

async function debugging() {
  const { document } = await open('hata.sqt', PROGRAM);
  const stops = [];
  const failures = [];
  let output = '';
  let ended = false;
  vscode.debug.registerDebugAdapterTrackerFactory('saqut', {
    createDebugAdapterTracker: () => ({
      onDidSendMessage: (message) => {
        if (message.event === 'stopped') stops.push(message.body);
        if (message.event === 'output') output += message.body.output;
        if (message.type === 'response' && !message.success) failures.push(message.message);
      },
    }),
  });
  vscode.debug.onDidTerminateDebugSession(() => { ended = true; });
  vscode.debug.addBreakpoints([new vscode.SourceBreakpoint(
    new vscode.Location(document.uri, new vscode.Position(6, 0)))]);
  await vscode.commands.executeCommand('workbench.action.debug.start'); // F5, no launch.json

  let seen = 0;
  const nextStop = async () => {
    await until('a stop', () => stops.length > seen);
    return stops[seen++];
  };
  const request = (command, args) => vscode.debug.activeDebugSession.customRequest(command, args);
  const look = async (stop) => {
    const stack = await request('stackTrace', { threadId: stop.threadId });
    const scopes = await request('scopes', { frameId: stack.stackFrames[0].id });
    const locals = await request('variables',
      { variablesReference: scopes.scopes[0].variablesReference });
    return {
      where: stack.stackFrames.map((frame) => `${frame.name}:${frame.line}`).join(' '),
      locals: Object.fromEntries(locals.variables.map((v) => [v.name, v.value])),
    };
  };

  let stop = await nextStop();
  assert.strictEqual(stop.reason, 'breakpoint');
  assert.strictEqual((await look(stop)).where, 'main:7');
  // Restart: the editor starts the adapter again, which stops at the same breakpoint
  await vscode.commands.executeCommand('workbench.action.debug.restart');
  stop = await nextStop();
  assert.strictEqual(stop.reason, 'breakpoint');
  assert.strictEqual((await look(stop)).where, 'main:7');
  ended = false;
  await request('stepIn', { threadId: stop.threadId });
  stop = await nextStop();
  let state = await look(stop);
  assert.strictEqual(state.where, 'add:2 main:7');
  assert.strictEqual(state.locals.a, '40');
  await request('next', { threadId: stop.threadId });
  stop = await nextStop();
  assert.strictEqual((await look(stop)).locals.sum, '42');
  await request('stepOut', { threadId: stop.threadId });
  stop = await nextStop();
  assert.strictEqual(stop.reason, 'step');
  await request('continue', { threadId: stop.threadId });
  stop = await nextStop();
  assert.strictEqual(stop.reason, 'exception');
  assert(stop.text.includes('out of bounds'), stop.text);
  state = await look(stop);
  assert.strictEqual(state.where, 'main:9');
  assert.strictEqual(state.locals.total, '42');
  await request('continue', { threadId: stop.threadId });
  await until('the session to end', () => ended);
  assert(output.includes('42'), output);
  // the editor's own view may still ask about a stop this test has already left
  const stale = ['the program is not stopped', 'these variables are no longer available'];
  assert.deepStrictEqual(failures.filter((message) => !stale.includes(message)), []);
  report('ok debugging');
}

// A breakpoint set in the read only standard source the extension serves.
async function standardBreakpoint() {
  vscode.debug.removeBreakpoints(vscode.debug.breakpoints);
  const source = await vscode.workspace.openTextDocument(vscode.Uri.parse('saqut-std:/array.sqt'));
  const head = source.getText().split('\n').findIndex((l) => l.includes(' removeAt<'));
  assert(head > 0, source.getText().slice(0, 200));
  await open('std.sqt', `int main() {
    let items : int[] = [1, 2, 3];
    print(items.removeAt(1));
    return 0;
}
`);
  const stops = [];
  let ended = false;
  vscode.debug.registerDebugAdapterTrackerFactory('saqut', {
    createDebugAdapterTracker: () => ({
      onDidSendMessage: (message) => { if (message.event === 'stopped') stops.push(message.body); },
    }),
  });
  vscode.debug.onDidTerminateDebugSession(() => { ended = true; });
  vscode.debug.addBreakpoints([new vscode.SourceBreakpoint(
    new vscode.Location(source.uri, new vscode.Position(head + 1, 0)))]);
  await vscode.commands.executeCommand('workbench.action.debug.start');
  await until('a stop in std', () => stops.length);
  const session = vscode.debug.activeDebugSession;
  const stack = await session.customRequest('stackTrace', { threadId: stops[0].threadId });
  assert.strictEqual(stack.stackFrames[0].source.path, 'saqut-std:/array.sqt');
  await session.customRequest('continue', { threadId: stops[0].threadId });
  await until('the session to end', () => ended);
  report('ok standard breakpoint');
}

exports.run = async () => {
  try {
    await editing();
    await importPaths();
    await automaticImports();
    await debugging();
    await standardBreakpoint();
    report('all passed');
  } catch (error) {
    report(`FAIL ${error.stack}`);
    throw error;
  }
};
