#!/bin/sh
# Makes everything to upload in release/ (ignored by git):
#   UPLOAD-STEPS.md                  the steps, Nexus and GitHub
#   nexus/OStimDirector-<ver>.zip    the mod archive for a mod manager
#   nexus/*.txt, *.bbcode, images/   page text and menu pictures
#   github/source/                   the public source tree (last commit, without private notes and deploy script)
#   github/*.txt, *.md               repo text and release notes
# Build first (./build.sh) and commit. AUTHOR="Name" fills the license; without it the license says [author].
set -e
cd "$(dirname "$0")/.."
ver=$(sed -n 's/^project(OStimDirector VERSION \([0-9.]*\).*/\1/p' CMakeLists.txt)
[ -n "$ver" ] || { echo "no version in CMakeLists.txt"; exit 1; }
[ -f build/OStimDirector.dll ] || { echo "build/OStimDirector.dll missing: run ./build.sh"; exit 1; }
[ -z "$(git status --porcelain)" ] || { echo "commit first: github/source is made from the last commit"; exit 1; }
author=${AUTHOR:-[author]}
rm -rf release
mkdir -p release/nexus/images release/github release/tmp/mod/SKSE/Plugins release/tmp/mod/Interface

# the mod zip
cp build/OStimDirector.dll data/OStimDirector.ini release/tmp/mod/SKSE/Plugins/
cp data/Interface/OStimDirector.swf release/tmp/mod/Interface/
cp data/README-controls.md release/tmp/mod/
sed "s/\[author\]/$author/" LICENSE > release/tmp/mod/LICENSE.txt
python3 -I - "$ver" <<'EOF'
import os, sys, zipfile
ver = sys.argv[1]
with zipfile.ZipFile(f"release/nexus/OStimDirector-{ver}.zip", "w", zipfile.ZIP_DEFLATED) as z:
    for root, _, files in os.walk("release/tmp/mod"):
        for f in sorted(files):
            p = os.path.join(root, f)
            z.write(p, os.path.relpath(p, "release/tmp/mod"))
EOF

# the source tree
mkdir -p release/github/source
git archive HEAD | tar -x -C release/github/source
(cd release/github/source && rm -rf NOTES.md PLAN.md START-PROMPT.md deploy.sh mockup release-kit)
sed -i "s/\[author\]/$author/" release/github/source/LICENSE

# page text, steps
cp release-kit/nexus/* release/nexus/
cp release-kit/github/* release/github/
sed -e "s/VERSION/$ver/g" -e "s/AUTHOR_NAME/$author/" release-kit/UPLOAD-STEPS.md > release/UPLOAD-STEPS.md

# menu pictures from the native tests (the real layout code, drawn without the game)
tests/run-tests.sh release/tmp/tests >/dev/null
if command -v rsvg-convert >/dev/null; then
  for f in release/tmp/tests/pictures/*.svg; do rsvg-convert -w 1920 "$f" -o "release/nexus/images/menu-$(basename "${f%.svg}").png"; done
else
  cp release/tmp/tests/pictures/*.svg release/nexus/images/
fi
rm -rf release/tmp

echo "release/ for $ver (author: $author)"
find release -maxdepth 2 -not -path "release/github/source/*" | sort
