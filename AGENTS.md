# PenMods 插件市场维护约定

本仓库交付两类内容。市场本体的版本由 `metadata.json` 定义，通过 GitHub Release 分发。词典笔从 GitHub Raw 读取 `main` 分支上的 `catalog.json` 和 `plugins/`。面向用户的安装与操作说明见 [README](README.md)。

## 宿主入口与界面

- 保持市场 ID `com.penmods.market`、元数据声明的 `qml/Main.qml` 和 `libmarket_plugin.so` 与包内文件一致。
- `src/Plugin.cpp` 导出 `init_plugin`、`attach_engine` 和 `destroy_plugin`。引擎就绪后，`attach_engine` 将 `MarketService` 暴露为 `penMarket`，并启动后台待办处理。用户无需先打开市场页面。
- 修改 C++ 属性、信号和方法时，同步检查 Qt Quick 中的调用。修改布局时检查 YDP02X（320×170）和 YDP03X（800×254）两种尺寸。

## 目录与插件包

- `src/Transfer.cpp` 从 `main` 获取目录、图标和插件包。`src/Catalog.cpp` 与 `scripts/catalog.py` 对目录字段、版本、机型和下载校验的处理须一致。保持 `schema_version` 为 `1`、ID 稳定，版本使用 `X.Y.Z`。
- 收录时按指南一并更新 `catalog.json` 和 `plugins/<id>/` 内的 ZIP、PNG。已有条目可用 `--update ZIP` 刷新校验值并移到目录末尾。保留原始 ZIP。[收录流程](CONTRIBUTING.md)
- 若 `metadata.icon` 为 `qrc:/images/home/home-plugin.png`，列表沿用市场默认占位图标。仓库所需的 `icon.png` 应复用 `qml/Badge.qml`、`qml/Ink.qml` 和 `qml/Icons.js` 中 `plugin` 图案的颜色与留白。
- `src/SafeZip.cpp` 负责 ZIP 解压与校验。每个插件包必须包含有效的 `main_qml`。`src/Preserve.cpp` 负责 `preserve_paths`，`src/Store.cpp` 管理安装、替换与待办。

## 更新与卸载

| 情况 | 必须保持的行为 |
| --- | --- |
| 新旧版本都无 `main_so` | 立即更新。替换前确认旧插件已停止加载，并同步本次声明的数据 |
| 纯 QML 卸载 | 先标记，等待用户确认后删除。确认前可撤销，重启后仍等待确认 |
| 更新涉及 SO 或卸载含 SO 的插件 | 重启主程序前可撤销。执行前确认旧插件已停止加载，更新还要同步等待期间的数据变化 |
| 市场自更新 | 从 GitHub 正式 Release 获取包，由 `src/SelfUpdate.cpp` 负责提交、撤销和中断恢复。页面和服务都要在独占期间阻止普通操作，直到新版确认或完成撤销 |

普通更新先在市场工作目录解压和合并数据，再把准备好的目录保存到 `ops/<插件ID的哈希>/new/` 并记录待办。发布停用标记后，由宿主扫描目标状态。处理待办时须核对目标的启用、加载和进程映射状态。同步声明的数据后再替换目录，失败时保留或恢复旧目录。

`qml/Main.qml` 是自更新的固定入口，会依据已加载服务定位 `qml/MarketPage.qml`。修改前须核对已安装首版与后续包的入口协议。市场安装根目录保存设置、缓存和 `ops/` 待办。自更新将程序资源放入 `versions/X.Y.Z/`，通过根目录的 `metadata.json` 发布入口。打包时排除运行数据、更新记录与历史版本目录。

## 构建与校验

任何时候都应尽量减少测试，默认省略。已有校验结果可直接复用。确需验证具体改动时，只运行覆盖该改动的最小检查。

1. 在 Linux 上准备 xmake、Zig、Python 3.9+、ARM64 Qt 5.15.2 SDK 和主机 Qt 5 的 `moc`。CI 使用 xmake 3.0.9、Zig 0.15.2。`xmake.lua` 使用 C++17，静态链接 zlib v1.3.2。首次配置和更换工具链时按构建指南设置 `QT_ROOT`。[配置命令](docs/BUILD.md#构建-arm64-安装包)
2. 运行 `bash package.sh` 构建 `market_plugin`。`scripts/package.py` 将 `build/linux/arm64-v8a/release/libmarket_plugin.so`、元数据、QML、JS、市场的 GPLv3 许可证、Lucide 图标许可证和可选图标打入 `dist/com.penmods.market-<版本>.zip`。图标可用相对路径，省略时默认选用根目录的 `icon.png`。包内只有 `com.penmods.market/` 一个顶层目录。调整布局或文件名时同步维护校验脚本和工作流。
3. 打包后运行 `python3 scripts/verify_package.py`，用 GNU binutils 的 `nm` 检查共享库接口。安装 Pillow 后运行 `python3 scripts/catalog.py`，只读校验目录及其引用的 ZIP 和 PNG。
4. 修改 CI 或脚本后运行 `actionlint .github/workflows/build.yaml`、`bash -n package.sh` 和 `git diff --check`。清理时只处理本次生成的 `build/`、`dist/` 和 `.xmake/` 内容。保留本地 `tests/`、仓库中的 `plugins/` 和 `catalog.json`。

## 发布说明与标签

- `CHANGELOG.md` 全文会成为本次 Release 的正文。每次发布都重写整个文件，按本次版本说明从上一个已发布标签到发布提交的完整用户变化。首版写安装方法和主要功能。
- 即使新标签尚未创建，也按正式版撰写。保留本次最终交付的功能、修复和必要的兼容变化，略去开发流水账、临时计划、旧版历史和插件目录变动。
- `.github/workflows/build.yaml` 在手动运行或推送不含斜杠的标签时构建、校验并上传 `market-package`，保留 30 天。手动选择标签只构建，发布 GitHub Release 由推送标签触发。
- 标签必须等于 `v` 加 `metadata.json` 版本，且指向已包含版本文件及非空 `CHANGELOG.md` 的提交。发布任务核对标签与已校验的包版本，下载同次构建的唯一 ZIP，复核文件名和 SHA-256。工作流使用 `body_path: CHANGELOG.md` 并关闭自动生成发布说明。
