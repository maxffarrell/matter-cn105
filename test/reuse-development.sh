#!/usr/bin/env bash
set -euo pipefail
cd "$(dirname "$0")/.."
root=$PWD
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
export GITHUB_REF=refs/heads/main GITHUB_EVENT_NAME=push GITHUB_REPOSITORY=owner/controller
export PATH="$work:$PATH"
cd "$work"
mkdir scripts .changeset
cat > scripts/ota-release.sh <<'MOCK'
#!/bin/bash
echo '["a","b"]'
MOCK
cat > scripts/release-plan.sh <<'MOCK'
#!/bin/bash
echo "ready=${READY:-true}" > "$GITHUB_OUTPUT"
MOCK
cat > gh <<'MOCK'
#!/bin/bash
case "$2" in
    */workflows/*) jq -n '{workflow_runs:[{id:123,head_sha:env.BEFORE,path:".github/workflows/release.yml",
        event:"push",head_branch:"main",status:"completed",conclusion:(env.RESULT // "success")}]}' ;;
    */runs/123/jobs*)
        [[ ${JOB:-} != unavailable ]] || exit 1
        jq -n '{jobs:[{name:"Build and verify a",head_sha:env.BEFORE,conclusion:"success"},
            {name:"Build and verify b",head_sha:env.BEFORE,conclusion:(env.JOB // "success")}]}' ;;
    *) exit 1 ;;
esac
MOCK
chmod +x scripts/*.sh gh
git init -q
git config user.email ci@example.com
git config user.name CI
git config commit.gpgsign false
fixture() {
    jq -n --arg v "$1" '{version:$v}' > package.json
    jq -n --arg v "$1" '{version:$v,packages:{"":{version:$v},dep:{version:"1"}}}' > package-lock.json
}
fixture 0.1.0
echo change > .changeset/change.md
echo initial > CHANGELOG.md
git add .
git commit -qm initial
BEFORE=$(git rev-parse HEAD)
export BEFORE GITHUB_SHA
fixture 0.2.0
echo release >> CHANGELOG.md
git rm -q .changeset/change.md
git commit -qam version
GITHUB_SHA=$(git rev-parse HEAD)
check="$root/scripts/reuse-development.sh"
"$check"
reject() {
    if env "$@" "$check" >/dev/null; then echo "Unexpected reuse: $*"; exit 1; fi
}
for invalid in READY=false RESULT=failure JOB=skipped JOB=failure JOB=unavailable BEFORE=unknown GITHUB_EVENT_NAME=pull_request; do
    reject "$invalid"
done
for change in dependency package firmware; do
    case $change in
        dependency) jq '.packages.dep.version="2"' package-lock.json > tmp; mv tmp package-lock.json ;;
        package) jq '.scripts={}' package.json > tmp; mv tmp package.json ;;
        firmware) echo changed > main.cpp ;;
    esac
    git add .
    git commit --amend -qm "$change"
    GITHUB_SHA=$(git rev-parse HEAD)
    reject
    fixture 0.2.0
done
