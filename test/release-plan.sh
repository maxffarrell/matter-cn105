#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export GITHUB_SHA=0123456789abcdef0123456789abcdef01234567 GITHUB_REPOSITORY=owner/controller
export GITHUB_REF=refs/heads/main GITHUB_EVENT_NAME=push GITHUB_OUTPUT="$work/output" PUBLISH=true
export CURRENT="v$(scripts/ota-release.sh --print-version)"
cat >"$work/gh" <<'MOCK'
#!/usr/bin/env bash
set -eu
case "$2" in
    */commits/*/pulls)
        jq -n '[{merged_at:"today", merge_commit_sha:(env.MERGE // env.GITHUB_SHA),
            base:{ref:"main"},head:{ref:(env.HEAD_REF // "changeset-release/main"),
            repo:{full_name:(env.REPO // env.GITHUB_REPOSITORY)}},title:"Version Packages"}]'
        ;;
    view) echo "${LATEST:-v0.0.1}" ;;
    */git/matching-refs/*) echo "${TAG:-}" ;;
    *) exit 2 ;;
esac
MOCK
chmod +x "$work/gh"
export PATH="$work:$PATH"
scripts/release-plan.sh
grep -Fxq 'ready=true' "$GITHUB_OUTPUT"
grep -Fxq "tag=$CURRENT" "$GITHUB_OUTPUT"
for invalid in 'REPO=other/fork' 'HEAD_REF=feature' 'MERGE=old' "LATEST=$CURRENT" "TAG=refs/tags/$CURRENT" 'GITHUB_REF=refs/heads/topic'; do
    : > "$GITHUB_OUTPUT"
    env "$invalid" scripts/release-plan.sh >/dev/null || true
    if grep -Fxq 'ready=true' "$GITHUB_OUTPUT"; then echo "Accepted $invalid"; exit 1; fi
done
GITHUB_EVENT_NAME=workflow_dispatch PUBLISH=false scripts/release-plan.sh
grep -Fxq 'ready=true' "$GITHUB_OUTPUT"
