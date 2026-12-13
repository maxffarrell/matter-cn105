#!/usr/bin/env bash
# Only a merged Version Packages PR in this repository may initiate publication.
set -euo pipefail
[[ $GITHUB_REF == refs/heads/main ]]
repo="repos/$GITHUB_REPOSITORY"
version=$(scripts/ota-release.sh --print-version)
tag=v$version
echo "tag=$tag" >> "$GITHUB_OUTPUT"
echo "boards=$(scripts/ota-release.sh --list-boards)" >> "$GITHUB_OUTPUT"
if [[ $PUBLISH == true ]]; then
    prs=$(gh api "$repo/commits/$GITHUB_SHA/pulls")
    if ! jq -e --arg sha "$GITHUB_SHA" --arg repo "$GITHUB_REPOSITORY" '
        any(.[]; .merged_at and .merge_commit_sha == $sha and .base.ref == "main" and
            .head.repo.full_name == $repo and .head.ref == "changeset-release/main" and
            .title == "Version Packages")' <<<"$prs" >/dev/null; then
        echo "No matching Version Packages merge"
        [[ $GITHUB_EVENT_NAME == push ]]
        exit
    fi
    grep -Fxq "## $version" CHANGELOG.md
    latest=$(gh release view --json tagName --jq .tagName)
    [[ $latest =~ ^v([0-9]+)\.([0-9]+)\.([0-9]+)$ ]]
    prior=$((10#${BASH_REMATCH[1]}*1000000 + 10#${BASH_REMATCH[2]}*1000 + 10#${BASH_REMATCH[3]}))
    (( $(scripts/ota-release.sh --print-software-version) > prior ))
    refs=$(gh api "$repo/git/matching-refs/tags/$tag" --jq '.[].ref')
    if grep -Fxq "refs/tags/$tag" <<<"$refs"; then exit 1; fi
fi
echo "ready=true" >> "$GITHUB_OUTPUT"
