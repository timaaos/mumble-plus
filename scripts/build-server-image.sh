#!/usr/bin/env bash
# Build the local MumblePlus server with the official Docker packaging.
set -euo pipefail
cd "$(dirname "$0")/.."
tag=${1:-mumbleplus-server:local}
target=${2:-mumble}
case "$target" in
    mumble|mumble-acme) ;;
    *) echo "Expected mumble or mumble-acme" >&2; exit 2 ;;
esac
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT

if git submodule status --recursive | grep '^-' > "$tmp/missing"; then
    echo 'Run git submodule update --init --recursive first.' >&2
    exit 1
fi
# Stage only tracked working-tree files, including submodules. Never send
# .git, build directories or untracked secrets to the Docker daemon.
git ls-files -z --recurse-submodules | while IFS= read -r -d '' file; do
    if [[ -f "$file" || -L "$file" ]]; then printf '%s\0' "$file"; fi
done | tar --null --no-recursion -T - -cf "$tmp/source.tar"

git clone --depth 1 https://github.com/mumble-voip/mumble-docker.git "$tmp/packaging"
git -C "$tmp/packaging" rev-parse HEAD
cp -R "$tmp/packaging/scripts" "$tmp/"
cp "$tmp/packaging/"*.sh "$tmp/"
cp "$tmp/packaging/supervisord.conf" "$tmp/"
# Replace only the upstream source checkout, retaining the dependency,
# runtime, entrypoint and optional ACME stages. Fail if the recipe changes.
python3 - "$tmp" <<'PY'
from pathlib import Path
import sys
root = Path(sys.argv[1])
recipe = (root / "packaging/Dockerfile").read_text()
checkout = "RUN /mumble/scripts/clone.sh " + chr(92) + "\n    && /mumble/scripts/build.sh"
if recipe.count(checkout) != 1:
    sys.exit("The upstream Dockerfile changed. Check the source checkout step.")
(root / "Dockerfile").write_text(recipe.replace(checkout, "ADD source.tar /mumble/repo/\nRUN /mumble/scripts/build.sh"))
PY
rm -rf "$tmp/packaging"
docker build --target "$target" --build-arg MUMBLE_BUILD_NUMBER=0 \
    --label "org.opencontainers.image.revision=$(git rev-parse HEAD)" \
    --label org.opencontainers.image.source=https://github.com/timaaos/mumble \
    -t "$tag" "$tmp"
