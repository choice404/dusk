# stage-flags.sh: the owner words a build of the tree's own code takes, sourced by
# the scripts that build the compiler, the package tool, the test runner, and the
# tools written in dusk. Those sources stay on hand written frees through 2.0.0, and
# the default is the owner check with its releases, so every such build carries
# --own=off. A builder that does not read --own=off, a seed older than the word,
# builds on 1.x rules already and takes nothing. Under DUSK_OWN_DEFAULT=off, the
# hidden switch that moves the default back to 1.x, this prints nothing either.
# POSIX sh, since tools/testrun-selftest.sh is.

# The owner words for a build of tree code by the compiler given: --own=off when
# the compiler reads the word, nothing under the switch or for an older builder. The
# probe asks the compiler for the IR of an empty module, which reads no file of the
# tree.
stage_own_words() {
    if [ "${DUSK_OWN_DEFAULT:-}" = "off" ]; then
        return 0
    fi
    if "$1" ir --own=off /dev/null >/dev/null 2>&1; then
        echo "--own=off"
    fi
}
