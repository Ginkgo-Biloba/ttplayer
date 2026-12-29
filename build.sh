set -eu
cd "$(dirname "$0")"
arch=${1:-arm64}
config=${2:-Release}
case "$arch" in
  arm64) ;;
  *) echo '当前只支持 arm64。' >&2; exit 1 ;;
esac
case "$config" in
  Debug|Release) ;;
  *) echo '构建配置只支持 Debug 或 Release。' >&2; exit 1 ;;
esac
mkdir -p workdir
export TMPDIR="$PWD/workdir"
build="build/$arch/$config"
prefix="$PWD/install/$arch/$config"
app="${DESTDIR:-}$prefix/TTPlayer.app"
cmake -S . -B "$build" -G Ninja -DCMAKE_BUILD_TYPE="$config" \
  -DCMAKE_OSX_ARCHITECTURES="$arch" -DCMAKE_INSTALL_PREFIX="$prefix"
cmake --build "$build"
ctest --test-dir "$build" --output-on-failure
if [ -d "$app" ]; then
  /usr/bin/osascript -l JavaScript tools/quit-installed.js "$app"
fi
cmake --install "$build"
codesign --verify --strict "$app"
