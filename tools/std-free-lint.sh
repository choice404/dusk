#!/usr/bin/env bash
# Check that freeing a place through a pointer or an index leaves a new
# value in that place before the next statement can read it
#
# Usage: tools/std-free-lint.sh [dir...]
set -euo pipefail

export LC_ALL=C
shopt -s globstar nullglob dotglob
if [[ $# -eq 0 ]]; then
    set -- lib
fi

files=()
for dir in "$@"; do
    if [[ ! -d "$dir" ]]; then
        echo "usage: tools/std-free-lint.sh [dir...]" >&2
        exit 2
    fi
    for file in "${dir%/}"/**/*.dusk; do
        [[ -f "$file" ]] || continue
        files+=("$file")
    done
done

awk '
# Merge the sorted globs into path order across all the directories
BEGIN {
    for (i = 2; i < ARGC; i++) {
        path = ARGV[i]
        for (j = i; j > 1 && ARGV[j - 1] > path; j--) ARGV[j] = ARGV[j - 1]
        ARGV[j] = path
    }
}

# Keep byte offsets into the source while hiding comments and quoted text
function mask_line(line,    i, ch, pair, masked) {
    for (i = 1; i <= length(line); i++) {
        ch = substr(line, i, 1)
        pair = substr(line, i, 2)
        if (depth) {
            masked = masked " "
            if (pair == "*/" || (!is_doc && pair == "/*")) {
                depth += (pair == "*/" ? -1 : 1)
                masked = masked " "
                i++
            }
        } else if (quote != "") {
            masked = masked "@"
            if (ch == quote) quote = ""
            else if (ch == "\\" && i < length(line)) {
                masked = masked "@"
                i++
            }
        } else if (pair == "//") {
            break
        } else if (pair == "/*") {
            # Only ordinary blocks nest, a doc ends at its first closing mark
            is_doc = substr(line, i, 3) == "/**" && substr(line, i + 3, 1) !~ /[*\/]/
            depth = 1
            masked = masked "  "
            i++
        } else if (ch == "\"" || ch == "\047") {
            quote = ch
            masked = masked "@"
        } else {
            masked = masked ch
        }
    }
    return masked
}

function check_place(row, arg,    call) {
    if (substr(arg, 1, 2) != "(*" && !index(arg, "[")) return
    total++
    call = "free(" arg ")"
    if ((code[row] == call || code[row] == call ";") &&
        row < count && index(code[row + 1], arg " = ") == 1) return
    print file ":" number[row] ": " call " leaves the place holding a freed pointer; store zero() into it on the next line"
    bad++
}

# Balance the call even when the index itself holds a call
function scan_call(row, open,    i, j, start, level, ch, arg) {
    level = 1
    for (i = row; i <= count; i++) {
        start = (i == row ? open + 1 : 1)
        for (j = start; j <= length(mask[i]); j++) {
            ch = substr(mask[i], j, 1)
            if (ch == "(") level++
            if (ch == ")") level--
            if (!level) {
                check_place(row, arg substr(code[i], start, j - start))
                return
            }
        }
        arg = arg substr(code[i], start) " "
    }
}

# A place is a dereference or an index with nothing after it but fields and indexes
function is_place(text) {
    return text ~ /^\(\*[A-Za-z_][A-Za-z0-9_]*\)(\.[A-Za-z_][A-Za-z0-9_]*|\[[^]]*\])*$/ ||
        text ~ /^[A-Za-z_][A-Za-z0-9_.]*(\[[^]]*\])+(\.[A-Za-z_][A-Za-z0-9_]*|\[[^]]*\])*$/
}

# Names each free of a local bound to a place whose place no line after the binding
# in the same function assigns, then forgets the function
function flush_aliases(last,    k, r, isStored) {
    for (k = 1; k <= npend; k++) {
        isStored = 0
        for (r = pbind[k] + 1; r <= last && !isStored; r++) {
            if (index(code[r], pplace[k] " = ") == 1) isStored = 1
        }
        if (!isStored) {
            print file ":" number[prow[k]] ": free(" pname[k] ") frees " pplace[k] " through " pname[k] " and leaves the place holding a freed pointer; store zero() into " pplace[k]
            bad++
        }
    }
    npend = 0
    split("", bind)
    split("", bindrow)
}

# A local bound to a place and freed by its own name frees the place, so the place
# must take a new value somewhere after the binding in that function
function check_aliases(    row, name, rhs, rest) {
    npend = 0
    split("", bind)
    for (row = 1; row <= count; row++) {
        if (mask[row] ~ /^(export[ \t]+)?(async[ \t]+)?func[ \t]/) flush_aliases(row - 1)
        if (match(code[row], /^(mut[ \t]+)?[A-Za-z_][A-Za-z0-9_]*([ \t]*:[^=]*)?[ \t]*:?=[ \t]*/) && substr(mask[row], RLENGTH, 1) != "=") {
            name = code[row]
            sub(/^(mut[ \t]+)?/, "", name)
            sub(/[^A-Za-z0-9_].*/, "", name)
            rhs = substr(code[row], RLENGTH + 1)
            sub(/[ \t;]+$/, "", rhs)
            if (is_place(rhs)) {
                bind[name] = rhs
                bindrow[name] = row
            } else {
                delete bind[name]
            }
        }
        rest = mask[row]
        while (match(rest, /(^|[^A-Za-z0-9_.])free[ \t]*\([ \t]*[A-Za-z_][A-Za-z0-9_]*[ \t]*\)/)) {
            name = substr(rest, RSTART, RLENGTH)
            sub(/^.*free[ \t]*\([ \t]*/, "", name)
            sub(/[ \t]*\)$/, "", name)
            rest = substr(rest, RSTART + RLENGTH)
            if (!(name in bind)) continue
            total++
            npend++
            pname[npend] = name
            pplace[npend] = bind[name]
            pbind[npend] = bindrow[name]
            prow[npend] = row
        }
    }
    flush_aliases(count)
}

function check_file(    row, pos, start, open) {
    check_aliases()
    for (row = 1; row <= count; row++) {
        pos = 1
        while (match(substr(mask[row], pos), /free[[:space:]]*\(/)) {
            start = pos + RSTART - 1
            open = start + RLENGTH - 1
            pos = open + 1
            if (start > 1 && substr(mask[row], start - 1, 1) ~ /[[:alnum:]_.]/) continue
            scan_call(row, open)
        }
    }
    count = depth = 0
    quote = ""
}

FNR == 1 {
    check_file()
    file = FILENAME
}
{
    line = mask_line($0)
    sub(/[[:space:]]+$/, "", line)
    if (!match(line, /[^[:space:]]/)) next
    number[++count] = FNR
    mask[count] = substr(line, RSTART)
    code[count] = substr($0, RSTART, length(mask[count]))
}
END {
    check_file()
    printf "std-free-lint: %d frees of a place, %d left holding a freed pointer\n", total, bad
    exit (bad > 0)
}
' "${files[@]}" < /dev/null
