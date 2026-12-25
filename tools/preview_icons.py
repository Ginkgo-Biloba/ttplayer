import base64
from pathlib import Path
import subprocess
import sys

ROOT = Path(__file__).resolve().parent.parent
ICONS_DIR = ROOT / "assets" / "icons"
SVG_DUMP = ROOT / "build" / "Debug" / "SvgDump.exe"
OUT_DIR = ROOT / "workdir" / "svg_check"
REF_SLICED_DIR = ROOT / "workdir" / "ref_sliced"
HTML_PATH = ROOT / "workdir" / "svg_preview.html"

ORIG_MAP = {
    "file_info": "bmp_130_00.png",
    "convert": "bmp_130_01.png",
    "minimize": "bmp_130_02.png",
    "exit": "bmp_130_03.png",
    "playlist": "bmp_130_04.png",
    "mode_loop": "bmp_130_05.png",
    "find": "bmp_130_06.png",
    "equalizer": "bmp_130_07.png",
    "visual": "bmp_130_08.png",
    "lyrics": "bmp_130_09.png",
    "skin": "bmp_130_10.png",
    "alpha": "bmp_130_11.png",
    "lyric_link": "bmp_130_12.png",
    "lyric_edit": "bmp_130_13.png",
    "reload": "bmp_130_14.png",
    "options": "bmp_130_16.png",
    "tag_delete": "bmp_130_17.png",
    "delete": "bmp_130_19.png",
    "open_folder": "bmp_130_20.png",
    "online_search": "bmp_130_22.png",
    "stop": "bmp_130_24.png",
    "volume": "bmp_130_25.png",
    "prev": "bmp_130_26.png",
    "next": "bmp_130_27.png",
    "fullscreen": "bmp_130_29.png",
    "ontop": "bmp_130_34.png",
    "desktop_lyrics": "bmp_130_36.png",
    "lock": "bmp_130_40.png",
    "mute": "bmp_130_44.png",
    "open_file": "bmp_130_23.png",
    "save": "bmp_148_02.png",
    "play": "bmp_148_03.png",
    "pause": "bmp_148_04.png",
    "seek_back": "bmp_148_05.png",
    "seek_forward": "bmp_148_06.png",
    "tag_insert": "bmp_148_07.png",
    "tag_replace": "bmp_148_08.png",
    "copy": "bmp_148_11.png",
    "undo": "bmp_148_13.png",
    "redo": "bmp_148_14.png",
}

EMBEDDED_CSS = """
:root {
  color-scheme: light dark;
  --font-body: "Segoe UI", "Noto Sans", "Open Sans", BlinkMacSystemFont, "Helvetica Neue", "Liberation Sans", "DejaVu Sans", STXIHEI, "PingFang SC", "Microsoft YaHei", "Noto Sans CJK SC", sans-serif;
  --font-head: Palatino, "Palatino Linotype", "URW Palladio L", "Book Antiqua", "Liberation Serif", "Noto Serif", "Songti SC", STSong, SimSun, "Noto Serif CJK SC", serif;
  --font-mono: "Maple Mono", Consolas, "SF Mono", Menlo, "Liberation Mono", "DejaVu Sans Mono", STXIHEI, monospace;

  --c-page-bg:    light-dark(#ffffff, #161616);
  --c-panel:      light-dark(#ffffff, #1f1f1f);
  --c-page-fg:    light-dark(#222222, #e0e0e0);
  --c-heading:    light-dark(#111111, #f0f0f0);
  --c-subtle:     light-dark(#555555, #b0b0b0);
  --c-border:     light-dark(#cfcfcf, #3a3a3a);
  --c-border-mid: light-dark(#888888, #666666);
  --c-box-light:  #ffffff;
  --c-box-dark:   #1f314b;
}

*, *::before, *::after { box-sizing: border-box; margin: 0; padding: 0; }

body {
  font-family: var(--font-body);
  font-size: 15px;
  line-height: 1.65;
  color: var(--c-page-fg);
  background: var(--c-page-bg);
  max-width: 1180px;
  margin: 0 auto;
  padding: 24px 20px 64px;
}

h1 {
  font-family: var(--font-head);
  font-size: 22px;
  color: var(--c-heading);
  margin-bottom: 6px;
}

h2 {
  font-family: var(--font-head);
  font-size: 18px;
  color: var(--c-heading);
  margin: 34px 0 10px;
  padding-top: 14px;
  border-top: 1px solid var(--c-border-mid);
}

p.desc {
  color: var(--c-subtle);
  font-size: 13.5px;
  margin-bottom: 14px;
}

.grid {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(252px, 1fr));
  gap: 12px;
  padding-top: 16px;
  border-top: 1px solid var(--c-border);
}

.ref-grid {
  display: grid;
  grid-template-columns: repeat(auto-fill, minmax(110px, 1fr));
  gap: 8px;
  padding-top: 12px;
}

.card {
  background: var(--c-panel);
  border: 1px solid var(--c-border);
  padding: 10px;
  text-align: center;
}

.row {
  display: flex;
  justify-content: center;
  gap: 6px;
  margin-bottom: 8px;
}

.box {
  width: 40px;
  height: 40px;
  display: flex;
  align-items: center;
  justify-content: center;
}

.light { background: var(--c-box-light); }
.dark { background: var(--c-box-dark); }
.transparent { background: transparent; }
.pixel { image-rendering: pixelated; }

.name {
  font-family: var(--font-mono);
  font-size: 12px;
  color: var(--c-heading);
  word-break: break-all;
}

.sub {
  font-family: var(--font-mono);
  font-size: 11px;
  color: var(--c-subtle);
}
"""


def to_data_uri(path: Path, mime: str) -> str:
    b64 = base64.b64encode(path.read_bytes()).decode("ascii")
    return f"data:{mime};base64,{b64}"


def main() -> int:
    if not SVG_DUMP.exists():
        print(f"SvgDump.exe not found: {SVG_DUMP}")
        print("Please run tools\\build.cmd Debug first.")
        return 1

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    svgs = sorted(ICONS_DIR.glob("*.svg"))
    cards = []

    for svg in svgs:
        name = svg.stem
        png = OUT_DIR / f"{name}.png"
        res = subprocess.run([str(SVG_DUMP), str(svg), str(png), "64"])
        if res.returncode != 0:
            print(f"Failed to render {svg.name} (code={res.returncode})")
            return res.returncode

        png_src = to_data_uri(png, "image/png")
        svg_src = to_data_uri(svg, "image/svg+xml")

        orig_html = '<div class="box transparent"><span class="sub">-</span></div>'
        orig_file = ORIG_MAP.get(name, "")
        if orig_file and (REF_SLICED_DIR / orig_file).exists():
            orig_src = to_data_uri(REF_SLICED_DIR / orig_file, "image/png")
            orig_html = f'<div class="box transparent"><img class="pixel" src="{orig_src}" width="32" height="32" title="原版 16x16 ({orig_file})"/></div>'

        cards.append(
            f"""    <div class="card">
      <div class="row">
        <div class="box light"><img src="{png_src}" width="32" height="32" title="D2D 白底 (64px)"/></div>
        <div class="box dark"><img src="{png_src}" width="32" height="32" title="D2D 深底 (64px)"/></div>
        <div class="box transparent"><img src="{png_src}" width="32" height="32" title="D2D 透明底 (64px)"/></div>
        <div class="box transparent"><img src="{svg_src}" width="32" height="32" title="SVG 原版 (浏览器)"/></div>
        {orig_html}
      </div>
      <div class="name">{name}</div>
    </div>"""
        )

    ref_cards = []
    if REF_SLICED_DIR.exists():
        for ref_png in sorted(REF_SLICED_DIR.glob("*.png")):
            ref_src = to_data_uri(ref_png, "image/png")
            ref_cards.append(
                f"""    <div class="card">
      <div class="row">
        <div class="box transparent"><img class="pixel" src="{ref_src}" width="32" height="32" title="{ref_png.name}"/></div>
      </div>
      <div class="sub">{ref_png.stem}</div>
    </div>"""
            )

    html = f"""<!DOCTYPE html>
<html lang="zh-CN">
<head>
<meta charset="utf-8"/>
<title>TTPlayer D2D SVG 图标验收 (64x64)</title>
<style>
{EMBEDDED_CSS}
</style>
</head>
<body>
  <h1>TTPlayer 内置 SVG 图标（D2D 1.3 真实光栅化 64×64，共 {len(svgs)} 个）</h1>
  <p class="desc">每个卡片从左到右依次为：<strong>D2D 白底</strong> · <strong>D2D 深底</strong> · <strong>D2D 透明底</strong> · <strong>SVG 浏览器</strong> · <strong>原版 ttpres.dll 16×16 对照</strong></p>
  <div class="grid">
{chr(10).join(cards)}
  </div>

  <h2>原版 ttpres.dll 全量切片参考图集（共 {len(ref_cards)} 个 16×16）</h2>
  <p class="desc">提取自本机 ttpres.dll（bmp_130 菜单条、bmp_131、bmp_148 歌词工具栏、bmp_149 属性图标），已自动抠除 0xC0C0C0 背景色。</p>
  <div class="ref-grid">
{chr(10).join(ref_cards)}
  </div>
</body>
</html>
"""
    HTML_PATH.write_text(html, encoding="utf-8")
    print(f"Generated self-contained {HTML_PATH} ({len(svgs)} SVGs + {len(ref_cards)} original slices)")
    return 0


if __name__ == "__main__":
    sys.exit(main())
