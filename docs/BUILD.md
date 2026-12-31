# 构建与发布插件市场

市场本体通过 GitHub Release 分发。设备从 `main` 分支读取第三方插件目录。只收录或更新目录里的插件时，按收录流程提交目录和插件文件即可。[插件收录指南](../CONTRIBUTING.md)

## 构建 ARM64 安装包

在 Linux 上准备 xmake、Zig、Python 3.9+、ARM64 Qt 5.15.2 SDK 和主机可执行的 Qt 5 `moc`。包校验需要 GNU binutils 的 `nm`，目录校验需要 Python 的 Pillow。CI 使用 xmake 3.0.9、Zig 0.15.2。项目使用 C++17，由 xmake 静态链接 zlib v1.3.2。

将 `QT_ROOT` 设为 ARM64 Qt SDK 根目录。在仓库根目录执行以下命令。首次构建或更换工具链时重新配置。

```sh
export QT_ROOT=/path/to/arm64-qt-5.15.2
xmake f -c -y -p linux -a arm64-v8a -m release \
  --toolchain=zigcc --cross=aarch64-linux-gnu.2.27 --qt="$QT_ROOT" --ccache=n
bash package.sh
python3 scripts/verify_package.py
python3 scripts/catalog.py
```

版本来自 `metadata.json`。例如版本 `1.0.0` 生成 `dist/com.penmods.market-1.0.0.zip`。`verify_package.py` 会输出可分发的 ZIP 路径、版本与 SHA-256，并核对包内资源、AArch64 ELF、插件导出和导入符号。[市场元数据](../metadata.json) · [包校验脚本](../scripts/verify_package.py)

安装包只有 `com.penmods.market/` 一个顶层目录，含元数据、`libmarket_plugin.so`、QML、JavaScript、市场的 GPLv3 许可证、Lucide 图标许可证及市场图标。`metadata.icon` 支持包内相对路径或宿主 `qrc:/` 资源。省略该字段时默认选用根目录的 `icon.png`（如有）。打包脚本会为本地图标写入安装后的文件 URL。[打包脚本](../scripts/package.py)

## 在 GitHub Actions 构建

在 **Build and release PenMods Market** 中选择 **Run workflow**。构建成功后下载 `market-package`，解开 Actions 的外层压缩包，里面的版本化 ZIP 即为设备安装包。手动运行生成的构建产物保留 30 天。[构建工作流](https://github.com/Haikure/market_plugin/actions/workflows/build.yaml)

## 发布正式版

1. 在 `metadata.json` 填写本次版本。重写 `CHANGELOG.md`，说明自上个正式版以来用户能看到的功能、修复和兼容变化。首次发布说明安装方式和首版功能。[发布说明](../CHANGELOG.md)
2. 将版本文件和说明纳入同一发布提交，在该提交打上 `v` 加版本号的标签，例如 `v1.0.0`。先将发布提交推到 `main`，再推送该标签。
3. 推送标签会触发构建与校验。发布任务核对标签和包版本，再检查同次构建的唯一 ZIP 的文件名和 SHA-256，用 `CHANGELOG.md` 全文创建正式 Release。

手动选择标签运行工作流只会生成构建产物。发布正式版由推送标签触发。[工作流定义](../.github/workflows/build.yaml)
