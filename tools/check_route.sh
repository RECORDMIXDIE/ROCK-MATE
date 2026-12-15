#!/usr/bin/env bash
# ROCK-MATE: static checks of the release route (run on any machine): bash -n / sh -n on every script, shellcheck and
# actionlint when installed, the workflow parsed as YAML with its two jobs. Exit status 0 only if every check ran clean.
set -uo pipefail
cd "$(dirname "$0")/.." || exit 2
fail=0
for f in scripts/*.sh tools/*.sh; do bash -n "$f" || { echo "bash -n FAILED: $f"; fail=1; }; done
for f in scripts/pkg/preinstall scripts/pkg/postinstall; do sh -n "$f" || { echo "sh -n FAILED: $f"; fail=1; }; done
if command -v shellcheck > /dev/null; then
    shellcheck scripts/*.sh tools/*.sh || fail=1
    shellcheck -s sh scripts/pkg/preinstall scripts/pkg/postinstall || fail=1
else echo "note: shellcheck not installed (pip install shellcheck-py)"; fi
if command -v actionlint > /dev/null; then actionlint .github/workflows/*.yml || fail=1
else echo "note: actionlint not installed (pip install actionlint-py)"; fi
python3 -I -c 'import sys, yaml; d = yaml.safe_load(open(sys.argv[1])); assert set(d["jobs"]) == {"build", "publish"}; assert d["jobs"]["build"]["runs-on"] == "macos-15-intel"; print("workflow YAML ok: jobs", list(d["jobs"]), "on", d["jobs"]["build"]["runs-on"])' \
    .github/workflows/macos-installer.yml || fail=1
[ $fail -eq 0 ] && echo "route checks: PASS" || echo "route checks: FAIL"
exit $fail
