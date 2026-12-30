#!/bin/sh
# Packs the last commit into a source package for COPR: packaging/make_srpm.sh [folder]
set -e
to=$(realpath "${1:-.}")
cd "$(dirname "$0")/.."
version=$(sed -n 's/^Version: *//p' packaging/scrapbook.spec)
grep -q "VERSION $version " CMakeLists.txt || { echo "CMakeLists.txt has another version than the spec ($version)"; exit 1; }
[ -z "$(git status --porcelain)" ] || echo "Note: changes that are not committed are left out."
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
git archive --prefix="scrapbook-$version/" -o "$work/scrapbook-$version.tar.gz" HEAD
git show HEAD:packaging/scrapbook.spec > "$work/scrapbook.spec"
rpmbuild -bs --define "_sourcedir $work" --define "_srcrpmdir $to" "$work/scrapbook.spec"
