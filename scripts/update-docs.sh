#!/bin/bash
# Copies the English pages of the documentation site into docs/site/, which the build embeds in the
# binary (`saqut docs`). The sections and their order come from the sidebar of astro.config.mjs.
# usage: scripts/update-docs.sh [--check] [--force] [path of the site repository, default ../saqut-docs]
#   --check: change nothing; list the files that differ from the site and exit 1
#   --force: copy also when a page gets much shorter or loses a `## ` section (an old copy of the
#            site does that); without it nothing is written then and the pages are listed
set -eu
export LC_ALL=C

# pages of no use in a terminal (index.mdx is not a .md page and is never taken)
EXCLUDED="404 index editor-setup roadmap benchmarks benchmarks/programs"

root=$(cd "$(dirname "$0")/.." && pwd)
target="$root/docs/site"
check=
force=
site=
for argument in "$@"; do
    case $argument in
        --check) check=yes ;;
        --force) force=yes ;;
        -*) echo "update-docs: unknown option $argument" >&2; exit 2 ;;
        *) [ -z "$site" ] || { echo "update-docs: one site path only" >&2; exit 2; }; site=$argument ;;
    esac
done
site=${site:-$root/../saqut-docs}
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
# of a git repository only what is committed: a half-written page of the site stays out
if [ -e "$site/.git" ]; then
    mkdir "$work/site"
    git -C "$site" archive HEAD src/content/docs astro.config.mjs | tar -x -C "$work/site"
    site="$work/site"
fi
pages="$site/src/content/docs"
config="$site/astro.config.mjs"
[ -d "$pages" ] && [ -f "$config" ] || { echo "update-docs: the site repository was not found" >&2; exit 2; }

copy="$work/copy"
mkdir "$copy"

excluded() { [[ " $EXCLUDED " == *" $1 "* ]]; }

# the sidebar as lines: `= <section>` and `<page>`
sidebar() {
    awk '
        /sidebar: \[/ { inside = 1 }
        !inside { next }
        /^[ \t]*label: \047[^\047]*\047,[ \t]*$/ {
            split($0, part, "\047"); print "= " part[2]
        }
        match($0, /page\(\047[^\047]*\047/) { print substr($0, RSTART + 6, RLENGTH - 7) }
    ' "$config"
}

: >"$copy/index.txt"
section=
listed=" "
while IFS= read -r line; do
    case $line in
        "= "*) section=$line ;;
        *)
            excluded "$line" && continue
            [ -f "$pages/$line.md" ] || { echo "update-docs: the sidebar names $line, which has no .md page" >&2; exit 2; }
            if [ -n "$section" ]; then echo "$section" >>"$copy/index.txt"; section=; fi
            echo "$line" >>"$copy/index.txt"
            cp "$pages/$line.md" "$copy/$line.md"
            listed="$listed$line "
            ;;
    esac
done < <(sidebar)
[ "$listed" != " " ] || { echo "update-docs: no page was found in the sidebar" >&2; exit 2; }

for page in "$pages"/*.md; do
    name=$(basename "$page" .md)
    if ! excluded "$name" && [[ "$listed" != *" $name "* ]]; then
        echo "update-docs: $name.md is not in the sidebar (add it there or to EXCLUDED)" >&2
        exit 2
    fi
done

cat >"$copy/README" <<'END'
These files come from the documentation site (src/content/docs/*.md and the sidebar of
astro.config.mjs). Do not edit them by hand: change the site, then run scripts/update-docs.sh.
The build embeds them in the binary for `saqut docs`.
END

# names that are new, changed or gone
differences() {
    for file in "$copy"/*; do
        name=$(basename "$file")
        cmp -s "$file" "$target/$name" || echo "$name"
    done
    for file in "$target"/*; do
        if [ -e "$file" ] && [ ! -e "$copy/$(basename "$file")" ]; then basename "$file"; fi
    done
}

changed=$(differences)
if [ -n "$check" ]; then
    [ -z "$changed" ] && exit 0
    echo "docs/site differs from the site:"
    printf '  %s\n' $changed
    exit 1
fi
# what the copy would take away from a page: more than a tenth of its lines, or a section
losses() {
    local name old new lines heading
    for name in $changed; do
        [[ $name == *.md ]] || continue
        old="$target/$name"
        new="$copy/$name"
        [ -f "$old" ] || continue
        [ -f "$new" ] || new=/dev/null
        lines="$(wc -l <"$old") $(wc -l <"$new")"
        if [ $((${lines#* } * 10)) -lt $((${lines% *} * 9)) ]; then
            echo "$name: ${lines% *} lines become ${lines#* }"
        fi
        while IFS= read -r heading; do
            grep -qxF -- "$heading" "$new" || echo "$name: loses the section '$heading'"
        done < <(grep '^## ' "$old" || true)
    done
}

lost=$(losses)
if [ -n "$lost" ] && [ -z "$force" ]; then
    echo "update-docs: nothing was written: the site copy would take text away from docs/site:" >&2
    printf '%s\n' "$lost" | sed 's/^/  /' >&2
    echo "Is the site repository up to date (git pull)? If the loss is meant, run again with --force." >&2
    exit 1
fi
mkdir -p "$target"
for name in $changed; do
    if [ -e "$copy/$name" ]; then cp "$copy/$name" "$target/$name"; else rm "$target/$name"; fi
    echo "updated: $name"
done
