set -eu
cd "$(dirname "$0")/.."
mkdir -p workdir downloads/source downloads/universal2
stage=$(mktemp -d "$PWD/workdir/fetch.XXXXXX")
while read -r hash name url; do
  path="downloads/$name"
  if [ ! -f "$path" ]; then
    curl --fail --show-error --location --retry 2 --proto '=https' "$url" -o "$stage/download"
    echo "$hash  $stage/download" | shasum -a 256 -c -
    mv "$stage/download" "$path"
  fi
  echo "$hash  $path" | shasum -a 256 -c -
done < tools/dependencies.lock
rmdir "$stage"
