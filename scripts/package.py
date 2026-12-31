"""Package only the public plugin files. A user-supplied icon is optional."""
import json
from pathlib import Path
from urllib.parse import quote
from zipfile import ZIP_DEFLATED, ZipFile

from catalog import icon_relative_path

root = Path(__file__).resolve().parents[1]
meta = json.loads((root / "metadata.json").read_text(encoding="utf-8"))
library = root / "build/linux/arm64-v8a/release" / meta["main_so"]
with library.open("rb") as f:
    elf = f.read(20)
if not elf.startswith(b"\x7fELF\x02\x01") or elf[16:] != b"\x03\x00\xb7\x00":
    raise SystemExit("需要 ARM64 共享库")
paths = sorted(path for path in (root / "qml").iterdir()
               if path.is_file() and (path.suffix in {".qml", ".js"} or path.name == "Lucide-LICENSE.txt"))
paths.append(root / "LICENSE")
if root / meta["main_qml"] not in paths:
    raise SystemExit("找不到 QML 入口")
icon = meta.get("icon", "icon.png" if (root / "icon.png").is_file() else "")
if icon and not icon.startswith("qrc:/"):
    relative = icon_relative_path(icon, meta["id"])
    path = root / relative
    if not path.is_file():
        raise SystemExit("找不到 metadata 声明的图标文件")
    meta["icon"] = "file://" + quote(f"/userdisk/PenMods/plugins/{meta['id']}/{relative}")
    if path not in paths:
        paths.append(path)
elif not icon:
    meta.pop("icon", None)
output = root / "dist" / f"{meta['id']}-{meta['version']}.zip"
output.parent.mkdir(exist_ok=True)
with ZipFile(output, "w", ZIP_DEFLATED, compresslevel=9) as archive:
    prefix = meta["id"] + "/"
    archive.writestr(prefix + "metadata.json", json.dumps(meta, ensure_ascii=False, indent=2) + "\n")
    archive.write(library, prefix + meta["main_so"])
    for path in paths:
        archive.write(path, prefix + path.relative_to(root).as_posix())
with ZipFile(output) as archive:
    if archive.testzip():
        raise SystemExit("ZIP 校验失败")
print(output)
