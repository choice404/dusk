#!/usr/bin/env bash
# Links the runtime into a shared object, where the image guard has no start bound,
# and runs a host that releases a heap string through it. The release must end the
# process at the image self test, so this prints the host's stderr and exit status
set -euo pipefail
work=target/testrun/image_inert
rm -rf "$work"
mkdir -p "$work"
sources=()
while read -r name; do
    [[ -z $name || $name == \#* ]] && continue
    sources+=("runtime/$name")
done < runtime/SOURCES
clang -shared -fPIC -O0 -pthread -o "$work/librtinert.so" tests/runtime/rt_image_inert_lib.c "${sources[@]}" -lm
clang -O0 -o "$work/host" tests/runtime/rt_image_inert_host.c "$work/librtinert.so" -Wl,-rpath,'$ORIGIN'
status=0
"$work/host" > "$work/out.txt" 2> "$work/err.txt" || status=$?
cat "$work/out.txt" "$work/err.txt"
echo "exit $status"
