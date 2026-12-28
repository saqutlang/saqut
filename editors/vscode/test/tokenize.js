// Tokenizes pseudo/ and std/ files with the grammar and checks selected scopes.
const fs = require('fs'), path = require('path');
const vsctm = require('vscode-textmate'), onig = require('vscode-oniguruma');
const root = path.resolve(__dirname, '../../..');
const gpath = path.resolve(__dirname, '../syntaxes/saqut.tmLanguage.json');
(async () => {
  const wasm = fs.readFileSync(require.resolve('vscode-oniguruma/release/onig.wasm')).buffer;
  await onig.loadWASM(wasm);
  const reg = new vsctm.Registry({
    onigLib: Promise.resolve({ createOnigScanner: s => new onig.OnigScanner(s), createOnigString: s => new onig.OnigString(s) }),
    loadGrammar: async n => n === 'source.saqut' ? vsctm.parseRawGrammar(fs.readFileSync(gpath, 'utf8'), gpath) : null,
  });
  const g = await reg.loadGrammar('source.saqut');
  const scopesOf = (line, word, nth = 0) => {
    const r = g.tokenizeLine(line, vsctm.INITIAL); let k = 0;
    for (const t of r.tokens) if (line.slice(t.startIndex, t.endIndex) === word && k++ === nth) return t.scopes.join(' ');
    return '';
  };
  let fail = 0;
  const expect = (line, word, scope) => {
    const s = scopesOf(line, word);
    const ok = s.split(' ').some(x => x.startsWith(scope));
    console.log((ok ? 'OK   ' : 'FAIL ') + JSON.stringify(word) + ' -> ' + scope + (ok ? '' : '   got: ' + s));
    if (!ok) fail++;
  };
  expect('    private int x;', 'private', 'storage.modifier');
  expect('    while (i < 3) {', 'while', 'keyword.control');
  expect('    let a : int = 5;', 'int', 'storage.type');
  expect('    let g : Greeter = new Greeter("Ada");', 'Greeter', 'entity.name.type');
  expect('    let g : Greeter = new Greeter("Ada");', 'Ada', 'string.quoted');
  expect('    let n : int = 42;', '42', 'constant.numeric');
  expect('    let n : int = 0xFF;', '0xFF', 'constant.numeric');
  expect('    let d : double = 1.5e-3;', '1.5e-3', 'constant.numeric');
  expect('    let b : bool = true;', 'true', 'constant.language');
  expect('    let o : opt<int> = null;', 'null', 'constant.language');
  expect('// OUTPUT: hello', 'OUTPUT:', 'keyword.other.directive');
  expect('// ERROR: 3:5 bad', 'ERROR:', 'keyword.other.directive');
  expect('    defer close();', 'defer', 'keyword.control');
  expect('// plain comment', ' plain comment', 'comment');
  expect('int a /* 54 BMP */ = 5;', ' 54 BMP ', 'comment.block');
  expect('int a /* 54 BMP */ = 5;', '5', 'constant.numeric');
  let state = vsctm.INITIAL; // a comment over several lines, then code again
  const scopes = ['/*', '    54 BMP let', '*/', 'let'].map(line => {
    const r = g.tokenizeLine(line, state);
    state = r.ruleStack;
    return r.tokens.map(t => t.scopes.join(' ')).join(' ');
  });
  const lasting = scopes[1].includes('comment.block') && !scopes[1].includes('constant.numeric') &&
                  !scopes[3].includes('comment');
  console.log((lasting ? 'OK   ' : 'FAIL ') + 'a block comment over several lines');
  if (!lasting) fail++;
  expect('    x = y as<wrap> byte;', 'wrap', 'constant.other.conversion-mode');
  expect('    print("a\\n");', 'print', 'entity.name.function');
  expect('    __panic(1);', '__panic', 'support.function.hidden');
  expect('    send(copy m);', 'copy', 'keyword.other.ownership');
  expect('class W extends Actor {', 'Actor', 'support.type.builtin');
  expect('    let s : string = "a\\tb";', '\\t', 'constant.character.escape');

  expect('    let jobs : channel<int> = channel<int>(8);', 'channel', 'support.type.builtin');
  expect('    handle Database;', 'handle', 'keyword.other.declaration');
  expect('    borrowed Database current() frees release;', 'borrowed', 'storage.modifier');
  expect('    borrowed Database current() frees release;', 'frees', 'storage.modifier');
  expect('    void close(closes database : Database, out rows : int);', 'closes', 'storage.modifier');
  expect('    void close(closes database : Database, out rows : int);', 'out', 'storage.modifier');
  expect('extern optional "libz.so.1" as zlib {', 'optional', 'storage.modifier');

  for (const w of ['is', 'match', 'try', 'await', 'constructor'])
    expect(`    ${w} x;`, w, 'keyword.other.reserved');
  expect('    x.match(1);', 'match', 'entity.name.function');
  const dotted = scopesOf('    let v : int = node.is;', 'is');
  console.log((dotted.includes('keyword') ? 'FAIL' : 'OK  ') + ' "is" after a dot is not a keyword');
  if (dotted.includes('keyword')) fail++;

  // whole-tree tokenization
  const files = [];
  const walk = d => { for (const e of fs.readdirSync(d, { withFileTypes: true })) {
    const p = path.join(d, e.name); if (e.isDirectory()) walk(p); else if (p.endsWith('.sqt')) files.push(p); } };
  for (const d of ['pseudo', 'std', 'tests/sqt']) if (fs.existsSync(path.join(root, d))) walk(path.join(root, d));
  let lines = 0, unknown = 0, errs = 0;
  const unk = {};
  for (const f of files) {
    let st = vsctm.INITIAL;
    for (const line of fs.readFileSync(f, 'utf8').split('\n')) {
      lines++;
      try {
        const r = g.tokenizeLine(line, st); st = r.ruleStack;
        for (const t of r.tokens) {
          const text = line.slice(t.startIndex, t.endIndex), sc = t.scopes;
          if (sc.length === 1) for (const w of text.match(/[A-Za-z_][A-Za-z0-9_]*/g) || []) { // unscoped = variable/field/param
            unknown++; unk[w] = (unk[w] || 0) + 1;
          }
        }
      } catch (e) { errs++; console.log('ERR', f, e.message); }
    }
  }
  const top = Object.entries(unk).sort((a, b) => b[1] - a[1]).slice(0, 8).map(x => x.join(':')).join(' ');
  console.log(`files=${files.length} lines=${lines} tokenizer_errors=${errs} unscoped_identifiers=${unknown} (variables/fields; top ${top})`);
  process.exit(fail || errs ? 1 : 0);
})();
