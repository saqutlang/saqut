#!/usr/bin/env bash
# Builds saqut-lang-<version>.vsix (with its dependencies inside) from the locked versions.
# Usage: ./build.sh [--test] [--install]
set -euo pipefail
cd "$(dirname "$0")"
test=0 install=0
for argument in "$@"; do
  case "$argument" in
    --test) test=1 ;;
    --install) install=1 ;;
    *) echo "usage: $0 [--test] [--install]" >&2; exit 2 ;;
  esac
done
if [ "$test" = 1 ]; then
  (cd test && { [ -d node_modules ] || npm install --no-audit --no-fund; } && node tokenize.js)
  node test/extension.js
  node test/lab.js
fi
npm ci --no-audit --no-fund
# inside the installed VS Code, headless; needs the dependencies above
if [ "$test" = 1 ]; then node test/vscode.js && REPOSITORY_SETTINGS=0 node test/vscode.js; fi
rm -f ./*.vsix
npm run --silent package
vsix=$(ls ./*.vsix)
echo "built: $PWD/${vsix#./}"
if [ "$install" = 1 ]; then
  code --install-extension "$vsix" --force
else
  echo "install with: code --install-extension '$PWD/${vsix#./}' --force"
fi
