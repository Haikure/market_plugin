"""收录或更新 PenMods 插件 ZIP。不传参数时只读校验整个目录。"""
import argparse
from contextlib import ExitStack
from datetime import date, datetime
import hashlib
from io import BytesIO
import json
from pathlib import Path
import re
import shutil
import stat
import struct
from tempfile import TemporaryDirectory
from urllib.parse import unquote
import zipfile
from zoneinfo import ZoneInfo

ROOT = Path(__file__).resolve().parents[1]
INDEX = ROOT / "catalog.json"
VERSION = re.compile(r"(?:0|[1-9][0-9]{0,8})(?:\.(?:0|[1-9][0-9]{0,8})){2}")
MODELS = ("YDP02X", "YDP03X")


def require(condition, message):
    if not condition:
        raise ValueError(message)


def valid_date(value):
    try:
        return date.fromisoformat(value).isoformat() == value
    except (TypeError, ValueError):
        return False


def check_icon(path):
    require(path.stat().st_size <= 512 * 1024, "图标超过 512 KiB")
    data = path.read_bytes()
    require(data.startswith(b"\x89PNG\r\n\x1a\n\0\0\0\rIHDR") and len(data) >= 24 and
            all(0 < v <= 512 for v in struct.unpack(">II", data[16:24])), "需要最大 512×512 的 PNG")
    require(data.endswith(bytes.fromhex("0000000049454e44ae426082")), "PNG 图标缺少完整的结束块")
    try:
        from PIL import Image
    except ImportError as exc:
        raise ValueError("收录图标需要 Pillow，请运行 python3 -m pip install Pillow") from exc
    try:
        with Image.open(BytesIO(data), formats=["PNG"]) as image:
            image.verify()
        with Image.open(BytesIO(data), formats=["PNG"]) as image:
            image.load()
    except (OSError, SyntaxError, ValueError) as exc:
        raise ValueError("PNG 图标已截断或损坏") from exc
    return data


def icon_relative_path(value, folder):
    if value.startswith("file://"):
        path = value.removeprefix("file://")
        if path.startswith("userdisk/"):
            path = "/" + path
        require(path.startswith("/") and
                not re.search(r'[\x00-\x20\x7f"<>\\^`{|}?#]|%(?![0-9A-Fa-f]{2})', path), "无效的包内图标 URL")
        path = unquote(path, errors="strict")
        prefix = f"/userdisk/PenMods/plugins/{folder}/"
        require(path.startswith(prefix), "包内图标必须位于本插件目录")
        value = path[len(prefix):]
    while value.startswith("./"):
        value = value[2:]
    require(0 < len(value) <= 1024 and
            not re.search(r"[\x00-\x1f\x7f-\x9f\\:*?\[\]]", value) and
            not set(value.split("/")).intersection(("", ".", "..")), "无效的包内图标相对路径")
    return value


def preserved_paths(item, metadata=None):
    values = item.get("preserve_paths", [])
    require(isinstance(values, list) and len(values) <= 64,
            "preserve_paths 必须为最多 64 项的路径数组")
    paths = []
    seen = set()
    for value in values:
        require(isinstance(value, str) and 0 < len(value) <= 1024 and
                not re.search(r"[\x00-\x1f\x7f-\x9f\\:*?\[\]]", value),
                "preserve_paths 包含无效的相对路径")
        path = value.removesuffix("/")
        parts = path.split("/")
        require(not set(parts).intersection(("", ".", "..")), "preserve_paths 包含无效的相对路径")
        key = path.casefold()
        require(parts[0].casefold() not in ("metadata.json", ".disabled", ".loading", ".locked") and key not in seen,
                "preserve_paths 不能包含重复路径、metadata.json 或宿主状态标记")
        seen.add(key)
        paths.append(path)
    if metadata is not None:
        for path in paths:
            key = path.casefold()
            for field in ("main_qml", "main_so"):
                entry = metadata.get(field, "").casefold()
                require(not entry or not (entry == key or entry.startswith(key + "/") or key.startswith(entry + "/")),
                        "保留路径不能包含插件程序入口")
    return paths


def read_package(path):
    size = path.stat().st_size
    require(22 <= size <= 95 * 1024**2, "ZIP 大小超限")
    with path.open("rb") as source:
        data = source.read(size + 1)
    require(len(data) == size, "读取期间插件包大小已更改，请重试")
    return data


def inspect(path):
    return inspect_bytes(read_package(path))


def inspect_bytes(data):
    with zipfile.ZipFile(BytesIO(data)) as z:
        infos = z.infolist()
        require(len(infos) <= 4096 and sum(f.file_size for f in infos) <= 512 * 1024**2,
                "超过 4096 个条目或解压后超过 512 MiB")
        files, names, metadata = set(), set(), []
        for f in infos:
            require(f.flag_bits & 0x0800 or f.filename.isascii(), "ZIP 文件名必须使用 UTF-8 编码")
            name = f.filename.removesuffix("/")
            parts = name.split("/")
            mode = stat.S_IFMT(f.external_attr >> 16)
            require(not mode or mode == (stat.S_IFDIR if f.is_dir() else stat.S_IFREG), "不支持链接或特殊文件")
            require(f.compress_type in (0, 8) and not (f.flag_bits & ~0x080e) and f.extract_version < 45,
                    "不支持该 ZIP 格式")
            require(len(f.filename) <= 1024 and not re.search(r"[\x00-\x1f\x7f\\:*?\[\]]", name) and
                    not set(parts).intersection(("", ".", "..")) and name.casefold() not in names,
                    f"路径无效或重复 {name}")
            names.add(name.casefold())
            if not f.is_dir():
                files.add(name)
                if parts[-1] == "metadata.json":
                    require(len(parts) <= 2 and f.file_size <= 256 * 1024, "metadata.json 位置或大小无效")
                    metadata.append(name)
        require(len(metadata) == 1, "需要唯一的 metadata.json")
        prefix = metadata[0][:-len("metadata.json")]
        require(not prefix.startswith(".") and all(f.filename.startswith(prefix) for f in infos), "顶层目录混杂")
        for f in infos:
            rel = f.filename[len(prefix):]
            require(rel.split("/")[0].lower() not in (".disabled", ".loading", ".locked"), "请移除宿主状态标记")
            require(not any("/".join(f.filename.split("/")[:i]) in files
                            for i in range(1, len(f.filename.split("/")))), "文件与目录冲突")
        meta = json.loads(z.read(metadata[0]))
        require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,126}", meta["id"]), "ID 格式无效")
        require(VERSION.fullmatch(meta["version"]), "版本应为 X.Y.Z")
        require(meta["name"].strip(), "缺少名称")
        require(isinstance(meta.get("main_qml"), str) and meta["main_qml"], "缺少 main_qml 入口")
        folder = prefix.removesuffix("/") or meta["id"]
        for field in ("main_qml", "main_so", "icon"):
            value = meta.get(field, "")
            require(isinstance(value, str), f"{field} 必须为字符串")
            if not value or (field == "icon" and value.startswith("qrc:/")):
                continue
            if field == "icon":
                value = icon_relative_path(value, folder)
            require(prefix + value in files, f"缺少 {field} 文件")
        if meta.get("main_so"):
            with z.open(prefix + meta["main_so"]) as f:
                elf = f.read(64)
            require(len(elf) == 64 and elf.startswith(b"\x7fELF\x02\x01\x01") and
                    elf[16:20] == b"\x03\x00\xb7\x00", "需要 ARM64 共享库")
        require(not z.testzip(), "CRC 错误")
    return dict(id=meta["id"], version=meta["version"], name=meta["name"], size=len(data),
                sha256=hashlib.sha256(data).hexdigest()), meta


def validate(item):
    preserved_paths(item)
    require(re.fullmatch(r"[A-Za-z0-9][A-Za-z0-9_.-]{0,126}", item["id"]) and
            VERSION.fullmatch(item["version"]), "无效的 ID 或版本")
    require(item["models"] and set(item["models"]) <= set(MODELS) and
            len(set(item["models"])) == len(item["models"]), "机型无效")
    for key in ("author", "description", "name", "changelog"):
        require(isinstance(item[key], str) and item[key].strip(), f"缺少 {key}")
    if "source" in item:
        require(isinstance(item["source"], str) and item["source"].strip(), "source 必须为非空字符串")
    if "date" in item:
        require(valid_date(item["date"]), "date 应为有效的 YYYY-MM-DD 日期")
    if "min_penmods" in item:
        require(VERSION.fullmatch(item["min_penmods"]), "最低 PenMods 版本无效")


def prepare_entry(args, entries, data):
    actual, meta = inspect_bytes(data)
    old = next((entry for entry in entries if entry["id"].lower() == actual["id"].lower()), {})
    same_version = old.get("version") == actual["version"]
    if args.update:
        require(old, f'--update 找不到已收录的插件 {actual["id"]}')
        item = {**old, **actual}
    else:
        item = actual
        for field in ("author", "source", "preserve_paths"):
            if field in old:
                item[field] = old[field]
    if old:
        require(old["id"] == item["id"], "更新请保持 ID 不变")
        newer = tuple(map(int, item["version"].split("."))) > tuple(map(int, old["version"].split(".")))
        require(newer or (args.update and same_version), "更新请递增版本，同版本刷新请使用 --update")
        entries.remove(old)
    if not same_version:
        item["date"] = datetime.now(ZoneInfo("Asia/Shanghai")).date().isoformat()
    item.setdefault("author", "")
    item["description"] = args.description or item.get("description", meta.get("description", ""))
    for field in ("date", "models", "author", "source", "changelog", "min_penmods", "preserve_paths"):
        value = getattr(args, field)
        if value is not None:
            item[field] = value
    for field in ("source", "min_penmods"):
        if item.get(field) == "":
            del item[field]
    validate(item)
    preserved_paths(item, meta)
    entries.append(item)
    return item, same_version


def publish(folder, files, before, after, allow_repack):
    # Commit the index last. If replacing an asset fails, restore any assets already replaced.
    pending_index = INDEX.with_suffix(".json.lock")
    with ExitStack() as cleanup:
        with pending_index.open("xb") as output:
            cleanup.callback(pending_index.unlink, missing_ok=True)
            require(INDEX.read_bytes() == before, "校验期间目录已更改，请重试")
            output.write(after)
        folder.mkdir(parents=True, exist_ok=True)
        with TemporaryDirectory(dir=folder) as work, ExitStack() as rollback:
            for name, data in files.items():
                dest = folder / name
                staged = Path(work) / name
                backup = Path(work) / (name + ".previous")
                if dest.exists():
                    if dest.read_bytes() == data:
                        continue
                    require(name == "icon.png" or allow_repack, "已有同版本不同内容的 ZIP")
                    shutil.copy2(dest, backup)
                staged.write_bytes(data)
                staged.replace(dest)
                if backup.exists():
                    rollback.callback(backup.replace, dest)
                else:
                    rollback.callback(dest.unlink, missing_ok=True)
            pending_index.replace(INDEX)
            cleanup.pop_all()
            rollback.pop_all()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("zip", type=Path, nargs="?")
    parser.add_argument("--update", action="store_true",
                        help="用 ZIP 刷新已收录插件的校验值，可沿用版本、图标和目录资料，条目移到末尾")
    parser.add_argument("--icon", type=Path)
    parser.add_argument("--models", nargs="+", choices=MODELS)
    parser.add_argument("--changelog")
    parser.add_argument("--date", metavar="YYYY-MM-DD", help="同版本刷新时沿用原日期，新版本默认使用当天的上海日期")
    parser.add_argument("--author", help="插件作者；首次收录必填，更新时省略则沿用已有作者")
    parser.add_argument("--source", help="插件源码或发行来源；更新时省略则沿用已有来源，留空则清除")
    parser.add_argument("--description")
    parser.add_argument("--min-penmods")
    parser.add_argument("--preserve-paths", nargs="*", metavar="PATH",
                        help="更新时保留的插件内相对路径；省略时沿用已有声明，留空则清除声明")
    args = parser.parse_args()
    if args.update and not args.zip:
        parser.error("--update 需要指定插件 ZIP")
    before = INDEX.read_bytes()
    body = before
    catalog = json.loads(body)
    require(catalog["schema_version"] == 1 and isinstance(catalog["plugins"], list), "目录格式无效")
    entries = catalog["plugins"]
    if args.zip:
        if not args.update:
            require(args.models and args.changelog and args.icon, "请指定 --models、--changelog 和 --icon")
        data = read_package(args.zip)
        item, same_version = prepare_entry(args, entries, data)
        target = ROOT / "plugins" / item["id"]
        icon = check_icon(args.icon or target / "icon.png")
        body = (json.dumps(catalog, indent=2, ensure_ascii=False) + "\n").encode()
    require(len(body) <= 2 * 1024**2, "目录超过 2 MiB")
    require(len({p["id"].lower() for p in entries}) == len(entries), "重复 ID")
    for entry in entries:
        if args.zip and entry is item:
            continue
        validate(entry)
        folder = ROOT / "plugins" / entry["id"]
        actual, meta = inspect(folder / (entry["version"] + ".zip"))
        require(actual.items() <= entry.items(), f'{entry["id"]} 的插件包与目录不一致')
        preserved_paths(entry, meta)
        check_icon(folder / "icon.png")
    if args.zip:
        files = {item["version"] + ".zip": data}
        if args.icon:
            files["icon.png"] = icon
        publish(target, files, before, body, allow_repack=args.update and same_version)
    print(f"已校验 {len(entries)} 个插件")


if __name__ == "__main__":
    try:
        main()
    except (ValueError, KeyError, OSError, TypeError, zipfile.BadZipFile) as exc:
        raise SystemExit(str(exc)) from exc
