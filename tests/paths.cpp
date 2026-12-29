#include "AppPaths.hpp"
#include <unistd.h>
#include <fstream>
#include <string>

int main(int argc, char **argv) {
  if (argc != 2) return 1;
  namespace fs = std::filesystem;
  auto pattern = (fs::path(argv[1]) / "paths.XXXXXX").string();
  if (!mkdtemp(pattern.data())) return 2;
  const fs::path root(pattern);
  const auto app = root / "目录 含空格" / "TTPlayer.app";
  fs::create_directories(app);
  const auto support = root / "support";
  const auto caches = root / "caches";
  const auto resolve = [&] { return AppPaths::resolve(app, support, caches); };

  const auto standard = resolve();
  if (standard.portable || standard.data != support / "TTPlayer" ||
      standard.cache != caches / "TTPlayer") return 3;

  const auto marker = app.parent_path() / "Portable.ini";
  std::ofstream(marker) << "marker";
  const auto portable = resolve();
  if (!portable.portable || portable.data != app.parent_path() ||
      portable.cache != app.parent_path() / "Cache") return 4;
  if (fs::exists(support) || fs::exists(caches) || fs::exists(portable.cache)) return 5;
  if (fs::file_size(marker) != 6) return 6;
  fs::remove(marker);
  if (resolve().portable) return 7;
  fs::create_directory(marker);
  try {
    resolve();
    return 8;
  } catch (const fs::filesystem_error &error) {
    if (error.path1() != marker) return 9;
  }
  fs::remove_all(root);
}
