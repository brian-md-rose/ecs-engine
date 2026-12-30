#!/usr/bin/env bash
# Folds the fragments in changelog.d/ into CHANGELOG.md for a release, so PRs never edit CHANGELOG.md themselves
# (two PRs adding a line at the same spot is what used to conflict). See changelog.d/README.md.
#
#   scripts/collect-changelog.sh x.y.z [YYYY-MM-DD]   write "## [x.y.z] - date" from the fragments, fix the links, and
#                                                     delete the fragments (today's UTC date if none is given)
#   scripts/collect-changelog.sh --check              check that every fragment is well formed (CI runs this)
set -euo pipefail
cd "$(dirname "$0")/.."

dir=changelog.d
categories="Added Changed Deprecated Removed Fixed Security"

# Prints a problem for each fragment that is not <slug>.<category>.md with a "- " bullet in it.
check_fragments() {
	local bad=0 file base name category
	for file in "$dir"/*.md; do
		[ -e "$file" ] || continue
		base=$(basename "$file")
		[ "$base" = README.md ] && continue
		name=${base%.md}
		category=${name##*.}
		case "$name" in
		*.*) ;;
		*) category= ;;
		esac
		case " added changed deprecated removed fixed security " in
		*" $category "*) [ -n "$category" ] || category= ;;
		*) category= ;;
		esac
		if [ -z "$category" ]; then
			echo "$file: the name must be <slug>.<category>.md, with a category of added, changed, deprecated, removed, fixed or security" >&2
			bad=1
		elif ! grep -q '[^[:space:]]' "$file"; then
			echo "$file: empty" >&2
			bad=1
		elif ! head -n 1 "$file" | grep -q '^- '; then
			echo "$file: the entry must start with \"- \"" >&2
			bad=1
		fi
	done
	return $bad
}

if [ "${1:-}" = "--check" ]; then
	check_fragments
	exit $?
fi

version=${1:?usage: collect-changelog.sh x.y.z [YYYY-MM-DD] | --check}
version=${version#v}
[[ "$version" =~ ^[0-9]+\.[0-9]+\.[0-9]+$ ]] || { echo "error: \"$1\" is not a version of the form x.y.z" >&2; exit 1; }
date=${2:-$(date -u +%F)}
grep -q "^## \[$version\]" CHANGELOG.md && { echo "error: CHANGELOG.md already has a $version section" >&2; exit 1; }
check_fragments

previous=$(sed -n 's|^\[Unreleased\]: .*/compare/v\([0-9.]*\)\.\.\.HEAD$|\1|p' CHANGELOG.md)
[ -n "$previous" ] || { echo "error: no [Unreleased]: .../compare/vX.Y.Z...HEAD link in CHANGELOG.md" >&2; exit 1; }

# Entries already written under [Unreleased] (from before fragments, or by hand) come along, grouped by heading,
# with the fragments added to the end of their category.
shopt -s nullglob
fragments=("$dir"/*.md)
body=$(mktemp)
awk -v order="$categories" -v version="$version" -v date="$date" -v files="$(printf '%s\n' "${fragments[@]}")" '
	function add(cat, text) { if (!(cat in seen)) { seen[cat] = 1; extra[++n] = cat } text_[cat] = text_[cat] text "\n" }
	function flush_entry() { sub(/\n+$/, "", entry); if (entry != "") { add(cat, entry); entry = "" } }
	BEGIN {
		split(order, canon, " ")
		for (i = 1; i in canon; i++) { seen[canon[i]] = 1; extra[++n] = canon[i] }
	}
	/^## \[Unreleased\]/ { inside = 1; next }
	inside && /^## \[/ { flush_entry(); inside = 0 }
	inside && /^### / { flush_entry(); cat = substr($0, 5); next }
	inside {
		if ($0 ~ /^- /) { flush_entry(); entry = $0 }
		else if (entry != "") entry = entry "\n" $0
		next
	}
	END {
		flush_entry()
		m = split(files, list, "\n")
		for (f = 1; f <= m; f++) {
			file = list[f]; if (file == "" || file ~ /README\.md$/) continue
			name = file; sub(/^.*\//, "", name); sub(/\.md$/, "", name); sub(/^.*\./, "", name)
			cat = toupper(substr(name, 1, 1)) substr(name, 2)
			text = ""
			while ((getline line < file) > 0) text = text (text == "" ? "" : "\n") line
			close(file)
			sub(/[ \t\n]+$/, "", text)
			add(cat, text)
		}
		printf "## [%s] - %s\n", version, date
		for (i = 1; i <= n; i++) {
			c = extra[i]; t = text_[c]
			sub(/\n+$/, "", t)
			if (t == "") continue
			printf "\n### %s\n%s\n", c, t
		}
	}
' CHANGELOG.md >"$body"

if [ "$(wc -l <"$body")" -le 1 ]; then
	rm -f "$body"
	echo "error: nothing to release: no entries under [Unreleased] and no fragments in $dir/" >&2
	exit 1
fi

out=$(mktemp)
awk -v body="$body" -v version="$version" -v previous="$previous" '
	/^## \[Unreleased\]/ {
		print; print ""
		while ((getline line < body) > 0) print line
		print ""
		skipping = 1; next
	}
	skipping && /^## \[/ { skipping = 0 }
	skipping { next }
	/^\[Unreleased\]: / {
		sub(/compare\/v[0-9.]+\.\.\.HEAD/, "compare/v" version "...HEAD")
		print
		print "[" version "]: https://github.com/brian-md-rose/ecs-engine/compare/v" previous "...v" version
		next
	}
	{ print }
' CHANGELOG.md >"$out"
mv "$out" CHANGELOG.md
rm -f "$body"
for file in "${fragments[@]}"; do [ "$(basename "$file")" = README.md ] || git rm -q -f -- "$file" 2>/dev/null || rm -f -- "$file"; done
echo "CHANGELOG.md now has a $version section. Review it, then continue with docs/releasing.md."
