<p align="center">
  <img src="icon.png" width="80" height="80" alt="插件市场图标">
</p>

<h1 align="center">PenMods 插件市场</h1>

在有道词典笔上安装和更新 PenMods 插件。YDP02X（二代）和 YDP03X（三代）共用同一个安装包。

[下载最新正式版](https://github.com/Haikure/market_plugin/releases/latest) · [发布说明](CHANGELOG.md)

## 首次安装

1. 下载 Release 附件 `com.penmods.market-<版本>.zip`。
2. 将 ZIP 解压到已安装 PenMods 的设备的 `/userdisk/PenMods/plugins/`，确认文件路径为 `com.penmods.market/metadata.json`。
3. 重启 **YoudaoDictPen**，从 **PenMods → 插件管理器** 打开 **插件市场**。

后续可在市场内更新市场本身，重启主程序后生效。普通插件更新时，市场会保留详情页列出的数据。卸载会删除整个插件目录。

[提交或更新收录插件](CONTRIBUTING.md) · [从源码构建与发布](docs/BUILD.md) · [市场自更新机制](docs/SELF_UPDATE.md)

市场本体采用 GNU GPL 第 3 版（`GPL-3.0-only`），收录的插件遵循各自的许可。[GPLv3 全文](LICENSE) · [Lucide 图标许可](qml/Lucide-LICENSE.txt)
