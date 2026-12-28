// "Measure in Laboratory": runs `saqut lab <file> --live <json>` as a task (its output and input
// are the terminal's), follows the JSON and shows it in a panel beside the editor.
'use strict';
const crypto = require('crypto');
const { execFile } = require('child_process');
const fs = require('fs');
const os = require('os');
const path = require('path');
const vscode = require('vscode');
const data = require('./data');

const POLL_MS = 100;
// after SIGTERM the program writes its report; one that goes on is killed
const PATIENCE_MS = 3000;

let session = null;
let sessions = 0;
// Labels above the functions: fsPath -> [{line, calls, totalMs}]
const labels = new Map();
const labelsChanged = new vscode.EventEmitter();
// Text reports shown read-only: nothing asks to save them. uri -> text
const reports = new Map();

function tooOld(command, directory) {
  return new Promise((resolve) => {
    execFile(command, ['lab', path.join(directory, 'none.sqt'), '--live', path.join(directory, 'probe')],
      { timeout: 10000 }, (error, stdout, stderr) => {
        resolve(/unknown (option|command)/.test(stderr));
      });
  });
}

async function resolvePlace(where, folder, ask) {
  if (where.module) return vscode.Uri.parse(`saqut-std:/${where.module}.sqt`);
  const beside = path.resolve(folder, where.file);
  if (fs.existsSync(beside)) return vscode.Uri.file(beside);
  // the report names a file without its folder
  if (/[*?[\]{}]/.test(where.file)) return null;
  const found = await vscode.workspace.findFiles(`**/${path.basename(where.file)}`, null, 20);
  if (found.length <= 1 || !ask) return found[0] || null;
  const choice = await vscode.window.showQuickPick(
    found.map((uri) => ({ label: vscode.workspace.asRelativePath(uri), uri })),
    { placeHolder: `Which ${where.file}?` });
  return choice ? choice.uri : null;
}

class Session {
  constructor(context, command, file, column, directory) {
    this.context = context;
    this.command = command;
    this.file = file;
    this.column = column;
    this.directory = directory;
    this.id = `${process.pid}-${sessions += 1}`;
    this.live = path.join(directory, 'live.json');
    this.report = path.join(directory, 'report.txt');
    this.history = new data.History();
    this.state = 'starting';
    this.exitCode = undefined;
    this.pid = undefined;
    this.execution = undefined;
    this.stopping = false;
    this.ended = false;
    this.disposed = false;
    this.seen = '';
    this.listeners = [];
    this.timers = [];
    this.panel = this.createPanel();
  }

  createPanel() {
    const root = vscode.Uri.joinPath(this.context.extensionUri, 'lab');
    const panel = vscode.window.createWebviewPanel('saqutLab', `Lab: ${path.basename(this.file)}`,
      { viewColumn: vscode.ViewColumn.Beside, preserveFocus: true },
      { enableScripts: true, localResourceRoots: [root] });
    const nonce = crypto.randomBytes(16).toString('hex');
    const source = (name) => panel.webview.asWebviewUri(vscode.Uri.joinPath(root, name));
    panel.webview.html = `<!DOCTYPE html>
<html lang="en"><head><meta charset="UTF-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src ${panel.webview.cspSource}; script-src 'nonce-${nonce}';">
<meta name="viewport" content="width=device-width, initial-scale=1">
<link rel="stylesheet" href="${source('view.css')}"><title>saQut laboratory</title></head>
<body><main id="app"></main><div id="tip" role="tooltip" hidden></div>
<script nonce="${nonce}" src="${source('view.js')}"></script></body></html>`;
    panel.webview.onDidReceiveMessage((message) => this.receive(message));
    panel.onDidDispose(() => this.dispose());
    return panel;
  }

  async start() {
    const task = new vscode.Task({ type: 'saqutLab', file: this.file, session: this.id },
      vscode.TaskScope.Workspace, `Measure ${path.basename(this.file)}`, 'saQut',
      new vscode.ProcessExecution(this.command,
        ['lab', this.file, '--live', this.live, '-o', this.report],
        { cwd: path.dirname(this.file) }));
    task.presentationOptions = { reveal: vscode.TaskRevealKind.Always, clear: true, focus: true };
    const mine = (execution) => execution.task.definition.session === this.id;
    this.listeners.push(
      vscode.tasks.onDidStartTaskProcess((event) => {
        if (!mine(event.execution)) return;
        this.pid = event.processId;
        if (this.stopping) this.kill();
      }),
      vscode.tasks.onDidEndTaskProcess((event) => {
        if (mine(event.execution)) this.finish(event.exitCode);
      }),
      // without a process end: the terminal was closed, or the task never started
      vscode.tasks.onDidEndTask((event) => {
        if (mine(event.execution)) this.timers.push(setTimeout(() => this.finish(undefined), 500));
      }));
    this.timers.push(setInterval(() => this.read(), POLL_MS));
    try {
      this.execution = await vscode.tasks.executeTask(task);
    } catch (error) {
      vscode.window.showErrorMessage(`saQut: the measurement did not start: ${error.message}`);
      this.finish(undefined);
    }
  }

  read() {
    let text;
    try {
      const stat = fs.statSync(this.live);
      const stamp = `${stat.mtimeMs}/${stat.size}/${stat.ino}`;
      if (stamp === this.seen) return;
      text = fs.readFileSync(this.live, 'utf8');
      this.seen = stamp;
    } catch {
      return;
    }
    const snapshot = data.parseSnapshot(text);
    if (!snapshot || !this.history.add(snapshot)) return;
    if (this.state === 'starting') this.state = 'running';
    this.post();
  }

  status() {
    const code = this.exitCode;
    const complete = this.history.latest && this.history.latest.ended;
    if (!this.ended) {
      if (this.stopping) return { kind: 'running', text: 'Stopping…' };
      return this.state === 'starting'
        ? { kind: 'running', text: 'Building…' } : { kind: 'running', text: 'Measuring…' };
    }
    if (!this.history.latest) {
      return { kind: 'error', text: this.stopping ? 'Stopped before the program started'
        : 'The program did not start; see the terminal' };
    }
    const partly = complete ? '' : ' · the last picture before the end is shown';
    if (this.stopping) return { kind: 'stopped', text: `Stopped${partly}` };
    if (code === 101) return { kind: 'error', text: `The program panicked; see the terminal${partly}` };
    if (code === undefined) return { kind: 'stopped', text: `Ended from outside${partly}` };
    if (code !== 0) return { kind: 'finished', text: `Finished with exit code ${code}${partly}` };
    return { kind: 'finished', text: `Finished${partly}` };
  }

  post() {
    if (this.disposed) return;
    this.panel.webview.postMessage({ type: 'state', file: path.basename(this.file),
      status: this.status(), running: !this.ended,
      hasReport: this.ended && fs.existsSync(this.report), model: data.viewModel(this.history) });
  }

  async finish(exitCode) {
    if (this.ended) return;
    this.ended = true;
    this.exitCode = exitCode;
    this.clearTimers();
    this.read();
    this.post();
    if (!this.disposed) await this.label();
  }

  async label() {
    if (!this.history.latest) return;
    const folder = path.dirname(this.file);
    for (const row of data.functionTotals(data.buildTree(this.history.latest.tree))) {
      const uri = await resolvePlace({ file: row.file }, folder, false);
      if (!uri || session !== this) continue;
      if (!labels.has(uri.fsPath)) labels.set(uri.fsPath, []);
      labels.get(uri.fsPath).push(row);
    }
    labelsChanged.fire();
  }

  async open(place) {
    const where = data.parsePlace(place);
    if (!where) return;
    try {
      const uri = await resolvePlace(where, path.dirname(this.file), true);
      if (!uri) {
        vscode.window.showWarningMessage(`saQut: cannot find ${where.file} in the opened folder.`);
        return;
      }
      let document = await vscode.workspace.openTextDocument(uri);
      if (document.languageId !== 'saqut') {
        document = await vscode.languages.setTextDocumentLanguage(document, 'saqut');
      }
      const line = Math.max(0, Math.min(where.line - 1, document.lineCount - 1));
      const range = document.lineAt(line).range;
      const editor = await vscode.window.showTextDocument(document,
        { viewColumn: this.column, preserveFocus: true, preview: true,
          selection: new vscode.Range(range.start, range.start) });
      editor.revealRange(range, vscode.TextEditorRevealType.InCenterIfOutsideViewport);
    } catch (error) {
      vscode.window.showWarningMessage(`saQut: cannot open ${place}: ${error.message}`);
    }
  }

  async receive(message) {
    if (!message) return;
    if (message.type === 'ready') this.post();
    else if (message.type === 'stop') this.stop();
    else if (message.type === 'open') await this.open(message.place);
    else if (message.type === 'again') await vscode.commands.executeCommand('saqut.measure',
      vscode.Uri.file(this.file), this.column);
    else if (message.type === 'report' && fs.existsSync(this.report)) {
      const uri = vscode.Uri.from({ scheme: 'saqut-lab', query: this.id,
        path: `/${path.basename(this.file)} report.txt` });
      reports.set(uri.toString(), fs.readFileSync(this.report, 'utf8'));
      await vscode.window.showTextDocument(await vscode.workspace.openTextDocument(uri),
        { viewColumn: this.column });
    }
  }

  // only the process this session started
  kill() {
    if (this.pid === undefined || this.ended) return;
    try {
      process.kill(this.pid, 'SIGTERM');
    } catch {
      return;
    }
    const pid = this.pid;
    setTimeout(() => {
      if (this.ended) return;
      try {
        process.kill(pid, 'SIGKILL');
      } catch { /* gone */ }
    }, PATIENCE_MS);
  }

  stop() {
    if (this.ended || this.stopping) return;
    this.stopping = true;
    this.post();
    this.kill();
  }

  clearTimers() {
    for (const timer of this.timers) clearInterval(timer);
    this.timers = [];
  }

  cleanUp() {
    for (const listener of this.listeners) listener.dispose();
    this.listeners = [];
    fs.rmSync(this.directory, { recursive: true, force: true });
  }

  // the panel is gone: the process goes too, then the temporary files
  dispose() {
    if (this.disposed) return;
    this.disposed = true;
    this.stop();
    if (session === this) session = null;
    const wait = () => {
      if (this.ended) this.cleanUp();
      else setTimeout(wait, POLL_MS);
    };
    wait();
  }

  async close() {
    this.stop();
    const limit = Date.now() + PATIENCE_MS + 1000;
    while (!this.ended && Date.now() < limit) {
      await new Promise((resolve) => setTimeout(resolve, 50));
    }
    this.panel.dispose();
  }
}

// `executableOrExplain` is the extension's: the `saqut.path` setting.
async function measure(context, executableOrExplain, uri, column) {
  const editor = vscode.window.activeTextEditor;
  const document = uri
    ? await vscode.workspace.openTextDocument(uri)
    : editor && editor.document;
  if (!document || document.languageId !== 'saqut' || document.uri.scheme !== 'file') {
    vscode.window.showErrorMessage('saQut: open a saved .sqt file to measure it.');
    return;
  }
  const command = executableOrExplain();
  if (!command || (document.isDirty && !(await document.save()))) return;
  const shown = vscode.window.visibleTextEditors.find((e) => e.document === document);
  const sourceColumn = column || (shown && shown.viewColumn) || vscode.ViewColumn.One;
  const directory = fs.mkdtempSync(path.join(os.tmpdir(), 'saqut-lab-view-'));
  if (await tooOld(command, directory)) {
    fs.rmSync(directory, { recursive: true, force: true });
    vscode.window.showErrorMessage('saQut: this saqut is too old to measure (it has no ' +
      `\`lab --live\`). Build a newer one or change "saqut.path" (now "${command}").`);
    return;
  }
  if (session) await session.close();
  labels.clear();
  labelsChanged.fire();
  session = new Session(context, command, document.uri.fsPath, sourceColumn, directory);
  await session.start();
  return session;
}

const lensProvider = {
  onDidChangeCodeLenses: labelsChanged.event,
  provideCodeLenses(document) {
    return (labels.get(document.uri.fsPath) || [])
      .filter((row) => row.line >= 1 && row.line <= document.lineCount)
      .map((row) => new vscode.CodeLens(document.lineAt(row.line - 1).range,
        { title: data.lensTitle(row), command: '' }));
  },
};

function register(context, executableOrExplain) {
  context.subscriptions.push(
    vscode.commands.registerCommand('saqut.measure',
      (uri, column) => measure(context, executableOrExplain, uri, column)),
    vscode.commands.registerCommand('saqut.clearMeasurement', () => {
      labels.clear();
      labelsChanged.fire();
    }),
    vscode.workspace.registerTextDocumentContentProvider('saqut-lab',
      { provideTextDocumentContent: (uri) => reports.get(uri.toString()) || '' }),
    vscode.languages.registerCodeLensProvider({ scheme: 'file', language: 'saqut' }, lensProvider),
    // the numbers belong to the text that was measured
    vscode.workspace.onDidChangeTextDocument((event) => {
      if (event.contentChanges.length && labels.delete(event.document.uri.fsPath)) {
        labelsChanged.fire();
      }
    }),
    { dispose: () => session && session.dispose() });
}

// The window is closing: there is no time to wait for the process to write its report.
function deactivate() {
  if (!session) return;
  session.stop();
  fs.rmSync(session.directory, { recursive: true, force: true });
}

module.exports = { register, deactivate };
