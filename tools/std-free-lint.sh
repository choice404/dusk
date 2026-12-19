#!/usr/bin/env bash
# Check that freeing a place through a pointer or an index leaves a new
# value in that place before the next statement can read it
#
# Usage: tools/std-free-lint.sh [dir...]
#
# A place is a dereference or an index, (*p).f or a[i] and the fields and indexes
# after them, with a dereference or an index allowed inside either. A free of a
# place passes when the lines right after the call, a run of frees and stores,
# store a new value into it or free the block it lies in. A deferred free of a
# place never passes. A free of a local passes when the local was bound to a
# place, by a binding whose value may sit on the next line or in parentheses, a
# whole copy of a pointee, another such local, or a destructuring of a tuple
# literal, and a later line of the function, in the block of the free or one
# around it, stores a new value into that place. A store of the place itself, of
# the freed local, or of another local bound to the place is not a new value, and
# neither is a store after a name the place's index reads was reassigned.
#
# What it cannot see, since it reads one function's text and follows no value: a
# store made through another pointer to the same block, or inside a call; a place
# reached through a call's result; a free inside a helper the function calls; a
# binding that picks one of two places, such as c ? (*p).a : (*p).b, which it
# passes; and a local reassigned by a destructuring assignment or a loop. It also
# names two forms that leave nothing readable: a store on every branch of an if
# with none in the block of the free, and a free of a slot a count just dropped
# past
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

# The column of the bracket that closes the one at column at, or 0
function match_close(text, at,    i, ch, level) {
    level = 0
    for (i = at; i <= length(text); i++) {
        ch = substr(text, i, 1)
        if (ch == "(" || ch == "[") level++
        if (ch == ")" || ch == "]") level--
        if (!level) return i
    }
    return 0
}

# Whether text is only fields and indexes, with at least one index when isIndexed
function is_suffix(text, isIndexed,    j, hasIndex) {
    hasIndex = 0
    while (text != "") {
        if (match(text, /^\.[A-Za-z_][A-Za-z0-9_]*/)) {
            text = substr(text, RLENGTH + 1)
            continue
        }
        if (substr(text, 1, 1) != "[") return 0
        j = match_close(text, 1)
        if (!j) return 0
        hasIndex = 1
        text = substr(text, j + 1)
    }
    return hasIndex || !isIndexed
}

# A place is a dereference or an index with nothing after it but fields and indexes;
# a dereference or an index may sit inside either
function is_place(text,    j) {
    if (substr(text, 1, 2) == "(*") {
        j = match_close(text, 1)
        return j > 3 && is_suffix(substr(text, j + 1), 0)
    }
    if (!match(text, /^[A-Za-z_][A-Za-z0-9_]*/)) return 0
    return is_suffix(substr(text, RLENGTH + 1), 1)
}

# The parentheses around a whole value come off
function unwrap(text) {
    while (substr(text, 1, 1) == "(" && substr(text, 2, 1) != "*" && match_close(text, 1) == length(text)) {
        text = trim(substr(text, 2, length(text) - 2))
    }
    return text
}

# What a value names when a local is bound to it: a place, the pointee of a pointer
# copied whole, a local already bound to one, or a field or index of such a local.
# The empty string when it names no place
function resolve(text,    name, rest) {
    text = unwrap(trim(text))
    if (is_place(text)) return text
    if (text ~ /^\*[A-Za-z_][A-Za-z0-9_]*$/) return "(" text ")"
    if (!match(text, /^[A-Za-z_][A-Za-z0-9_]*/)) return ""
    name = substr(text, 1, RLENGTH)
    rest = substr(text, RLENGTH + 1)
    if (!(name in bind)) return ""
    if (rest != "" && !is_suffix(rest, 0)) return ""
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
    if (rhs == "" && row < count) rhs = trim(code[row + 1])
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

# The value a row stores into place, or the empty string with isStoreRow 0 when
# the row stores nothing there
function store_rhs(r, place,    rest) {
    isStoreRow = 0
    if (substr(code[r], 1, length(place)) != place) return ""
    rest = substr(code[r], length(place) + 1)
    if (rest !~ /^[ \t]*=[^=]/) return ""
    isStoreRow = 1
    sub(/^[ \t]*=/, "", rest)
    return unwrap(trim(rest))
}

# Whether a store of rhs into place leaves a new value there: neither the place
# itself nor a local bound to it, nor the freed local named
function is_new_value(rhs, place, name) {
    if (rhs == place || rhs == name) return 0
    if ((rhs in bind) && bind[rhs] == place) return 0
    return 1
}

# Whether a row in from to upto reassigns a name an index of place reads, so a
# store spelled the same names another slot
function index_moved(place, from, upto,    names, n, k, r, inner) {
    inner = place
    n = 0
    while (match(inner, /\[[^][]*\]/)) {
        names[++n] = substr(inner, RSTART + 1, RLENGTH - 2)
        inner = substr(inner, RSTART + RLENGTH)
    }
    for (k = 1; k <= n; k++) {
        if (names[k] !~ /^[A-Za-z_][A-Za-z0-9_]*$/) continue
        for (r = from; r < upto; r++) {
            if (code[r] ~ ("^(mut[ \t]+)?" names[k] "[ \t]*([-+*/]?=[^=]|\\+\\+|--)")) return 1
        }
    }
    return 0
}

# Whether row r sits in the block of the free at row, or in one around it
function is_around(r, row) {
    return index(blkpath[row] "/", blkpath[r] "/") == 1
}

# A free of a place directly passes when the lines of code right after the call,
# a run of frees and stores, store a new value into the place, or free the block
# the place lies in. A deferred free runs after every store and never passes
function check_direct(row, arg, isDeferred,    r, rhs, root) {
    total++
    if (isDeferred) {
        print file ":" number[row] ": defer free(" arg ") frees what the place holds when the function returns, after any store; free it directly and store zero() after"
        bad++
        return
    }
    root = ""
    if (match(arg, /^\(\*[A-Za-z_][A-Za-z0-9_]*\)/)) root = substr(arg, 3, RLENGTH - 3)
    for (r = callend + 1; r <= count && r <= callend + 16; r++) {
        if (!is_around(r, row)) break
        rhs = store_rhs(r, arg)
        if (isStoreRow) {
            if (is_new_value(rhs, arg, "") && !index_moved(arg, row, r)) return
            break
        }
        if (root != "" && mask[r] ~ ("^free[ \t]*\\([ \t]*" root "[ \t]*\\)$")) return
        if (mask[r] !~ /^free[ \t]*\(/ && mask[r] !~ /^\(\*[A-Za-z_][A-Za-z0-9_]*\).*=[^=]/ && mask[r] !~ /^[A-Za-z_][A-Za-z0-9_]*(\[.*\])+.*=[^=]/) break
    }
    print file ":" number[row] ": free(" arg ") leaves the place holding a freed pointer; store zero() into it on the next line"
    bad++
}

# A free through a local frees the place the local was bound to. It passes when a
# line after the binding in the same function, in the block of the free or one
# around it, stores into the place a new value, with no name its index reads
# reassigned in between
function flush_aliases(last,    k, r, rhs, isStored) {
    for (k = 1; k <= npend; k++) {
        isStored = 0
        for (r = pbind[k] + 1; r <= last && !isStored; r++) {
            rhs = store_rhs(r, pplace[k])
            if (!isStoreRow || !is_around(r, prow[k])) continue
            if (is_new_value(rhs, pplace[k], pname[k]) && !index_moved(pplace[k], pbind[k], r)) isStored = 1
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

function note_free(row, arg, isDeferred,    place, root) {
    arg = unwrap(arg)
    if (is_place(arg)) {
        check_direct(row, arg, isDeferred)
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
}

function check_file(    row, pos, start, open, level, i, ch, ids, path, blocks) {
    npend = 0
    split("", bind)
    level = 0
    blocks = 0
    path[0] = "0"
    for (row = 1; row <= count; row++) {
        blkpath[row] = path[level]
        for (i = 1; i <= length(mask[row]); i++) {
            ch = substr(mask[row], i, 1)
            if (ch == "{") {
                level++
                path[level] = path[level - 1] "/" ++blocks
            }
            if (ch == "}" && level > 0) level--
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
            note_free(row, trim(call_text(row, open)), substr(mask[row], 1, start - 1) ~ /(^|[^[:alnum:]_])defer[ \t]+$/)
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
