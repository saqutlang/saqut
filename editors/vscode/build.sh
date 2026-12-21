#!/usr/bin/env bash
# Builds the .vsix, installs it into `code`, verifies. Usage: ./build.sh [--test]
set -euo pipefail
cd "$(dirname "$0")"
if [ "${1:-}" = "--test" ]; then
  (cd test && { [ -d node_modules ] || npm install --no-audit --no-fund; } && node tokenize.js)
fi
rm -f ./*.vsix
if ! npx --yes @vscode/vsce package --allow-missing-repository --skip-license 2>/dev/null; then
  echo "vsce unavailable, zipping by hand"
  tmp=$(mktemp -d); mkdir -p "$tmp/extension"
  cp -r package.json language-configuration.json syntaxes "$tmp/extension/"
  v=$(node -p "require('./package.json').version")
  cat > "$tmp/[Content_Types].xml" <<X
<?xml version="1.0" encoding="utf-8"?><Types xmlns="http://schemas.openxmlformats.org/package/2006/Content-Types"><Default Extension=".json" ContentType="application/json"/><Default Extension=".vsixmanifest" ContentType="text/xml"/></Types>
X
  cat > "$tmp/extension.vsixmanifest" <<X
<?xml version="1.0" encoding="utf-8"?>
<PackageManifest Version="2.0.0" xmlns="http://schemas.microsoft.com/developer/vsx-schema/2011"><Metadata><Identity Language="en-US" Id="saqut-lang" Version="$v" Publisher="saqut"/><DisplayName>saQut</DisplayName><Description xml:space="preserve">saQut v2 syntax highlighting</Description></Metadata><Installation><InstallationTarget Id="Microsoft.VisualStudio.Code"/></Installation><Dependencies/><Assets><Asset Type="Microsoft.VisualStudio.Code.Manifest" Path="extension/package.json" Addressable="true"/></Assets></PackageManifest>
X
  (cd "$tmp" && zip -qr "$OLDPWD/saqut-lang-$v.vsix" '[Content_Types].xml' extension.vsixmanifest extension)
  rm -rf "$tmp"
fi
vsix=$(ls -t ./*.vsix | head -1)
code --install-extension "$vsix" --force
code --list-extensions | grep -i saqut
