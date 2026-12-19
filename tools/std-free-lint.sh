#!/usr/bin/env bash
# Check that freeing a place through a pointer or an index leaves a new
# value in that place before the next statement can read it
#
# Usage: tools/std-free-lint.sh [dir...]
#
# A place is a dereference or an index, (*p).f or a[i] and the fields and indexes
# after them. A free of a place passes when the next line of code after the call
# stores into it. A free of a local passes when the local was bound to a place, by
# a binding, a whole copy of a pointee, another such local, or a destructuring of a
# tuple literal, and a later line of the function no deeper in its blocks than the
# free stores into that place something other than the freed local.
#
# What it cannot see, since it reads one function's text and follows no value: a
# store made through another pointer to the same block, or inside a call; a place
# reached through a call's result; a free inside a helper the function calls; a
# store on every branch of an if where none sits at the free's own depth, which it
# refuses although it clears the place; and a local reassigned by a destructuring
# assignment or a loop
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

function trim(text) {
    sub(/^[ \t]+/, "", text)
    sub(/[ \t;]+$/, "", text)
    return text
}

# A place is a dereference or an index with nothing after it but fields and indexes
function is_place(text) {
    return text ~ /^\(\*[A-Za-z_][A-Za-z0-9_]*\)(\.[A-Za-z_][A-Za-z0-9_]*|\[[^]]*\])*$/ ||
        text ~ /^[A-Za-z_][A-Za-z0-9_.]*(\[[^]]*\])+(\.[A-Za-z_][A-Za-z0-9_]*|\[[^]]*\])*$/
}

# What a value names when a local is bound to it: a place, the pointee of a pointer
# copied whole, a local already bound to one, or a field or index of such a local.
# The empty string when it names no place
function resolve(text,    name, rest) {
    text = trim(text)
    if (is_place(text)) return text
    if (text ~ /^\*[A-Za-z_][A-Za-z0-9_]*$/) return "(" text ")"
    if (!match(text, /^[A-Za-z_][A-Za-z0-9_]*/)) return ""
    name = substr(text, 1, RLENGTH)
    rest = substr(text, RLENGTH + 1)
    if (!(name in bind)) return ""
    if (rest != "" && rest !~ /^(\.[A-Za-z_][A-Za-z0-9_]*|\[[^]]*\])+$/) return ""
    return bind[name] rest
}

# The text of a call whose open parenthesis sits at column open of row, with the
# row its closing parenthesis is on left in callend
function call_text(row, open,    i, j, start, level, ch, arg) {
    level = 1
    for (i = row; i <= count; i++) {
        start = (i == row ? open + 1 : 1)
        for (j = start; j <= length(mask[i]); j++) {
            ch = substr(mask[i], j, 1)
            if (ch == "(") level++
            if (ch == ")") level--
            if (!level) {
                callend = i
                return arg substr(code[i], start, j - start)
            }
        }
        arg = arg substr(code[i], start) " "
    }
    callend = count
    return arg
}

# Splits the top level commas of text into parts, returning how many
function split_top(text, parts,    i, ch, level, n, cur) {
    n = 0
    level = 0
    cur = ""
    for (i = 1; i <= length(text); i++) {
        ch = substr(text, i, 1)
        if (ch == "(" || ch == "[") level++
        if (ch == ")" || ch == "]") level--
        if (ch == "," && !level) {
            parts[++n] = trim(cur)
            cur = ""
            continue
        }
        cur = cur ch
    }
    parts[++n] = trim(cur)
    return n
}

# Records what a binding row binds: one name, or the names of a destructuring of a
# tuple literal. A name bound to anything else is forgotten
function note_binding(row,    lhs, rhs, names, vals, n, k, name, at) {
    if (!match(code[row], /^(mut[ \t]+)?[A-Za-z_][A-Za-z0-9_]*([ \t]*,[ \t]*(mut[ \t]+)?[A-Za-z_][A-Za-z0-9_]*)*([ \t]*:[^=]*)?[ \t]*:?=[ \t]*/)) return
    if (substr(code[row], RLENGTH + 1, 1) == "=") return
    lhs = substr(code[row], 1, RLENGTH)
    rhs = trim(substr(code[row], RLENGTH + 1))
    sub(/[ \t]*:?=[ \t]*$/, "", lhs)
    at = index(lhs, ":")
    if (at && index(lhs, ",") == 0) lhs = substr(lhs, 1, at - 1)
    gsub(/mut[ \t]+/, "", lhs)
    n = split_top(lhs, names)
    if (n == 1) {
        set_binding(names[1], resolve(rhs), row)
        return
    }
    if (rhs ~ /^\(.*\)$/ && split_top(substr(rhs, 2, length(rhs) - 2), vals) == n) {
        for (k = 1; k <= n; k++) set_binding(names[k], resolve(vals[k]), row)
        return
    }
    for (k = 1; k <= n; k++) set_binding(names[k], "", row)
}

function set_binding(name, place, row) {
    name = trim(name)
    if (place == "") {
        delete bind[name]
        return
    }
    bind[name] = place
    bindrow[name] = row
}

# A free of a place directly passes when the next line of code after the call
# stores into that place
function check_direct(row, arg,    after) {
    total++
    after = callend + 1
    if (after <= count && index(code[after], arg " = ") == 1 && trim(substr(code[after], length(arg) + 4)) != arg) return
    print file ":" number[row] ": free(" arg ") leaves the place holding a freed pointer; store zero() into it on the next line"
    bad++
}

# A free through a local frees the place the local was bound to. It passes when a
# line after the binding in the same function, no deeper in the blocks than the
# free, stores into the place something other than the freed local
function flush_aliases(last,    k, r, rhs, isStored) {
    for (k = 1; k <= npend; k++) {
        isStored = 0
        for (r = pbind[k] + 1; r <= last && !isStored; r++) {
            if (index(code[r], pplace[k] " = ") != 1 || blk[r] > pdepth[k]) continue
            rhs = trim(substr(code[r], length(pplace[k]) + 4))
            if (rhs != pname[k] && rhs != pplace[k]) isStored = 1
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

function note_free(row, arg,    place, root) {
    if (is_place(arg)) {
        check_direct(row, arg)
        return
    }
    place = resolve(arg)
    if (place == "") return
    match(arg, /^[A-Za-z_][A-Za-z0-9_]*/)
    root = substr(arg, 1, RLENGTH)
    total++
    npend++
    pname[npend] = arg
    pplace[npend] = place
    pbind[npend] = bindrow[root]
    prow[npend] = row
    pdepth[npend] = blk[row]
}

function check_file(    row, pos, start, open, level, i, ch) {
    npend = 0
    split("", bind)
    level = 0
    for (row = 1; row <= count; row++) {
        blk[row] = level
        for (i = 1; i <= length(mask[row]); i++) {
            ch = substr(mask[row], i, 1)
            if (ch == "{") level++
            if (ch == "}") level--
        }
    }
    for (row = 1; row <= count; row++) {
        if (mask[row] ~ /^(export[ \t]+)?(owning[ \t]+)?(async[ \t]+)?func[ \t]/) flush_aliases(row - 1)
        note_binding(row)
        pos = 1
        while (match(substr(mask[row], pos), /free[[:space:]]*\(/)) {
            start = pos + RSTART - 1
            open = start + RLENGTH - 1
            pos = open + 1
            if (start > 1 && substr(mask[row], start - 1, 1) ~ /[[:alnum:]_.]/) continue
            note_free(row, trim(call_text(row, open)))
        }
    }
    flush_aliases(count)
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
