from dataclasses import dataclass
import hashlib
from pathlib import Path
import shutil
import urllib.request
import zipfile


@dataclass(frozen=True)
class BassPackage:
  name: str
  url: str
  filename: str


PACKAGES: list[BassPackage] = [
  BassPackage("bass", "https://www.un4seen.com/files/bass24.zip", "bass24.zip"),
  BassPackage("bassflac", "https://www.un4seen.com/files/bassflac24.zip", "bassflac24.zip"),
  BassPackage("bassape", "https://www.un4seen.com/files/bassape24.zip", "bassape24.zip"),
  BassPackage("bassalac", "https://www.un4seen.com/files/bassalac24.zip", "bassalac24.zip"),
  BassPackage("basswv", "https://www.un4seen.com/files/basswv24.zip", "basswv24.zip"),
  BassPackage("bassopus", "https://www.un4seen.com/files/bassopus24.zip", "bassopus24.zip"),
  BassPackage("bass_aac", "https://www.un4seen.com/files/z/2/bass_aac24.zip", "bass_aac24.zip"),
  BassPackage("basswasapi", "https://www.un4seen.com/files/basswasapi24.zip", "basswasapi24.zip"),
  BassPackage("bass_fx", "https://www.un4seen.com/files/z/0/bass_fx24.zip", "bass_fx24.zip"),
]

DOWNLOAD_DIR = Path("workdir/bass_downloads")
THIRD_PARTY_ROOT = Path(r"C:\appdata\3rdparty")
INCLUDE_DIR = THIRD_PARTY_ROOT / "x64-include" / "bass"
LIB_DIR = THIRD_PARTY_ROOT / "x64-lib"
BIN_DIR = THIRD_PARTY_ROOT / "x64-bin"
USER_AGENT = "Mozilla/5.0 (Windows NT 10.0; Win64; x64)"


def sha256_file(path: Path) -> str:
  digest = hashlib.sha256()
  with path.open("rb") as fh:
    for chunk in iter(lambda: fh.read(65536), b""):
      digest.update(chunk)
  return digest.hexdigest()


def download_package(pkg: BassPackage) -> Path:
  DOWNLOAD_DIR.mkdir(parents=True, exist_ok=True)
  target = DOWNLOAD_DIR / pkg.filename
  if target.exists() and target.stat().st_size > 0:
    print(f"[skip] {pkg.filename} 已存在")
    return target

  print(f"[download] {pkg.name} <- {pkg.url}")
  req = urllib.request.Request(pkg.url, headers={"User-Agent": USER_AGENT})
  with urllib.request.urlopen(req, timeout=60) as resp:
    data = resp.read()
  target.write_bytes(data)
  return target


def extract_x64_files(zip_path: Path, pkg_name: str) -> None:
  INCLUDE_DIR.mkdir(parents=True, exist_ok=True)
  LIB_DIR.mkdir(parents=True, exist_ok=True)
  BIN_DIR.mkdir(parents=True, exist_ok=True)

  copied_h: list[str] = []
  copied_lib: list[str] = []
  copied_dll: list[str] = []

  with zipfile.ZipFile(zip_path, "r") as zf:
    for info in zf.infolist():
      if info.is_dir():
        continue
      norm = info.filename.replace("\\", "/")
      lower = norm.lower()
      base = Path(norm).name
      base_lower = base.lower()

      # 只提取 C/C++ 头文件，跳过 Delphi/VB/C# 等其他语言目录
      if base_lower.endswith(".h") and ("/c/" in f"/{lower}" or "/" not in lower):
        if "example" in lower:
          continue
        dst = INCLUDE_DIR / base
        with zf.open(info) as src, dst.open("wb") as out:
          shutil.copyfileobj(src, out)
        copied_h.append(base)
        continue

      # 只提取 x64 的 .lib 和 .dll
      is_x64 = "/x64/" in f"/{lower}"
      if not is_x64:
        continue

      if base_lower.endswith(".lib"):
        dst = LIB_DIR / base
        with zf.open(info) as src, dst.open("wb") as out:
          shutil.copyfileobj(src, out)
        copied_lib.append(base)
      elif base_lower.endswith(".dll"):
        dst = BIN_DIR / base
        with zf.open(info) as src, dst.open("wb") as out:
          shutil.copyfileobj(src, out)
        copied_dll.append(base)

  print(
    f"[extract] {pkg_name}: "
    f"h={copied_h} lib={copied_lib} dll={copied_dll}"
  )


def main() -> None:
  for pkg in PACKAGES:
    zip_path = download_package(pkg)
    digest = sha256_file(zip_path)
    print(f"[sha256] {pkg.filename} = {digest}")
    extract_x64_files(zip_path, pkg.name)
  print("全部完成。")


if __name__ == "__main__":
  main()
