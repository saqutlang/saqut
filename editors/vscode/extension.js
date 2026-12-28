// The saQut extension: starts `saqut lsp`, serves the embedded standard sources, runs and measures files and
// hands debugging to `saqut dap`.
'use strict';
const path = require('path');
const vscode = require('vscode');
const { CloseAction, LanguageClient } = require('vscode-languageclient/node');
const { findExecutable } = require('./executable');
const lab = require('./lab/panel');

let client = null;
let output = null;
// Starts and stops run one after another.
let queue = Promise.resolve();

function executableOrExplain() {
  const setting = vscode.workspace.getConfiguration('saqut').get('path', 'saqut');
  const folders = (vscode.workspace.workspaceFolders || []).map((folder) => folder.uri.fsPath);
  const found = findExecutable(setting, process.env.PATH, folders);
  if (!found) {
    const open = 'Open Settings';
    vscode.window.showErrorMessage(
      `saQut: cannot find the executable "${setting}". Build it (./build.sh in the saQut folder), or set ` +
      '"saqut.path" to its path.', open).then((choice) => {
      if (choice === open) vscode.commands.executeCommand('workbench.action.openSettings', 'saqut.path');
    });
  }
  return found;
}

// What the library does after the server ends, said in words.
function explainClosed(result) {
  if (result.action !== CloseAction.Restart) return result;
  return {
    ...result,
    message: 'the saQut language server stopped unexpectedly and is being restarted; the lines above say where',
  };
}

// The `saqut.inlayHints.*` settings; kind 1 is a type, 2 a parameter name.
async function filteredInlayHints(document, range, token, next) {
  const settings = vscode.workspace.getConfiguration('saqut.inlayHints', document.uri);
  const hints = await next(document, range, token);
  return hints && hints.filter((hint) => settings.get(
    hint.kind === vscode.InlayHintKind.Type ? 'types' : 'parameterNames', true));
}

async function startClient() {
  const command = executableOrExplain();
  if (!command) return;
  const watcher = vscode.workspace.createFileSystemWatcher('**/*.sqt');
  const next = new LanguageClient('saqut', 'saQut Language Server',
    { command, args: ['lsp'] },
    {
      documentSelector: [
        { scheme: 'file', language: 'saqut' },
        { scheme: 'untitled', language: 'saqut' },
        { scheme: 'saqut-std', language: 'saqut' },
      ],
      synchronize: { fileEvents: watcher },
      outputChannel: output,
      middleware: { provideInlayHints: filteredInlayHints },
      errorHandler: {
        error: (...failure) => standardHandling.error(...failure),
        closed: async () => explainClosed(await standardHandling.closed()),
      },
    });
  const standardHandling = next.createDefaultErrorHandler();
  // vscode-languageclient 9 passes a flag as the data of its "connection closed" line, which
  // then stands alone in the output as "true"
  const info = next.info.bind(next);
  next.info = (message, data, notify) => info(message, typeof data === 'boolean' ? undefined : data, notify);
  try {
    await next.start();
    client = next;
    client.watcher = watcher;
  } catch (error) {
    watcher.dispose();
    vscode.window.showErrorMessage(`saQut: "${command} lsp" did not start: ${error.message}`);
  }
}

async function stopClient() {
  if (!client) return;
  const old = client;
  client = null;
  old.watcher.dispose();
  try {
    await old.stop();
  } catch (error) {
    output.appendLine(`stopping the server failed: ${error.message}`);
  }
}

function restart() {
  queue = queue.then(stopClient).then(startClient);
  return queue;
}

const standardSources = {
  async provideTextDocumentContent(uri) {
    await queue;
    if (!client) return '// saQut: the language server is not running\n';
    const result = await client.sendRequest('saqut/standardSource', { uri: uri.toString() });
    return result ? result.text : `// saQut: there is no standard module ${uri.path}\n`;
  },
};

async function runFile(uri) {
  const editor = vscode.window.activeTextEditor;
  const document = uri
    ? await vscode.workspace.openTextDocument(uri)
    : editor && editor.document;
  if (!document || document.languageId !== 'saqut' || document.uri.scheme !== 'file') {
    vscode.window.showErrorMessage('saQut: open a saved .sqt file to run it.');
    return;
  }
  const command = executableOrExplain();
  if (!command || (document.isDirty && !(await document.save()))) return;
  const file = document.uri.fsPath;
  // a task with a process: the output stays in a terminal and no shell quoting is involved
  const task = new vscode.Task({ type: 'process', file }, vscode.TaskScope.Workspace,
    `Run ${path.basename(file)}`, 'saQut',
    new vscode.ProcessExecution(command, [file], { cwd: path.dirname(file) }));
  task.presentationOptions = { reveal: vscode.TaskRevealKind.Always, clear: true, focus: true };
  await vscode.tasks.executeTask(task);
}

const debugConfigurations = {
  resolveDebugConfiguration(folder, configuration) {
    // F5 without launch.json: run the open file
    if (!configuration.type && !configuration.request && !configuration.name) {
      const editor = vscode.window.activeTextEditor;
      if (!editor || editor.document.languageId !== 'saqut') return configuration;
      configuration.type = 'saqut';
      configuration.request = 'launch';
      configuration.name = 'saQut: run file';
      configuration.program = '${file}';
    }
    if (!configuration.program) configuration.program = '${file}';
    if (!configuration.cwd) configuration.cwd = '${fileDirname}';
    return configuration;
  },
};

const debugAdapters = {
  createDebugAdapterDescriptor() {
    const command = executableOrExplain();
    return command ? new vscode.DebugAdapterExecutable(command, ['dap']) : undefined;
  },
};

function activate(context) {
  output = vscode.window.createOutputChannel('saQut');
  context.subscriptions.push(
    output,
    vscode.workspace.registerTextDocumentContentProvider('saqut-std', standardSources),
    vscode.commands.registerCommand('saqut.runFile', runFile),
    vscode.commands.registerCommand('saqut.restartServer', restart),
    vscode.debug.registerDebugConfigurationProvider('saqut', debugConfigurations),
    vscode.debug.registerDebugAdapterDescriptorFactory('saqut', debugAdapters),
    vscode.workspace.onDidChangeConfiguration((event) => {
      if (event.affectsConfiguration('saqut.path')) restart();
    }));
  lab.register(context, executableOrExplain);
  return restart();
}

function deactivate() {
  lab.deactivate();
  queue = queue.then(stopClient);
  return queue;
}

module.exports = { activate, deactivate };
