# 提交插件

准备好原始插件 ZIP、作者、适用机型以及可核实的源码或发行来源。更新已收录的插件时，请写明本版变化和需要保留的数据。可以直接开收录请求，也可以按下方流程提交 PR。[请求收录插件](https://github.com/Haikure/market_plugin/issues/new?template=plugin-request.yml)

表单可上传 ZIP。单个 ZIP 超过 25 MB 时请填写下载链接。使用宿主默认图标的插件只需说明图标来源。[GitHub 附件说明](https://docs.github.com/en/get-started/writing-on-github/working-with-advanced-formatting/attaching-files)

## 打包要求

| 项目 | 要求 |
| --- | --- |
| 元数据 | ZIP 中有且仅有一个 `metadata.json`，包含稳定的 `id`、显示名称 `name`、三段版本号 `version`（`X.Y.Z`）和非空的 `main_qml` |
| 程序入口 | `main_qml` 指向包内 QML 文件。原生插件另用 `main_so` 指向 AArch64 共享库，导出 `init_plugin`，兼容 Qt 5.15.2 和 glibc 2.27 |
| 包内图标 | `icon` 可用相对于元数据的文件路径，如 `assets/icon.png`，也可用宿主 `qrc:/` 资源或指向本插件文件的 `file://` URL |
| 列表图标 | 自定义图标提供 PNG，宽高各不超过 512 像素，大小不超过 512 KiB。使用 `qrc:/images/home/home-plugin.png` 时，由维护者使用市场的默认占位图 |
| ZIP | 使用 Store 或 Deflate，压缩包最多 95 MiB，解压后最多 512 MiB，最多 4096 项。非 ASCII 文件名使用 UTF-8 编码并设置 UTF-8 标记 |

若 `metadata.json` 位于唯一的顶层目录，如 `Clock/metadata.json`，首次安装会保留目录名 `Clock/`。若元数据直接放在 ZIP 根目录，市场会按插件 ID 建目录。更新时按 ID 匹配设备上的插件，沿用原目录名和密码锁定状态。相对图标路径和包内的 `file://` 图标地址都会按实际安装位置解析。

包内仅放普通文件和目录，打包前移出宿主的 `.disabled`、`.loading`、`.locked` 标记。市场会拒绝加密、分卷、ZIP64、链接、重复路径或含 `..` 的 ZIP。

## 声明更新时要保留的数据

如果插件在安装目录内保存登录信息、设置或下载内容，请列出对应的文件或目录。维护者将这些路径写入 `catalog.json` 条目的 `preserve_paths`，原始 ZIP 可以直接收录。例如，笔里哔哩的条目声明了以下路径。

```json
{
  "preserve_paths": ["cookies.json", ".downloads/"]
}
```

- 使用相对于插件目录的路径，最多 64 项。目录末尾的 `/` 可选。填写具体路径，避开通配符、绝对路径、`..`、元数据、程序入口和宿主状态标记。
- 市场逐层合并目录，保留隐藏文件和空目录。同名文件优先采用用户已有内容，新包新增的默认文件仍会安装。普通文件优先通过硬链接保留，无法建链时复制。遇到符号链接、特殊文件或路径冲突时会中止更新。
- 保留规则随当次更新固定，最终替换前再同步一次。已安装用户可在详情页核对这些路径。卸载会删除整个插件目录。

## 维护者收录流程

确认插件来源和再分发许可，准备原始 ZIP 与列表 PNG。在仓库根目录运行收录脚本。脚本使用 Pillow 解码检查图标，并计算包大小和 SHA-256。[收录脚本](scripts/catalog.py)

```sh
python3 -m pip install Pillow
python3 scripts/catalog.py /path/to/plugin.zip \
  --icon /path/to/icon.png \
  --models YDP02X YDP03X \
  --author '插件作者' \
  --source 'https://example.org/plugin' \
  --preserve-paths config.json data/ \
  --changelog '修复小屏上按钮被遮挡的问题'
```

| 参数 | 如何填写 |
| --- | --- |
| `--update` | 用指定的 ZIP 更新已收录的插件。包内 ID 须与条目一致，版本可与当前版本相同或更高 |
| `--models`、`--icon`、`--changelog` | 常规收录时必填。机型只列实际支持的型号 |
| `--author`、`--source` | 首次收录填写作者，可附来源链接或文字说明。这两个值记录在市场目录中。更新时省略会沿用原值。显式传入 `--source ''` 可清除来源标注 |
| `--description`、`--min-penmods` | 常规收录时简介默认取自包内元数据。有最低宿主版本要求时一并填写，如 `--min-penmods 2.7.7` |
| `--preserve-paths` | 更新时省略会沿用已有声明。单独传入该选项并留空会清除声明 |
| `--date` | 新版本默认使用收录当天的上海日期。同版本刷新时沿用原日期，也可指定 `YYYY-MM-DD` |

### 使用 `--update` 更新已收录的插件

已有插件只需提供 ZIP。可以使用外部安装包，也可以指向仓库中已替换的 ZIP。

```sh
python3 scripts/catalog.py --update /path/to/plugin.zip
```

脚本根据包内 ID 匹配条目，将原始 ZIP 保存为 `plugins/<id>/<版本>.zip`，重算 SHA-256 和包大小，并把条目移到 `catalog.json` 末尾。列表图标、机型、作者、简介、更新说明和数据保留规则等资料默认沿用，需要修改时可按上表传参。同一版本可以刷新校验值。要让已安装用户收到新版提示，请递增包内版本号。

收录更高版本时，可用 `--changelog` 写入本版变化。例如：

```sh
python3 scripts/catalog.py --update /path/to/plugin.zip --changelog '修复设置无法保存的问题'
```

最后运行 `python3 scripts/catalog.py` 校验整个目录，并将 `catalog.json` 和对应的 ZIP、图标一并提交到 `main`。设备联网刷新后即可读取该次提交的目录。
