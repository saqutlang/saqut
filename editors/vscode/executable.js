// Finds the saqut executable named by the `saqut.path` setting.
'use strict';
const fs = require('fs');
const os = require('os');
const path = require('path');

function isExecutable(file) {
  try {
    fs.accessSync(file, fs.constants.X_OK);
    return fs.statSync(file).isFile();
  } catch {
    return false;
  }
}

// The absolute path for `setting` (a path, `~/...`, or a name looked up in `searchPath`); null
// when there is no such executable. A relative path (`./build/saqut`) is looked up in `folders`,
// the opened folders.
function findExecutable(setting, searchPath = process.env.PATH || '', folders = []) {
  let name = (setting || '').trim() || 'saqut';
  if (name === '~' || name.startsWith('~/')) name = path.join(os.homedir(), name.slice(1));
  if (name.includes('/') || name.includes(path.sep)) {
    if (path.isAbsolute(name)) return isExecutable(name) ? name : null;
    return folders.map((folder) => path.join(folder, name)).find(isExecutable) || null;
  }
  for (const directory of searchPath.split(path.delimiter)) {
    if (!directory) continue;
    const candidate = path.join(directory, name);
    if (isExecutable(candidate)) return candidate;
  }
  return null;
}

module.exports = { findExecutable };
