#!/bin/bash
# `saqut docs`: the command over the embedded pages, the copy script, and saqut-docs-tests.
#   usage: tests/docs.sh <path-to-saqut>
SAQUT=$(realpath "${1:-build/saqut}")
REPO=$(realpath "$(dirname "$0")/..")
export ASAN_OPTIONS=verify_asan_link_order=0
unset NO_COLOR
WORK=$(mktemp -d)
trap 'rm -rf "$WORK"' EXIT
cd "$WORK" || exit 1
failures=0
checks=0
check() { # name, condition result (0 = ok), detail
  checks=$((checks + 1))
  if [ "$2" != 0 ]; then echo "  [FAIL] docs: $1: ${3:0:300}"; failures=$((failures + 1)); fi
}
run() {
  "$SAQUT" "$@" >"$WORK/.out" 2>"$WORK/.err" </dev/null
  code=$?
  out=$(cat "$WORK/.out")
  err=$(cat "$WORK/.err")
}
has() { # name, wanted text of stdout; the call must have succeeded
  [ "$code" = 0 ] && [[ "$out" == *"$2"* ]]
  check "$1" $? "exit $code, out: $out, err: $err"
}
fails() { # name, exit code, text of stderr; nothing on stdout
  [ "$code" = "$2" ] && [[ "$err" == *"$3"* ]] && [ -z "$out" ]
  check "$1" $? "exit $code, err: $err, out: $out"
}

# the list
run docs; has "list" $'Standard Library\n----------------\n'; list=$out
has "list usage" "saqut docs <name>    find a function or member"
pages=$(grep -v '^=' "$REPO/docs/site/index.txt")
for name in $pages; do
  [[ "$list" == *$'\n  '"$name "* ]]; check "the list names $name" $? "$list"
done
for file in "$REPO"/docs/site/*.md; do
  name=$(basename "$file" .md)
  grep -qx "$name" "$REPO/docs/site/index.txt"; check "$name is in the index" $? "not listed"
done
for name in editor-setup roadmap index; do
  [ ! -e "$REPO/docs/site/$name.md" ]; check "$name is left out" $? "copied"
done

# a page
run docs fs; has "page" $'fs\n==\nRead, write and manage'
has "file name of a code block" "  read.sqt:"
has "br" $'`Result<void> mkdir(path : string)`\n    creates one directory'
run docs strings; has "by name" $'String Operations\n==='
run docs "the saqut command"; has "by title" $'The saqut Command\n==='
[[ "$out" == *"Command"*"What it does"* ]] && [[ "$out" == *$'\n  `saqut run app.sqt`'* ]]
check "table" $? "$out"
run docs FS; has "case of a topic" $'fs\n=='

# every page is clean; code is indented by four and keeps what it says
for name in $pages; do
  run docs "$name"
  [ "$code" = 0 ] && [ -n "$out" ]; check "page $name" $? "$code $err"
  # without the code between backticks: `int[](n : int)` is no link. A link around code still shows
  prose=$(grep -v '^    ' "$WORK/.out" | sed 's/`[^`]*`//g')
  [ "$(head -c 3 "$WORK/.out")" != --- ] && ! grep -q -E '\]\(|<br|:::|<details|<summary|^```|^description:' <<<"$prose"
  check "page $name is plain text" $? "$(grep -m3 -E '\]\(|<br|:::|<details|<summary|^```|^description:' <<<"$prose")"
done

# tables fit a terminal unless one word is wider than it
for name in $pages; do
  run docs "$name"
  wide=$(grep -v '^    ' "$WORK/.out" | LC_ALL=C.UTF-8 awk 'length > 80')
  [ -z "$wide" ]; check "page $name fits 80 columns" $? "$wide"
done

# functions and members
run docs readfile; has "member, any case" "Page: fs (fs)"; has "its section" "Reading"
[[ "$out" != *"Asking about a path"* ]]; check "only its section" $? "$out"
run docs fs.readFile; has "qualified member" "Page: fs (fs)"
run docs FS.READFILE; has "qualified, upper case" "Page: fs (fs)"
run docs push; has "a member of a table" "Page: array-members"
run docs isEmpty; has "several places" '`isEmpty` is in 2 places:'
has "several places: first" "saqut docs array-members.isEmpty"
has "several places: second" "saqut docs fs.isEmpty"
run docs array.isEmpty; has "chosen place" "Page: array-members"
[[ "$out" != *"places:"* ]]; check "chosen place is one" $? "$out"

# not found and mistakes
run docs yok; fails "unknown name" 1 "no topic or function named 'yok'"
run docs readfil; fails "near name" 1 "similar names: readFile"
run docs ""; fails "empty name" 1 "no topic or function named ''"
run docs "dosyaİşle"; fails "Turkish letters" 1 "no topic or function named 'dosyaİşle'"
run docs os.readFile; fails "wrong module" 1 "no topic or function named 'os.readFile'"
run docs .; fails "a dot" 1 "no topic or function named '.'"
run docs fs extra; fails "two words" 2 "extra argument 'extra'"
run docs -O0; fails "a flag" 2 "docs takes no flags"
run docs fs --time; fails "a flag after the word" 2 "docs takes no flags"
run docs -o x; fails "-o" 2 "-o belongs to build"
run docs --nothing; fails "unknown flag" 2 "unknown option --nothing"
run docs -- a; fails "program arguments" 2 "are for a program"
run help; has "help names docs" $'\n  docs [topic|name] '

# pipes, colors and a closed stdout
run docs fs; [[ "$out" != *$'\033'* ]]; check "a pipe gets no colors" $? "$out"
"$SAQUT" docs 2>"$WORK/.err" | head -1 >"$WORK/.out"
[ "$(cat "$WORK/.out")" = Introduction ] && [ ! -s "$WORK/.err" ]
check "a pipe that closes early" $? "$(cat "$WORK/.out" "$WORK/.err")"
"$SAQUT" docs fs >&- 2>"$WORK/.err"; code=$?
[ "$code" = 1 ] && grep -q "cannot write to standard output" "$WORK/.err"
check "closed stdout" $? "$code $(cat "$WORK/.err")"
terminal() { script -qec "$1" /dev/null </dev/null; }
if command -v script >/dev/null; then
  [[ "$(terminal "'$SAQUT' docs fs")" == *$'\033[1mfs'* ]]; check "bold in a terminal" $? ""
  [[ "$(terminal "NO_COLOR=1 '$SAQUT' docs fs")" != *$'\033'* ]]; check "NO_COLOR" $? ""
else
  check "script(1) is needed for the terminal tests" 1 "not installed"
fi

# the words of the language lead somewhere
run docs struct; [ "$code" = 0 ] && [[ "$out" == Structs* ]]; check "a word finds the plural page" $? "$code $out"
for word in if for while switch enum interface class struct let const opt null shared copy mutex atomic \
  channel lock spawn yield lambda import export break continue as return catch print; do
  run docs $word; [ "$code" = 0 ]; check "docs $word" $? "$code $out"
done

# every name the standard library exports is found
# `net`, `http` and `setRaw` come after the release that the site describes (docs/CHANGELOG.md); its page removes these
EXPECTED_MISSING="Buffer BufferReader CliResult Connection CookieOptions Csv CsvRow DOUBLE_EPSILON DOUBLE_MAX DateNames DateTime DiskSpace Entry EnvEntry FileChange FileInfo FormPart HttpBody HttpExchange HttpFetch HttpHeader HttpIncoming HttpRequest HttpResponse HttpServer HttpServerOptions INFINITY INT_MAX INT_MIN Ini Json LONG_MAX LONG_MIN Listener Logger MapIterator Match NAN Pair ProcessOptions QueryPair Random Regex SIGCHLD SIGCONT SIGHUP SIGINT SIGPIPE SIGQUIT SIGSTOP SIGTERM SIGUSR1 SIGUSR2 SIGWINCH SetIterator Sha256 Toml Url XmlAttribute XmlNode XmlPart accept acos addChild addDays addMillis addMonths addText addYears allEnv asBool asDate asDouble asInt asLong asString asin atan atan2 attribute base64Decode base64Encode base64UrlDecode base64UrlEncode binarySearch bitsOf buildQuery cbrt child children chunk clamp codePoint compare compileRegex constantTimeEquals cookies copyDirectory cos cosh countOf countOnes cpuModel crc32 createTempDirectory createTempFile dayOfYear daysInMonth debug deserialize differenceDays differenceMillis digest diskSpace distinct englishDateNames equals equalsIgnoreCase executablePath exp expm1 fileInfo fileResponse findAll findLast findProgram flatMap fnv1a formPairs format formatDuration fract fromBits fromCodePoint fromMillis gcd getBool getDate getDouble getInt getLong getString glob group groupId hardLink headerValue help hexDecode hexEncode hmacSha256 hmacSha512 homeDirectory htmlEscape htmlUnescape httpFetch httpGet httpListen httpOpen hypot info isArray isBool isDate isDigit isDouble isEnabled isErrorTTY isExecutable isFinite isInfinite isInt isLeapYear isLetter isNaN isNull isNumber isObject isRunning isSpace isString isTable items kernelVersion keys lastIndexOf lcm leadingZeros lerp lines linkInfo loadAverage loadEnvFile localAddress localOffset log log10 log1p log2 logToFile lookup mapOf matchPath matches maxBy md5 mimeType minBy mkdirAll mod newBuffer newBufferReader newCli newCsv newDate newDateTime newIni newJsonArray newJsonObject newLogger newSha256 newTomlArray newTomlTable newXmlNode now openAppend openRead openUpdate openWrite option optionalArgument osVersion padEnd padStart parentPid parseCsv parseCsvRecords parseDateTime parseEnvFile parseHttpDate parseIni parseIsoDate parseJson parseMultipart parseQuery parseToml parseUrl parseXml partition pick pickWith position pushNull queryPairs randomBool randomBytes randomDouble randomInt randomLong range readByte readDouble readInt readLink readLong readShort readString realPath relative remaining removeEnv removePrefix removeSection removeSuffix repeat replaceFirst reply replyFile resolveUrl rest restArguments rotateLeft rotateRight rows sections secureBytes secureInt seek sendSignal serialize setAttribute setCookie setEnv setModifiedTime setNull setOf setPermissions setRaw setTimeout sha1 sha256 sha512 shuffle shuffleWith sin sinh skip startOfDay stem sum swap symlink sync tan tanh tcpConnect tcpListen tempDirectory textResponse toBytes toDegrees toHttpDate toIsoString toLocal toLower toMillis toPrettyString toRadians toUpper toUtc trailingZeros trimEnd trimStart trunc truncate tryLock unlock update upgrade uptime urlDecode urlEncode userId utcNow uuid wantsHelp warn watch weekday with withExtension withLocalOffset words writeByte writeDouble writeFileAtomic writeInt writeLong writeShort writeString zip zoneOffset"
missing=
names=$(LC_ALL=C sed -nE 's/^export +(struct|class|const) +([A-Za-z0-9_]+).*/\2/p; /^export +(struct|class|const) /d; s/^export [^(]*[ ]([A-Za-z0-9_]+)(<[^(]*>)?\(.*/\1/p' \
  "$REPO"/std/*.sqt | grep -v '^__' | sort -u)
[ "$(wc -w <<<"$names")" -gt 80 ]; check "std names were read" $? "$names"
for name in $names; do
  "$SAQUT" docs "$name" >/dev/null 2>&1 || missing="$missing $name"
done
missing=$(echo $missing | tr ' ' '\n' | LC_ALL=C sort | tr '\n' ' ')
[ "${missing% }" = "$EXPECTED_MISSING" ]; check "std names not in the pages" $? "$missing"

# the copy script, on a made-up site and a copy of the script
mkdir -p repo/scripts site/src/content/docs
cp "$REPO/scripts/update-docs.sh" repo/scripts/
printf "sidebar: [\n{\n\tlabel: 'One',\n\titems: [\n\t\tpage('a', 'A', 'A'),\n\t\tpage('roadmap', 'R', 'R'),\n\t\tpage('b', 'B', 'B'),\n\t],\n},\n],\n" >site/astro.config.mjs
for name in a b roadmap; do echo "$name" >site/src/content/docs/$name.md; done
copy() { repo/scripts/update-docs.sh "$@" site >.out 2>&1; code=$?; out=$(cat .out); }
copy; [ "$code" = 0 ] && [ "$(cat repo/docs/site/index.txt)" = $'= One\na\nb' ] && [ -f repo/docs/site/README ] && [ ! -e repo/docs/site/roadmap.md ]
check "copy" $? "$code $out"
copy --check; [ "$code" = 0 ] && [ -z "$out" ]; check "--check of a fresh copy" $? "$code $out"
echo changed >>site/src/content/docs/a.md
copy --check; [ "$code" = 1 ] && [[ "$out" == *a.md* ]] && [[ "$out" != *b.md* ]]; check "--check sees a change" $? "$code $out"
[ "$(cat repo/docs/site/a.md)" = a ]; check "--check changes nothing" $? "written"
: >repo/docs/site/old.md
copy --check; [[ "$out" == *old.md* ]]; check "--check sees a page that is gone" $? "$out"
copy; [ ! -e repo/docs/site/old.md ] && grep -q changed repo/docs/site/a.md; check "copy updates and removes" $? "$out"
echo c >site/src/content/docs/c.md
copy; [ "$code" = 2 ] && [[ "$out" == *"c.md is not in the sidebar"* ]]; check "a page outside the sidebar" $? "$code $out"
[[ "$out" != *"$WORK"* ]]; check "no local path in messages" $? "$out"
rm site/src/content/docs/c.md
git -C site init -q && git -C site add . && git -C site -c user.name=t -c user.email=t@t commit -qm x
echo unfinished >>site/src/content/docs/b.md
copy; [ "$code" = 0 ] && [ -z "$out" ]; check "what the site has not committed stays out" $? "$code $out"
grep -rq -e "$HOME" "$REPO/docs/site"; [ $? = 1 ]; check "no local path in the copy" $? "found"

# the parts over made-up pages
"$(dirname "$SAQUT")/saqut-docs-tests"; check "saqut-docs-tests" $? "see above"

echo "docs tests: $checks checks, $failures failed"
[ "$failures" = 0 ]
