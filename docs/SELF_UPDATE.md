# 插件市场自更新机制

首次安装 `1.0.0` 时，宿主从市场安装根目录加载 `libmarket_plugin.so`。后续有更高的正式版本时，市场将新版程序放入 `versions/X.Y.Z/`，其中 `X.Y.Z` 为目标版本号。

市场通过替换根目录的 `metadata.json` 指定宿主下次加载的共享库。当前进程继续运行更新前的版本，直到宿主重启。新进程确认候选库和页面都可用后，自更新才算完成。`self-update/state.json` 保存中断恢复所需的信息。

## 固定入口与版本目录

下列路径均相对于市场安装根目录 `/userdisk/PenMods/plugins/com.penmods.market/`。

| 路径 | 作用 |
| --- | --- |
| `metadata.json` | 宿主读取的入口描述。`main_qml` 始终为 `qml/Main.qml`。`main_so` 从首装的 `libmarket_plugin.so` 切换为 `versions/X.Y.Z/libmarket_plugin.so`。 |
| `qml/Main.qml` | 首装时部署的固定入口。它通过 `penMarket.marketPage` 加载与当前共享库配套的页面，在自更新独占期间显示更新状态。 |
| `versions/X.Y.Z/` | 存放已解包的候选程序，包括共享库、`qml/MarketPage.qml` 和资源。`.market-generation` 记录版本号、ZIP 的 SHA-256、文件清单摘要和总字节数。 |
| `self-update/state.json` | 持久化事务日志。保存目标版本、包大小和摘要、宿主会话、阶段，以及切换前后的入口描述。 |
| `settings.json`、`catalog.json`、`icons/`、`ops/` | 市场设置、目录缓存、图标缓存及普通插件待办。各版本共用这些根目录数据。 |

`attach_engine()` 用 `dladdr` 定位实际加载的共享库。库位于版本目录时，它向上找到安装根目录，用于访问设置和事务日志。服务将库所在目录的 `qml/MarketPage.qml` 暴露为 `marketPage`，将编译时的 `MARKET_VERSION` 作为运行版本。因此，即使根入口已切换，旧服务也能定位自己的页面。会话 ID 保存在 `QCoreApplication` 上，同一宿主进程内停用再启用插件仍沿用原 ID。[宿主入口](../src/Plugin.cpp) · [运行路径与会话](../src/MarketUpdate.cpp) · [固定 QML 入口](../qml/Main.qml)

## 发现正式版与校验安装包

刷新目录时，`checkRelease()` 另行直连 GitHub 的 `/repos/Haikure/market_plugin/releases/latest`。市场详情取这个响应中的版本、发布说明和附件信息。解析器要求正式 Release 使用 `vX.Y.Z` 标签，并且恰有一个匹配的 `com.penmods.market-X.Y.Z.zip` 附件。它核对附件下载 URL、大小范围和 `sha256:` 摘要。ZIP 下载可以经过配置的代理，预期摘要取自直连响应。[Release 解析](../src/SelfUpdate.cpp) · [版本检查](../src/MarketUpdate.cpp) · [下载实现](../src/Transfer.cpp)

`installPlugin()` 遇到 `com.penmods.market` 时转入 `installMarket()`。开始前，服务核对市场实例锁 `.market-service.lock`、插件 ID 唯一性、机型、安装目录，以及磁盘入口与运行库的路径和版本。请求版本必须匹配已查到的正式版，且高于运行版本。下载后核对包大小和 SHA-256，由 `SafeZip` 在暂存目录解包并检查插件 ID、版本和入口文件。[市场更新调度](../src/MarketService.cpp) · [包校验与解压](../src/SafeZip.cpp)

## 从准备到发布入口

1. **先记下旧入口。** `SelfUpdate::begin()` 将 `phase = prepare` 写入日志。`previous` 是根 `metadata.json` 原始字节的 Base64 编码，`previous_so_sha256` 用于撤销时核验旧库。后续 `pointsTo()` 按原始字节比对入口，即使只改了 JSON 排版也会影响恢复判断。
2. **验证入口协议。** 解包后，`publish()` 要求候选包声明 `main_qml = qml/Main.qml`、`main_so = libmarket_plugin.so`，且 `min_api_level` 在宿主支持范围内。包内 `qml/Main.qml` 必须与设备根目录的固定入口**逐字节相同**，并随包提供 `qml/MarketPage.qml`。后续版本的页面改动应放在版本目录内。修改固定入口会导致已有安装拒绝该包。
3. **准备候选目录。** 服务为解包目录生成清单，检查资源路径、文件内容与大小，写入 `.market-generation`。若同版本目录已存在，先核对目录内容与标记。已记录的 ZIP 摘要与本次不符时，更新报错并保留原目录。完整且有有效标记的目录可复用。内容相符但不完整的目录须确认当前进程没有映射后才能移出并替换。
4. **最后切换入口。** 服务生成新版入口描述，将 `main_so` 指向版本目录，并将包内图标路径改写为该版本下的文件 URL。先将新版描述的原始字节以 Base64 写入 `next`，持久化 `phase = publish` 和本次会话，再把候选目录就位并同步 `versions/`。再次确认根入口仍匹配 `previous` 后，才原子替换根 `metadata.json`。日志与入口各自用 `QSaveFile` 提交，写入时同步文件，提交后同步父目录。这一顺序使恢复逻辑能区分“准备发布”和“入口已经切换”。[提交与同步实现](../src/SelfUpdate.cpp)

下载和解包期间可以取消。`OperationControl::beginCommit()` 在进入 `publish()` 前关闭取消窗口。入口发布成功后，重启前的撤销走下一节的恢复流程。整个事务期间，非空的 `selfPhase` 使服务拒绝普通操作，固定入口也会关闭普通页面的 Loader。[取消与提交的互斥](../src/OperationControl.h) · [服务独占条件](../src/MarketService.h)

## 重启确认与中断恢复

宿主调用 `attach_engine()` 后，服务在下一轮事件循环执行 `start()`，先恢复市场事务，再处理普通插件待办。恢复发生在打开市场页面之前。`phase` 是日志中的持久状态，`selfPhase` 是服务根据日志、根入口和实际运行库计算出的界面状态。[启动顺序](../src/Plugin.cpp) · [恢复分支](../src/MarketUpdate.cpp)

| 日志与运行现场 | 服务行为 |
| --- | --- |
| `prepare`，根入口匹配 `previous` | 进入 `retry`。重试时核对仍在运行旧版，清理暂存，再按日志中原定的版本、大小和摘要下载。也可撤销。 |
| `publish`，根入口仍匹配 `previous` | 说明中断发生在写入发布日志之后、切换入口之前。服务进入 `failed`，可通过撤销核验旧版并收尾。 |
| `publish`，根入口匹配 `next`，仍在发布时的会话或尚未加载候选库 | 进入 `ready`，等待宿主重启。宿主开始重启前可请求撤销。 |
| `publish`，根入口匹配 `next`，新会话已加载候选库 | 核对运行版本，先用新的 QML 引擎从磁盘实例化固定入口与市场页面，再用宿主引擎实例化两者。全部成功才调用 `finish(..., true)`。版本或页面验证失败时写入 `restore`。 |
| `restore` | 验证旧页面和旧库摘要后，用 `previous` 的原始字节恢复根入口。日志含 `next` 时请求宿主重扫。若旧库已在运行，可当场结束撤销。若仍运行候选库，则进入 `restart`，下次启动旧库后收尾。 |
| 日志损坏，或根入口与两份记录均不匹配 | 报错并保留现场，等待人工恢复。 |

自动回退依赖市场服务能运行到 `resumeMarketUpdate()`。若宿主连候选 SO 都无法加载，服务便无法执行上述页面验证和恢复逻辑。

## 确认后的清理

`finish()` 再次核对根入口、实际运行库和运行版本。确认新版后保留当前版本及直接上一版，检查更早的版本目录。撤销时只检查事务记录中的候选版本。可清理的目录必须通过标记、文件清单和字节数校验，并且在 `/proc/self/maps` 中没有映射。符合条件的目录先移至根目录下的 `done-<UUID>`，同步目录后交由 `Store::retryCleanup()` 回收。最后再次核对入口，删除 `self-update/state.json` 并同步日志目录。[版本收尾](../src/SelfUpdate.cpp) · [映射检查与延迟清理](../src/Store.cpp)
