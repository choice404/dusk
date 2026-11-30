#!/bin/sh
# dump-norm-2.0.0.sh: the IR normalizer for dump differentials across the 2.0.0
# line, read through DUSK_DUMP_NORM by tools/dump-differential.sh. It undoes the
# changes 2.0.0 makes to every function head, every function symbol, and every
# heap free, so a compare against a 1.17.3 compiler shows what else moved rather
# than burying it under a difference in nearly every module:
#   - every define but the C entry and an export "C" function gained internal
#     linkage and a .d suffix on its symbol, together, so a head that has both is
#     read as it was and a head with only one of the two still differs; main's
#     body, which was dusk__main, is main.d;
#   - every define gained the nobuiltin attribute;
#   - a reference to a function by its suffixed symbol, a call, a function value,
#     or a table slot, is read under the old name;
#   - a heap free calls cool_gen_free_at with a location constant from its own
#     @.loc.N family, so the call is read as the old cool_gen_free and the
#     location constants and their declare are dropped;
#   - an interface table's symbol gained a .vt suffix, so it can never meet the
#     symbol of a method of a struct named vtable, and is read without it;
#   - every call through a function value and every interface dispatch gained a
#     null guard on the pointer it goes through, a compare, a branch, a fault
#     block of a call and an unreachable, and a fresh block, every name of them in
#     the guard's own %ng.K, ng.fault.K, ng.ok.K family. Each rule below matches
#     one exact guard line, the branch only between the three names of one K and
#     the fault block only as its whole three line shape, so the guard is dropped
#     and nothing else can be; the two fault declares go with it;
#   - every free of a managed pointer gained a skip around its generation check
#     and its free when the pointer is null, the extract, the compare, and the
#     branch in front and the join behind, every name of them in the skip's own
#     %nf.K, nf.go.K, nf.end.K family, each rule matching one exact line;
#   - a for loop or a range slice over a string that is not a literal measures it
#     through the runtime's cool_text_len, which reads a null string as empty,
#     where it called strlen, so that one call shape is read as the strlen it was
#     and its declare is dropped. The rule runs before the .d rewrite, so a dusk
#     function of that name, cool_text_len.d, is never read as strlen.
# A reference rewritten here cannot hide a wrong target: a suffixed symbol that
# names no define fails clang's parse of the module, and the suite runs every
# program. A dropped line can leave two blank lines where a section ended, so
# blank runs are squeezed on both sides alike.
#
# usage: tools/dump-norm-2.0.0.sh < ir > normalized
sed -e 's/^\(  %[-A-Za-z0-9_$.]* = call i64 @\)cool_text_len\((ptr %[-A-Za-z0-9_$.]*)\)$/\1strlen\2/' \
    -e '/^declare i64 @cool_text_len(ptr)$/d' \
    -e 's/^define internal \([^@]*\) @main\.d(/define \1 @dusk__main(/' \
    -e 's/^define internal \([^@]*\) @\([-A-Za-z0-9_$.]*\)\.d(/define \1 @\2(/' \
    -e 's/) nobuiltin {$/) {/' \
    -e 's/@\(vtable\.[-A-Za-z0-9_$]*\.[-A-Za-z0-9_$]*\)\.vt\([^-A-Za-z0-9_$.]\)/@\1\2/g' \
    -e 's/@main\.d\([^-A-Za-z0-9_$.]\)/@dusk__main\1/g' \
    -e 's/@\([-A-Za-z0-9_$.]*[-A-Za-z0-9_$]\)\.d\([^-A-Za-z0-9_$.]\)/@\1\2/g' \
    -e 's/^\(  call void @cool_gen_free\)_at(ptr \(.*\), ptr @\.loc\.[0-9]*)$/\1(ptr \2)/' \
    -e '/^@\.loc\.[0-9]* = /d' \
    -e '/^declare void @cool_gen_free_at(ptr, ptr)$/d' \
    -e '/^  %ng\.[0-9][0-9]* = icmp eq ptr %[-A-Za-z0-9_$.]*, null$/d' \
    -e '/^  br i1 %ng\.\([0-9][0-9]*\), label %ng\.fault\.\1, label %ng\.ok\.\1$/d' \
    -e '/^ng\.fault\.[0-9][0-9]*:$/{N;N;/^ng\.fault\.\([0-9][0-9]*\):\n  call void @cool_\(fnval\|iface\)_fault_at(ptr @\.loc\.[0-9][0-9]*)\n  unreachable$/d;}' \
    -e '/^ng\.ok\.[0-9][0-9]*:$/d' \
    -e '/^declare void @cool_\(fnval\|iface\)_fault_at(ptr)$/d' \
    -e '/^  %nf\.[0-9][0-9]*\.p = extractvalue { ptr, i64 } [^ ,]*, 0$/d' \
    -e '/^  %nf\.\([0-9][0-9]*\) = icmp eq ptr %nf\.\1\.p, null$/d' \
    -e '/^  br i1 %nf\.\([0-9][0-9]*\), label %nf\.end\.\1, label %nf\.go\.\1$/d' \
    -e '/^nf\.go\.[0-9][0-9]*:$/d' \
    -e '/^  br label %nf\.end\.[0-9][0-9]*$/d' \
    -e '/^nf\.end\.[0-9][0-9]*:$/d' | cat -s
