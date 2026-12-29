"""仅从固定版本的简体发行包读取 PE 资源，不运行 Windows 程序。"""

import hashlib
from pathlib import Path
import struct

root = Path(__file__).resolve().parents[1]
release = root.parent / "TTPlayerRebuild-2026.11.28"
resources = root / "resources"


def read_resources(name, digest):
  data = (release / name).read_bytes()
  if hashlib.sha256(data).hexdigest() != digest:
    raise ValueError(f"发行文件校验失败：{name}")

  def u32(offset):
    return struct.unpack_from("<I", data, offset)[0]

  def u16(offset):
    return struct.unpack_from("<H", data, offset)[0]

  pe = u32(60)
  sections = [pe + 24 + u16(pe + 20) + 40 * i for i in range(u16(pe + 6))]

  def address(rva):
    for section in sections:
      delta = rva - u32(section + 12)
      if 0 <= delta < u32(section + 16):
        return u32(section + 20) + delta
    raise ValueError(rva)

  base = address(u32(pe + 24 + 112))

  def entries(offset):
    p = base + (offset & 0x7fffffff)
    for i in range(u16(p + 12) + u16(p + 14)):
      key = u32(p + 16 + 8 * i)
      if key >= 2**31:
        s = base + (key & 0x7fffffff)
        key = data[s + 2:s + 2 + 2 * u16(s)].decode("utf-16le")
      yield key, u32(p + 20 + 8 * i)

  result = {}
  for kind, directory in entries(0):
    for key, languages in entries(directory):
      item = base + next(entries(languages))[1]
      start = address(u32(item))
      result[kind, key] = data[start:start + u32(item + 4)]
  return result


dll = read_resources("ttpres.dll", "e28227e78dc45e2f55d5f5f6d0b4300e48208bdacf0840fc9cb637610394ed86")
exe = read_resources("TTPlayerRebuild.exe", "dcb4403c669ed7d011a823438c89d2ddd7a1c3133f196d6fa034cb9dfd395e48")

skin = resources / "Skin"
icons = resources / "Icons"
skin.mkdir(parents=True, exist_ok=True)
icons.mkdir(parents=True, exist_ok=True)
(skin / "Default.skn").write_bytes(dll["ZIP", "<DEFAULT_SKIN>"])

# DIB 表补齐 BMP 文件头，保留原图像数据和命令编号。
for key in (130, 131, 148):
  dib = dll[2, key]
  bits = struct.unpack_from("<H", dib, 14)[0]
  count = struct.unpack_from("<I", dib, 32)[0] or (2**bits if bits <= 8 else 0)
  offset = 14 + struct.unpack_from("<I", dib)[0] + count * 4
  header = struct.pack("<2sIII", b"BM", 14 + len(dib), 0, offset)
  (icons / f"Menu{key}.bmp").write_bytes(header + dib)
  (icons / f"Menu{key}.toolbar").write_bytes(dll[241, key])

# 将应用图标目录中的资源编号还原为 ICO 偏移。
group = exe[14, 128]
count = struct.unpack_from("<H", group, 4)[0]
directory = bytearray(group[:6])
pixels = bytearray()
for i in range(count):
  entry = group[6 + i * 14:20 + i * 14]
  directory += entry[:12] + struct.pack("<I", 6 + count * 16 + len(pixels))
  pixels += exe[3, struct.unpack_from("<H", entry, 12)[0]]
(icons / "TTPlayer.ico").write_bytes(directory + pixels)
