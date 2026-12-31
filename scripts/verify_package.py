"""Validate the market release ZIP and report its path and SHA-256 for CI."""
import json
from pathlib import Path
import re
import subprocess
from tempfile import TemporaryDirectory
from urllib.parse import quote
from zipfile import BadZipFile, ZipFile

from catalog import ROOT, VERSION, icon_relative_path, inspect, require


def check_library(library):
    symbols = subprocess.check_output(["nm", "-D", "--defined-only", library], text=True)
    exports = {line.split()[-1] for line in symbols.splitlines() if " T " in line}
    for name in ("init_plugin", "attach_engine", "destroy_plugin"):
        require(name in exports, f"缺少插件导出函数 {name}")
    imports = subprocess.check_output(["nm", "-D", "-C", "--undefined-only", library], text=True)
    for symbol in ("QRunnable::create", "std::__1::"):
        require(symbol not in imports, f"不兼容的导入符号 {symbol}")
    for version in re.findall(r"@GLIBC_([0-9.]+)", imports):
        require(tuple(map(int, version.split("."))) <= (2, 27), f"需要过高的 glibc 版本 {version}")


def main():
    source = json.loads((ROOT / "metadata.json").read_text(encoding="utf-8"))
    require(source["id"] == "com.penmods.market" and VERSION.fullmatch(source["version"]),
            "市场 ID 或版本无效")
    require(source["main_qml"] == "qml/Main.qml" and source["main_so"] == "libmarket_plugin.so",
            "市场入口与构建目标不一致")
    asset = ROOT / "dist" / f"{source['id']}-{source['version']}.zip"
    # Reuse the catalog's ZIP, CRC, metadata and AArch64 ELF checks without adding an entry.
    info, packaged = inspect(asset)
    prefix = source["id"] + "/"
    files = {"metadata.json", "LICENSE", source["main_so"], source["main_qml"], "qml/MarketPage.qml",
             "qml/DiscoverySort.js", "qml/Icons.js", "qml/Lucide-LICENSE.txt"}
    files.update(p.relative_to(ROOT).as_posix() for p in (ROOT / "qml").iterdir()
                 if p.is_file() and p.suffix in {".qml", ".js"})
    icon = source.get("icon", "icon.png" if (ROOT / "icon.png").is_file() else "")
    if icon and not icon.startswith("qrc:/"):
        relative = icon_relative_path(icon, source["id"])
        files.add(relative)
        source["icon"] = "file://" + quote(f"/userdisk/PenMods/plugins/{prefix}{relative}")
    elif not icon:
        source.pop("icon", None)
    require(packaged == source, "包内元数据与源码不一致")
    with ZipFile(asset) as archive, TemporaryDirectory() as tmp:
        diff = set(archive.namelist()) ^ {prefix + name for name in files}
        require(not diff, f"安装包缺少文件或含有额外文件 {sorted(diff)}")
        require(archive.read(prefix + "LICENSE") == (ROOT / "LICENSE").read_bytes(), "包内许可证与源码不一致")
        for item in archive.infolist():
            require(item.file_size, f"安装包中有空文件 {item.filename}")
        library = Path(tmp) / source["main_so"]
        library.write_bytes(archive.read(prefix + source["main_so"]))
        check_library(library)
    print(f"asset={asset.relative_to(ROOT)}")
    print(f"sha256={info['sha256']}")
    print(f"version={source['version']}")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, TypeError, BadZipFile, subprocess.CalledProcessError) as exc:
        raise SystemExit(str(exc)) from exc
