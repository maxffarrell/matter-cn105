#!/usr/bin/env bash
# Exit zero only when the immediately preceding main push tested every board.
# The caller treats every other result (including API failures) as a full build.
set -euo pipefail
[[ $GITHUB_EVENT_NAME == push && $GITHUB_REF == refs/heads/main ]]
[[ $BEFORE =~ ^[0-9a-f]{40}$ && $GITHUB_SHA == "$(git rev-parse HEAD)" ]]
[[ $BEFORE == "$(git rev-parse HEAD^1)" ]]
changes=$(git diff --no-renames --name-status "$BEFORE" HEAD)
while IFS=$'\t' read -r status path; do
    case "$status:$path" in
        M:package.json|M:package-lock.json|M:CHANGELOG.md) ;;
        D:.changeset/*.md) [[ $path != .changeset/README.md ]] ;;
        *) exit 1 ;;
    esac
done <<< "$changes"
# Reject mode changes and any dependency, script or nested lockfile changes.
summary=$(git diff --summary "$BEFORE" HEAD -- package.json package-lock.json CHANGELOG.md)
[[ -z $summary ]]
version=$(jq -er .version package.json)
git show "$BEFORE:package.json" | jq -e --arg v "$version" '
    select(.version != $v) | .version = $v' | cmp - package.json
git show "$BEFORE:package-lock.json" | jq -e --arg v "$version" '
    .version = $v | .packages[""].version = $v' | cmp - package-lock.json

# Use the same merged-PR, version and tag checks as production publication.
plan=$(mktemp)
trap 'rm -f "$plan"' EXIT
PUBLISH=true GITHUB_OUTPUT="$plan" scripts/release-plan.sh
grep -Fxq ready=true "$plan"

api="repos/$GITHUB_REPOSITORY/actions"
run=$(gh api "$api/workflows/release.yml/runs?event=push&branch=main&head_sha=$BEFORE&per_page=1" |
    jq -er --arg sha "$BEFORE" '.workflow_runs[0] |
        select(.head_sha == $sha and .path == ".github/workflows/release.yml" and
               .event == "push" and .head_branch == "main" and
               .status == "completed" and .conclusion == "success") | .id')
[[ $run =~ ^[0-9]+$ ]]
# A successful workflow with a skipped matrix is not evidence for another reuse.
boards=$(scripts/ota-release.sh --list-boards)
gh api "$api/runs/$run/jobs?per_page=100" |
    jq -e --arg sha "$BEFORE" --argjson boards "$boards" '
        [.jobs[] | select(.head_sha == $sha and .conclusion == "success") | .name] as $passed |
        ($boards | length > 0) and
        all($boards[]; . as $b | $passed | index("Build and verify " + $b) != null)' >/dev/null
echo "Validated all development profiles in https://github.com/$GITHUB_REPOSITORY/actions/runs/$run"
