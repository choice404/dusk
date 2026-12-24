# stage-flags.sh: the owner words a build of the tree's own code takes, sourced by
# the scripts that build the compiler, the package tool, the test runner, and the
# tools written in dusk. Those sources stay on hand written frees through 2.0.0, so
# under DUSK_OWN_DEFAULT=on, the hidden switch that moves the default to the owner
# check with its releases, every such build carries --own=off. A builder that does
# not read --own=off, a seed older than the switch, reads no DUSK_OWN_DEFAULT
# either, and takes nothing. With the switch unset this prints nothing, so every
# build line is the one it was. POSIX sh, since tools/testrun-selftest.sh is.

# The owner words for a build of tree code by the compiler given: --own=off under
# the switch when the compiler reads the word, nothing otherwise. The probe asks
# the compiler for the IR of an empty module, which reads no file of the tree.
stage_own_words() {
    if [ "${DUSK_OWN_DEFAULT:-}" != "on" ]; then
        return 0
    fi
    if "$1" ir --own=off /dev/null >/dev/null 2>&1; then
        echo "--own=off"
    fi
}
