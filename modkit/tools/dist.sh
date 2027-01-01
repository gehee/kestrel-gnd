#!/usr/bin/env bash
# fpvOS ModKit: adds a release to a mod repository's "dist" branch. Used by the release workflow
# (.github/workflows/mod-release.yml); an author never runs it by hand.
#
#   dist.sh <remote> <work folder> <entry.json> <fpvos-mod.zip> [--push]
#
#   <remote>       the mod's repository, as git takes it (a URL, or a folder in tests)
#   <work folder>  where the branch is checked out; made again from nothing each time
#   --push         also commits and pushes. Without it: only looks whether the release can go in
#
# "dist" is an orphan branch: index.json, and for each release vX.Y.Z/fpvos-mod.zip and
# vX.Y.Z/fpvos-mod.json. It is made here when the repository has none. A version is never written
# twice (pack.mjs --index refuses), and the push never forces: when somebody else's release got
# there first, the branch is fetched again and this release is added after it.
#
# It ends with 0 when done, 1 when the release cannot go in or the push did not get through.
set -euo pipefail
if [ $# -lt 4 ] || [ $# -gt 5 ] || { [ $# -eq 5 ] && [ "$5" != --push ]; }; then
    echo "usage: dist.sh <remote> <work folder> <entry.json> <fpvos-mod.zip> [--push]" >&2
    exit 2
fi
remote=$1 dir=$2 entry=$3 zip=$4 push=${5:-}
here=$(cd "$(dirname "$0")" && pwd)

for try in 1 2 3; do
    rm -rf "$dir"
    found=0
    git ls-remote --exit-code "$remote" refs/heads/dist >/dev/null 2>&1 || found=$?
    if [ "$found" = 0 ]; then
        git clone --quiet --depth 1 --single-branch --branch dist "$remote" "$dir"
    elif [ "$found" = 2 ]; then
        echo "dist.sh: the repository has no dist branch yet: it is made now"
        git init --quiet --initial-branch=dist "$dir"
        git -C "$dir" remote add origin "$remote"
    else
        echo "dist.sh: the repository could not be read (git ls-remote ended with $found)" >&2
        exit 1
    fi
    node "$here/pack.mjs" --index "$dir" --entry "$entry" --zip "$zip"
    [ "$push" = --push ] || exit 0

    # (the tag is one pack.mjs just took: v and three numbers)
    tag=$(node -e 'process.stdout.write(JSON.parse(require("fs").readFileSync(process.argv[1], "utf8")).tag)' "$entry")
    git -C "$dir" add -- index.json "$tag"
    git -C "$dir" -c user.name='github-actions[bot]' -c user.email='41898282+github-actions[bot]@users.noreply.github.com' \
        commit --quiet -m "Release $tag"
    if git -C "$dir" push --quiet origin HEAD:refs/heads/dist; then
        echo "dist.sh: $tag is on the dist branch"
        exit 0
    fi
    echo "dist.sh: the push was not taken (try $try of 3): the branch is fetched again"
    sleep $((try * 3))
done
echo "dist.sh: the dist branch could not be written" >&2
exit 1
