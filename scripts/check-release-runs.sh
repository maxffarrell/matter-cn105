#!/usr/bin/env bash
# A manual draft can reuse only successful push checks for this exact main commit.
set -euo pipefail
[[ ${GITHUB_REF:?} == refs/heads/main && ${GITHUB_SHA:?} =~ ^[0-9a-f]{40}$ ]]
repo="repos/${GITHUB_REPOSITORY:?}"
if [[ $(gh api "$repo/git/ref/heads/main" --jq .object.sha) != "$GITHUB_SHA" ]]; then
    echo "main moved. Run the workflow again on the current commit." >&2
    exit 1
fi
for workflow in release.yml github-ota.yml; do
    run=$(gh api "$repo/actions/workflows/$workflow/runs?event=push&branch=main&head_sha=$GITHUB_SHA&per_page=1" \
        --jq '.workflow_runs[0]')
    if ! jq -e --arg sha "$GITHUB_SHA" --arg file ".github/workflows/$workflow" '
        .head_sha == $sha and .path == $file and .event == "push" and
        .head_branch == "main" and .status == "completed" and .conclusion == "success"
    ' <<< "$run" >/dev/null || [[ -z "$run" ]]; then
        echo "Wait for a successful $workflow push run on $GITHUB_SHA or rerun the failed checks." >&2
        exit 1
    fi
    jq -r '"Verified " + .html_url' <<< "$run"
done
