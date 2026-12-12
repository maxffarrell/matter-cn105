#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
export GITHUB_REF=refs/heads/main GITHUB_REPOSITORY=example/controller
export GITHUB_SHA=0123456789abcdef0123456789abcdef01234567
fixture=$(mktemp -d)
trap 'rm -rf "$fixture"' EXIT
cat > "$fixture/gh" <<'MOCK'
#!/usr/bin/env bash
set -eu
case "$2" in
    */git/ref/heads/main) echo "${TIP:-$GITHUB_SHA}"; exit ;;
    */workflows/release.yml/runs\?*) workflow=release.yml ;;
    */workflows/github-ota.yml/runs\?*) workflow=github-ota.yml ;;
    *) exit 2 ;;
esac
if [[ $workflow == "$CHECK" ]]; then
    [[ $RESULT != missing ]] || exit 0
    conclusion=$RESULT
else
    conclusion=success
fi
printf '{"head_sha":"%s","path":".github/workflows/%s","event":"%s","head_branch":"main","status":"completed","conclusion":"%s","html_url":"example"}\n' \
    "${RUN_SHA:-$GITHUB_SHA}" "$workflow" "${EVENT:-push}" "$conclusion"
MOCK
chmod +x "$fixture/gh"
export PATH="$fixture:$PATH"
reject() {
    if env "$@" scripts/check-release-runs.sh >/dev/null 2>&1; then
        echo "Incorrectly accepted $*" >&2
        exit 1
    fi
}
for CHECK in release.yml github-ota.yml; do
    export CHECK RESULT=success
    scripts/check-release-runs.sh
    reject RESULT=failure
    reject RESULT=missing
    reject RESULT=cancelled
done
reject TIP=old
reject RUN_SHA=old
reject EVENT=workflow_dispatch
reject GITHUB_REF=refs/heads/other
