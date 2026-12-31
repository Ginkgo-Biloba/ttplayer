"""仅从固定版本的简体发行包读取 PE 资源，不运行 Windows 程序。"""

import hashlib
import json
import re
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


# 从简体 RT_MENU 取标题、层次和命令号。Windows 助记键由 AppKit 接管。
def menu_items(resource):
  data = dll[4, resource]
  offset = 4

  def word():
    nonlocal offset
    value = struct.unpack_from("<H", data, offset)[0]
    offset += 2
    return value

  def read():
    items = []
    while True:
      flags = word()
      popup = flags & 16
      command = -1 if popup else word()
      start = offset
      while word():
        pass
      text = data[start:offset-2].decode("utf-16-le").split("\t")[0]
      text = re.sub(r"\(&?[a-zA-Z0-9]\)|&", "", text).strip().replace("...", "…").replace(" -> ", " → ")
      item = [command, text]
      if popup:
        item.append(read())
      items.append(item)
      if flags & 128:
        return items
  return read()


def string_item(command):
  data = dll[6, command // 16 + 1]
  for _ in range(command % 16 + 1):
    end = 2 + 2 * struct.unpack_from("<H", data)[0]
    value = data[2:end].decode("utf-16-le")
    data = data[end:]
  return value


def offline(items):
  result = []
  for item in items:
    command = item[0]
    if command in excluded:
      continue
    if not command and (not result or not result[-1][0]):
      continue
    if len(item) == 3:
      item[2] = offline(item[2])
      if not item[2]:
        continue
    result.append(item)
  if result and not result[-1][0]:
    result.pop()
  return result


# 主菜单按 Sonic 的普通窗口模式裁剪，编辑态、全屏态以后单独装配。
excluded = {32222, 157, 148, 32104, 32588, 32009, 32815, 32821, 2145, 32525, 32524, 32504, 32505, 32506, 32747, 32977}
menus = {139: offline(menu_items(139))}
for key in (138, 141, 142, 143, 144, 145, 146, 147, 150, 151, 152, 155, 156, 390):
  rows = menu_items(key)[0][2]
  if key == 142:
    rows.insert(-1, [0xb670, "手动输入…"])
  if key == 143:
    del rows[17:21]
  if key == 144:
    presets = string_item(0x8174).split("|")[1:]
    rows[2][2][:1] = [[32401+i, name] for i, name in enumerate(presets)]
    rows.insert(4, [0x7e31, string_item(0x8176).splitlines()[0]])
  if key == 145:
    del rows[6:10]
  if key == 147:
    rows[1:1] = [[32200+i, f"{i*10}%"] for i in range(1, 10)]
  if key == 152:
    # 歌曲单选和多选共用同一菜单，清空复用工具栏命令。
    items = {row[0]: row for row in rows}
    rows = [items[32501], items[32502], [0, ""], items[32531], items[32535],
            [32532, "清空列表"], [0, ""], items[32503], [0, ""], items[32508],
            [0, ""], items[32509]]
  if key == 155:
    rows = [rows[-1], [0, ""], rows[0]]
  if key == 156:
    rows = [row for row in rows if row[0] != 32518]
  menus[key] = offline(rows)

# 播放列表工具栏和主面板共用菜单 150。
assert menus[139][-1][2] == menus[150]
menus[139][-1] = [150, menus[139][-1][1]]

folder = resources / "Menus"
folder.mkdir(exist_ok=True)
with (folder / "Player.json").open("w", encoding="utf-8") as stream:
  stream.write("{\n")
  for i, (key, rows) in enumerate(menus.items()):
    if i:
      stream.write(",\n")
    stream.write(f'  "{key}": [\n    ')
    stream.write(",\n    ".join(json.dumps(row, ensure_ascii=False) for row in rows))
    stream.write("\n  ]")
  stream.write("\n}\n")
