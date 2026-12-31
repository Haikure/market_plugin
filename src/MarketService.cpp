#include "MarketService.h"
#include "Preserve.h"
#include "SafeZip.h"
#include "Transfer.h"
#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QImageReader>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLockFile>
#include <QRegularExpression>
#include <QQmlEngine>
#include <QTemporaryDir>
#include <QStorageInfo>
#include <QThread>
#include <QTimer>
#include <QUuid>
#include <memory>
#include <stdexcept>

namespace market {
namespace {
// Serialize creation with cleanup, and keep each directory locked while it is in use.
class StagingDir final {
public:
    StagingDir(const Store& store, const QString& kind) : store(store) {
        QLockFile gate(store.work + "/.staging.lock");
        gate.setStaleLockTime(0);
        if (!gate.tryLock(1000)) return;
        dir = std::make_unique<QTemporaryDir>(store.work + "/" + kind + "-XXXXXX");
        if (!dir->isValid()) return;
        active = std::make_unique<QLockFile>(dir->filePath(".active"));
        active->setStaleLockTime(0);
        if (!active->tryLock(0)) dir->remove();
    }
    ~StagingDir() {
        if (!dir || dir->path().isEmpty()) return;
        QLockFile gate(QFileInfo(dir->path()).absolutePath() + "/.staging.lock");
        gate.setStaleLockTime(0);
        if (!gate.tryLock(1000)) {
            dir->setAutoRemove(false);
            return;
        }
        active.reset();
        dir->setAutoRemove(false);
        store.discardDirectory(dir->path());
    }
    bool isValid() const { return dir && dir->isValid() && active && active->isLocked(); }
    QString path() const { return dir ? dir->path() : QString(); }
    QString filePath(const QString& name) const { return dir ? dir->filePath(name) : QString(); }
private:
    Store store;
    std::unique_ptr<QTemporaryDir> dir;
    std::unique_ptr<QLockFile> active;
};

bool cleanupStaging(const Store& store) {
    const auto& work = store.work;
    QLockFile gate(work + "/.staging.lock");
    gate.setStaleLockTime(0);
    if (!gate.tryLock(1000)) return true;
    QLockFile operations(work + "/.ops.lock");
    operations.setStaleLockTime(0);
    const bool idle = operations.tryLock(0);
    static const QRegularExpression pattern(R"(\A(?:download|unpack|prepare)-[A-Za-z0-9]{6}\z)");
    const auto dirs = QDir(work).entryInfoList({"download-*", "unpack-*", "prepare-*"},
        QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    bool complete = true;
    for (const auto& dir : dirs) {
        if (!pattern.match(dir.fileName()).hasMatch()) continue;
        if (dir.fileName().startsWith("prepare-") && !idle) continue;
        const auto marker = dir.absoluteFilePath() + "/.active";
        if (QFileInfo(marker).isSymLink()) continue;
        QLockFile active(marker);
        active.setStaleLockTime(0);
        if (!active.tryLock(0)) continue;
        active.unlock(); // The creation gate prevents another owner from claiming this directory.
        if (!store.discardDirectory(dir.absoluteFilePath()) && QFileInfo::exists(dir.absoluteFilePath()))
            complete = false;
    }
    return complete;
}

// QThread::create passes std::future across Qt's libstdc++ / our libc++ boundary.
class UnpackThread final : public QThread {
public:
    explicit UnpackThread(std::function<void()> task) : task(std::move(task)) {}
    void run() override { task(); }
private:
    std::function<void()> task;
};

QString normalizedPrefix(QString text) {
    text = text.trimmed();
    while (text.endsWith('/')) text.chop(1);
    const QUrl url(text, QUrl::StrictMode);
    if (text.size() > 512 || !url.isValid() || url.scheme() != "https" || url.host().isEmpty() ||
        !url.userInfo().isEmpty() || url.hasQuery() || url.hasFragment()) return {};
    return text;
}
bool validModel(const QString& model) { return model == "YDP02X" || model == "YDP03X"; }
bool validDiscoverySort(const QString& order) {
    return order == "nameAsc" || order == "nameDesc" || order == "latest";
}
bool validIcon(const QByteArray& bytes) {
    QBuffer buffer;
    buffer.setData(bytes);
    buffer.open(QIODevice::ReadOnly);
    QImageReader reader(&buffer, "png");
    const auto size = reader.size();
    return size.isValid() && size.width() <= 512 && size.height() <= 512 && !reader.read().isNull();
}
QString rate(qint64 bytes) {
    if (bytes >= 1048576) return QString::number(bytes / 1048576., 'f', 1) + " MiB/s";
    if (bytes >= 1024) return QString::number(bytes / 1024., 'f', 1) + " KiB/s";
    return QString::number(bytes) + " B/s";
}
}

QString deviceModelForSize(int width, int height) {
    const int longer = qMax(width, height), shorter = qMin(width, height);
    if (longer == 800 && shorter == 254) return "YDP03X";
    if (longer == 320 && shorter == 170) return "YDP02X";
    return {};
}

MarketService::MarketService(Store s, QObject* manager, QString version, QString detected, QObject* parent,
                             QNetworkAccessManager* transport)
    : QObject(parent), store(std::move(s)), host(manager), penmods(version),
      network(transport ? transport : new QNetworkAccessManager(this)) {
    automaticModel = validModel(detected) ? detected : QString();
    readSettings();
    if (host) connect(host, SIGNAL(pluginListUpdated()), this, SLOT(reload()), Qt::QueuedConnection);
}

void MarketService::readSettings() {
    const auto config = QJsonDocument::fromJson(readFile(store.work + "/settings.json")).object();
    proxyEnabled = config["enabled"].toBool(true);
    const auto custom = normalizedPrefix(config["prefix"].toString());
    if (!custom.isEmpty()) prefix = custom;
    selectedModel = config["model"].toString();
    if (!validModel(selectedModel)) selectedModel.clear();
    model = selectedModel.isEmpty() ? automaticModel : selectedModel;
    const auto order = config["discovery_sort"].toString();
    sortMode = validDiscoverySort(order) ? order : QStringLiteral("nameAsc");
}

MarketService::~MarketService() {
    if (worker) worker->wait();
}

void MarketService::detectDevice(int width, int height) {
    if (exclusive()) return;
    const auto detected = deviceModelForSize(width, height);
    if (detected.isEmpty() || detected == automaticModel) return;
    automaticModel = detected;
    model = selectedModel.isEmpty() ? automaticModel : selectedModel;
    emit settingsChanged();
    reload();
}

void MarketService::installMarket(const QString& version) {
    const auto entry = release;
    const auto local = store.installed().value(MarketId);
    if (!runtimeLock || !runtimeLock->isLocked() || local.duplicate ||
        QDir(store.plugins).absoluteFilePath(local.folder) != store.work ||
        local.meta["main_so"] != runningLibrary || local.meta["version"] != runningVersion ||
        !validModel(model) || entry["version"] != version || !newer(version, runningVersion))
        return finish({}, "市场版本或安装目录不匹配，请刷新");
    try {
        selfStore.begin(entry, runtimeSession);
    } catch (const std::exception& e) {
        if (QFileInfo::exists(store.work + "/self-update/state.json")) return selfFailure(QString::fromUtf8(e.what()));
        return finish({}, QString::fromUtf8(e.what()));
    }
    prepareMarket(entry);
}

void MarketService::retryMarketUpdate() {
    if (selfPhase != "retry") return;
    try {
        const auto job = selfStore.journal();
        if (job["phase"] != "prepare" || !selfStore.pointsTo(job, false)) return;
        const auto previous = selfStore.metadata(job, false);
        if (previous["main_so"] != runningLibrary || previous["version"] != runningVersion)
            throw std::runtime_error("运行中的市场与待更新版本不匹配");
        QJsonObject entry{{"id", MarketId}, {"version", job["version"]}, {"sha256", job["digest"]},
                          {"size", job["size"]}};
        prepareMarket(entry, true);
    } catch (const std::exception& e) { selfFailure(QString::fromUtf8(e.what())); }
}

void MarketService::prepareMarket(const QJsonObject& entry, bool retry) {
    ++refreshEpoch;
    selfPhase = "prepare";
    if (catalogRequest) catalogRequest->cancel();
    if (releaseRequest) releaseRequest->cancel();
    if (iconRequest) iconRequest->cancel();
    selfTarget = entry["version"].toString();
    error.clear();
    busy = true;
    status = retry ? "正在清理上次暂存文件" : "正在下载市场";
    startOperation("正在发布市场入口");
    emit stateChanged();
    if (!retry) return downloadMarket(entry);
    background([target = store] {
        if (!cleanupStaging(target))
            throw std::runtime_error("上次暂存文件清理失败，请检查存储空间或权限");
        target.retryCleanup(true);
    }, [this, entry](const QString& failure) {
        if (operation.cancelled() || !failure.isEmpty()) return completeMarketPreparation(failure);
        status = "正在下载市场";
        downloadMarket(entry);
    });
}

void MarketService::completeMarketPreparation(const QString& failure) {
    const bool cancelled = operation.cancelled();
    operation = {};
    busy = false;
    progress = -1;
    speed.clear();
    if (cancelled) {
        selfPhase = "failed";
        undoMarketUpdate();
    } else if (!failure.isEmpty()) selfFailure(failure);
    else {
        selfPhase = "checking";
        start();
    }
}

void MarketService::downloadMarket(const QJsonObject& entry) {
    auto temp = std::make_shared<StagingDir>(store, "download");
    if (!temp->isValid()) return completeMarketPreparation("无法创建市场下载目录");
    const auto version = entry["version"].toString();
    const auto zip = temp->filePath("market.zip");
    const int size = entry["size"].toInt();
    download = new Transfer(network, proxy(), QUrl(marketAssetUrl(version)), size,
        [this, temp, entry, zip](const QByteArray&, const QString& failure) {
            download.clear();
            if (!failure.isEmpty() || operation.cancelled()) return completeMarketPreparation(failure);
            progress = -1;
            status = "正在校验并准备新版";
            emit stateChanged();
            unpack(entry, zip, [this, temp](const QString&, const QString& error) { completeMarketPreparation(error); },
                [store = selfStore, level = apiLevel, session = runtimeSession, control = operation](const QString& path) mutable {
                    control.beginCommit();
                    store.publish(path, level, session);
                });
        });
    download->setParent(this);
    download->startZip(zip, entry["sha256"].toString(), [this, size](qint64 received, qint64 bps, bool) {
        progress = qreal(received) / size;
        speed = rate(bps);
        emit stateChanged();
    });
}

void MarketService::start() {
    if (busy) return;
    if (selfPhase == "checking" || selfPhase == "migration") {
        if (!resumeMarketUpdate()) return;
        try {
            store.migrateLegacyWork(QDir::cleanPath(store.plugins + "/../market"));
            readSettings();
        } catch (const std::exception& e) {
            selfPhase = "migration";
            selfTarget.clear();
            error = QString::fromUtf8(e.what()) + "。请检查旧目录后重新启用市场";
            emit stateChanged();
            return;
        }
        error.clear();
        selfPhase.clear();
        emit settingsChanged();
        emit stateChanged();
    }
    if (exclusive() || busy) return;
    startupErrors.clear();
    store.retryCleanup();
    if (!cleanupStaging(store)) startupErrors << "中断的暂存数据清理失败，请检查存储空间或权限";
    const auto jobs = store.pending();
    for (auto it = jobs.begin(); it != jobs.end(); ++it)
        if (store.due(it.value())) queue.append(it.key());
    if (!queue.isEmpty()) nextPending();
    else if (!startupErrors.isEmpty()) finish({}, startupErrors.join(" · "));
}

bool MarketService::saveSettings(bool useProxy, QString value, const QString& device, QString order) {
    if (exclusive()) return false;
    if (order.isNull()) order = sortMode;
    const auto url = normalizedPrefix(value);
    const QJsonObject obj{{"enabled", useProxy}, {"prefix", url}, {"model", device}, {"discovery_sort", order}};
    QString failure;
    if (url.isEmpty() || (!device.isEmpty() && !validModel(device))) failure = "请输入有效的 HTTPS 代理前缀";
    else if (!validDiscoverySort(order)) failure = "请选择有效的发现页排序方式";
    else if (!saveFile(store.work + "/settings.json", QJsonDocument(obj).toJson())) failure = "无法保存设置";
    if (!failure.isEmpty()) {
        error = failure;
        emit stateChanged();
        emit notificationRequested(error, true);
        return false;
    }
    prefix = url;
    proxyEnabled = useProxy;
    selectedModel = device;
    model = selectedModel.isEmpty() ? automaticModel : selectedModel;
    sortMode = order;
    emit settingsChanged();
    reload();
    dismiss();
    return true;
}

QString MarketService::iconPath(const QJsonObject& entry) const {
    return store.work + "/icons/" + entry["sha256"].toString() + ".png";
}

void MarketService::reload() {
    if (exclusive()) return;
    auto local = store.installed();
    const auto pending = store.pending();
    QVariantList list;
    auto append = [&](const QString& id, const QJsonObject& remote) {
        const auto installed = local.take(id);
        const bool exists = !installed.folder.isEmpty();
        const auto version = installed.meta["version"].toString();
        const auto action = pending.value(id)["action"].toString();
        QVariantMap row = (remote.isEmpty() ? installed.meta : remote).toVariantMap();
        if (row["name"].toString().isEmpty()) row["name"] = id;
        row["id"] = id;
        row["date"] = (id == MarketId ? release : remote)["date"].toString();
        row["listed"] = !remote.isEmpty();
        row["installed"] = exists;
        row["localVersion"] = version;
        row["pending"] = action;
        row["qmlOnly"] = exists && qmlOnly(installed.meta);
        row["restartRequired"] = !action.isEmpty() && !pending.value(id)["qml_only"].toBool();
        const auto preserveEntry = action == "update" ? pending.value(id)["update"].toObject() : remote;
        row["preserve_paths"] = preserveEntry["preserve_paths"].toArray().toVariantList();
        row["duplicate"] = installed.duplicate;
        row["marketSelf"] = id == MarketId;
        row["compatible"] = !remote.isEmpty() && supports(remote, model, penmods);
        row["hasUpdate"] = id != MarketId && exists && newer(remote["version"].toString(), version);
        row["modelsText"] = remote["models"].toVariant().toStringList().join("  /  ");
        if (id == MarketId && exists && !runningLibrary.isEmpty()) {
            row["listed"] = true;
            row["compatible"] = validModel(model);
            row["localVersion"] = runningVersion;
            row["hasUpdate"] = newer(release["version"].toString(), runningVersion);
            row["version"] = release["version"].toString(runningVersion);
            row["changelog"] = release["changelog"].toString();
            row["size"] = release["size"].toInt();
            row["releaseStatus"] = releaseStatus;
            row["modelsText"] = "YDP02X  /  YDP03X";
        }
        QString icon;
        if (!remote.isEmpty() && QFileInfo::exists(iconPath(remote)))
            icon = QUrl::fromLocalFile(iconPath(remote)).toString();
        else if (exists) {
            const auto source = installed.meta["icon"].toString();
            if (source.startsWith("qrc:/")) icon = source;
            else {
                const QDir directory(QDir(store.plugins).absoluteFilePath(installed.folder));
                const auto relative = SafeZip::iconRelativePath(source, directory.absolutePath());
                const auto file = directory.filePath(relative);
                if (!relative.isEmpty() && QFileInfo(file).isFile())
                    icon = QUrl::fromLocalFile(file).toString();
            }
        }
        row["iconUrl"] = icon;
        list.append(row);
    };
    for (const auto& entry : catalog)
        if (entry["id"] != MarketId) append(entry["id"].toString(), entry);
    for (const auto& id : local.keys()) append(id, {});
    rows = list;
    emit entriesChanged();
}

void MarketService::refreshCatalog() {
    if (refreshing || exclusive()) return;
    if (!runningLibrary.isEmpty()) checkRelease();
    const auto path = store.work + "/catalog.json";
    if (!refreshedOnce) {
        try { catalog = parseCatalog(readFile(path)); }
        catch (const std::exception&) { catalog.clear(); }
        refreshedOnce = true;
    }
    reload();
    refreshing = true;
    catalogStatus.clear();
    emit stateChanged();
    auto parsed = std::make_shared<Catalog>();
    auto* transfer = new Transfer(network, proxy(), QStringLiteral("catalog.json"), MaxCatalog,
        [this, parsed, path, epoch = refreshEpoch](const QByteArray& bytes, const QString& failure) {
            refreshing = false;
            if (exclusive() || epoch != refreshEpoch) return;
            if (failure.isEmpty()) {
                catalog = *parsed;
                if (!saveFile(path, bytes)) catalogStatus = "目录缓存写入失败";
                reload();
                icons = catalog;
                updateIcons();
            } else catalogStatus = catalog.isEmpty() ? failure : "离线缓存";
            emit stateChanged();
        });
    catalogRequest = transfer;
    transfer->setParent(this);
    transfer->start([parsed](const QByteArray& bytes) {
        try { *parsed = parseCatalog(bytes); return true; }
        catch (const std::exception&) { return false; }
    });
}

void MarketService::updateIcons() {
    if (fetchingIcon || exclusive()) return;
    while (!icons.isEmpty()) {
        const auto entry = icons.takeFirst();
        const auto path = iconPath(entry);
        if (QFileInfo::exists(path) && validIcon(readFile(path, MaxIcon))) continue;
        fetchingIcon = true;
        auto* transfer = new Transfer(network, proxy(), resourcePath(entry, true), MaxIcon,
            [this, path, epoch = refreshEpoch](const QByteArray& data, const QString& failure) {
                fetchingIcon = false;
                if (exclusive() || epoch != refreshEpoch) return;
                if (failure.isEmpty() && saveFile(path, data)) reload();
                updateIcons();
            });
        iconRequest = transfer;
        transfer->setParent(this);
        transfer->start(validIcon);
        return;
    }
}

void MarketService::rescan(Qt::ConnectionType connection) {
    if (auto* engine = qobject_cast<QQmlEngine*>(parent())) engine->clearComponentCache();
    if (host) QMetaObject::invokeMethod(host, "requestPluginList", connection);
}

void MarketService::dismiss() {
    if (exclusive()) return;
    error.clear();
    if (!busy) status.clear();
    emit stateChanged();
}

void MarketService::finish(const QString& message, const QString& failure) {
    operation = {};
    busy = false;
    progress = -1;
    speed.clear();
    status = message;
    error = failure;
    reload();
    emit stateChanged();
    if (!failure.isEmpty() || !message.isEmpty())
        emit notificationRequested(failure.isEmpty() ? message : failure, !failure.isEmpty());
}

void MarketService::startOperation(const QString& commitStatus) {
    operation = OperationControl::start([this, commitStatus] {
        QMetaObject::invokeMethod(this, [this, commitStatus] {
            status = commitStatus;
            emit stateChanged();
        }, Qt::AutoConnection);
    });
}

void MarketService::cancelOperation() {
    if (exclusive() || !operation.cancel()) return;
    status = "正在取消";
    progress = -1;
    speed.clear();
    emit stateChanged();
    if (download) download->cancel();
}

void MarketService::background(std::function<void()> task, std::function<void(QString)> done) {
    auto failure = std::make_shared<QString>();
    worker = new UnpackThread([task, failure] {
        try { task(); }
        catch (const std::exception& e) { *failure = QString::fromUtf8(e.what()); }
    });
    worker->setParent(this);
    connect(worker, &QThread::finished, this, [this, failure, done] {
        worker->deleteLater();
        worker = nullptr;
        done(*failure);
    }, Qt::QueuedConnection);
    worker->start();
}

// Extract and preserve data off the UI thread; recheck the live target before committing.
void MarketService::unpack(const QJsonObject& entry, const QString& zip,
                           std::function<void(QString, QString)> done,
                           std::function<void(const QString&)> prepare) {
    struct Result {
        explicit Result(const Store& store) : dir(store, "unpack") {}
        StagingDir dir;
        QString path;
    };
    auto result = std::make_shared<Result>(store);
    background([result, zip, entry, prepare, control = operation] {
        if (!result->dir.isValid() || QFileInfo(zip).size() != entry["size"].toInt())
            throw std::runtime_error("暂存目录不可用或安装包大小异常");
        SafeZip archive(zip, entry["sha256"].toString(), control);
        if (entry["id"] == MarketId) {
            const QStorageInfo storage(result->dir.path());
            if (storage.isValid() && storage.bytesAvailable() >= 0 &&
                quint64(storage.bytesAvailable()) < archive.expandedSize() + 2 * MaxPluginMetadata)
                throw std::runtime_error("空间不足，无法准备市场更新");
        }
        const auto folder = archive.extract(result->dir.path(), entry["id"].toString(), entry["version"].toString());
        result->path = result->dir.filePath(folder);
        if (prepare) prepare(result->path);
    }, [result, done](const QString& failure) {
        done(result->path, failure);
    });
}

void MarketService::installPlugin(const QString& id, const QString& version) {
    if (busy || exclusive()) return;
    if (id == MarketId) return installMarket(version);
    QJsonObject entry;
    for (const auto& item : catalog)
        if (item["id"] == id && item["version"] == version) entry = item;
    const auto local = store.installed().value(id);
    if (entry.isEmpty() || !supports(entry, model, penmods) || local.duplicate || store.pending().contains(id) ||
        (!local.folder.isEmpty() && !newer(version, local.meta["version"].toString())))
        return finish({}, "版本或设备不匹配，请刷新");
    auto temp = std::make_shared<StagingDir>(store, "download");
    if (!temp->isValid()) return finish({}, "无法创建下载目录");
    const auto zip = temp->filePath("package.zip");
    const int size = entry["size"].toInt();
    busy = true;
    error.clear();
    startOperation(local.folder.isEmpty() ? "正在安装" : "正在提交更新");
    download = new Transfer(network, proxy(), resourcePath(entry, false), size,
        [this, temp, zip, local, entry](const QByteArray&, const QString& failure) {
            download.clear();
            if (operation.cancelled()) return finish("已取消");
            if (!failure.isEmpty()) return finish({}, failure);
            status = local.folder.isEmpty() ? "校验并解压" : "解压并保留用户数据";
            progress = -1;
            speed.clear();
            emit stateChanged();
            unpack(entry, zip, [this, temp, local, entry](QString path, QString failure) {
                if (operation.cancelled()) return finish("已取消");
                if (!failure.isEmpty()) return finish({}, failure);
                try {
                    if (local.folder.isEmpty()) {
                        operation.beginCommit();
                        store.install(entry, path);
                        rescan();
                        finish(host ? "已安装，正在刷新插件列表" : "已安装，请重启主程序");
                    } else {
                        const auto id = entry["id"].toString();
                        if (store.due(store.pending().value(id))) {
                            startupErrors.clear();
                            queue.append(id);
                            nextPending();
                        } else finish("已准备就绪，重启主程序后更新");
                    }
                } catch (const std::exception& e) { finish({}, QString::fromUtf8(e.what())); }
            }, [target = store, local, entry, control = operation](const QString& path) mutable {
                if (!local.folder.isEmpty()) target.schedule(local, entry, path, control);
            });
        });
    download->setParent(this);
    download->startZip(zip, entry["sha256"].toString(), [this, size](qint64 bytes, qint64 bps, bool viaProxy) {
        status = viaProxy ? "代理下载" : "直连下载";
        progress = qreal(bytes) / size;
        speed = rate(bps);
        emit stateChanged();
    });
}

void MarketService::markUninstall(const QString& id) {
    if (busy || exclusive()) return;
    try {
        store.schedule(store.installed().value(id));
        finish(store.pending().value(id)["qml_only"].toBool() ? "已标记，可确认卸载或撤销" : "已标记，重启主程序后卸载");
    } catch (const std::exception& e) { finish({}, QString::fromUtf8(e.what())); }
}

void MarketService::confirmUninstall(const QString& id) {
    if (busy || exclusive()) return;
    try {
        store.confirmUninstall(id);
        startupErrors.clear();
        error.clear();
        queue.append(id);
        nextPending();
    } catch (const std::exception& e) { finish({}, QString::fromUtf8(e.what())); }
}

void MarketService::cancelPending(const QString& id) {
    if (busy || exclusive()) return;
    try {
        const auto op = store.pending().value(id);
        const bool previous = op["qml_only"].toBool() || store.due(op);
        store.cancel(id, op);
        if (previous) rescan();
        finish("已撤销");
    } catch (const std::exception& e) { finish({}, QString::fromUtf8(e.what())); }
}

bool MarketService::isInactive(const QString& id) const {
    if (!host) return false;
    int count = 0;
    if (!QMetaObject::invokeMethod(host, "getPluginCount", Q_RETURN_ARG(int, count))) return false;
    for (int i = 0; i < count; ++i) {
        QJsonObject info;
        if (!QMetaObject::invokeMethod(host, "getPluginInfo", Q_RETURN_ARG(QJsonObject, info), Q_ARG(int, i)))
            return false;
        if (info["id"] == id && (info["enabled"].toBool(true) || info["loaded"].toBool(true))) return false;
    }
    // A host rescan can hide an already loaded library behind a .disabled flag.
    // Confirm that no file under the target is still mapped into this process.
    auto folder = store.installed().value(id).folder;
    if (folder.isEmpty()) folder = store.pending().value(id)["folder"].toString();
    return !folder.isEmpty() && directoryIsUnmapped(store.plugins + '/' + folder);
}

void MarketService::nextPending() {
    if (exclusive()) return;
    busy = true;
    operation = {};
    if (queue.isEmpty()) {
        rescan();
        finish(status, startupErrors.join(" · "));
        return;
    }
    const QString id = queue.takeFirst();
    try {
        const auto recovery = store.recover(id);
        if (recovery != Store::Recovery::None) {
            status = recovery == Store::Recovery::Cancelled ? "停用标记缺失，已撤销操作" : "已恢复上次操作";
            QTimer::singleShot(0, this, &MarketService::nextPending);
            return;
        }
    } catch (const std::exception& e) {
        startupErrors << id + " · " + QString::fromUtf8(e.what());
        QTimer::singleShot(0, this, &MarketService::nextPending);
        return;
    }
    const auto op = store.pending().value(id);
    const auto entry = op["update"].toObject();
    // A rescan observes the journal's .disabled flag without hot-unloading any SO.
    if (op["qml_only"].toBool() && host)
        QMetaObject::invokeMethod(host, "requestPluginList");
    busy = true;
    error.clear();
    QByteArray refreshToken;
    if (op["action"] == "update") {
        const bool prepared = op.contains("prepared_folder");
        if (prepared) refreshToken = QUuid::createUuid().toByteArray(QUuid::WithoutBraces);
        startOperation(prepared ? "正在应用" : "正在暂存更新");
    }
    status = operation.canCancel() ? "同步数据 · " + entry["name"].toString(id) : "正在处理 " + id;
    emit stateChanged();
    auto commit = [this, id, op, refreshToken](QString failure) {
        try {
            if (op.isEmpty() || store.pending().value(id) != op) throw std::runtime_error("待处理记录已变化");
            if (operation.cancelled()) {
                store.cancel(id, op);
                status = "已取消更新";
            } else if (id != MarketId && !isInactive(id)) {
                throw std::runtime_error("插件仍在运行，请撤销或重启主程序");
            } else if (!failure.isEmpty()) {
                store.cancel(id, op);
                startupErrors << id + " · " + failure;
                status.clear();
            } else {
                operation.beginCommit();
                store.apply(op, refreshToken);
                status = op["qml_only"].toBool() ? (op["action"] == "update" ? "已更新，无需重启" : "已卸载") : "待处理操作已完成";
            }
        } catch (const std::exception& e) {
            startupErrors << id + " · " + QString::fromUtf8(e.what());
            status.clear();
        }
        operation = {};
        QTimer::singleShot(0, this, &MarketService::nextPending);
    };
    if (id == MarketId) commit("已撤销市场自身的待办，请通过 PenMods 插件管理器手动管理");
    else if (op["action"] == "update") {
        if (!supports(entry, model, penmods)) commit("当前机型或 PenMods 版本不兼容");
        else if (id != MarketId && !isInactive(id)) commit("插件仍在运行，请撤销或重启主程序");
        else {
            try {
                if (store.staged(id).isEmpty()) {
                    unpack(entry, store.package(id), [this, id, commit](QString, QString failure) {
                        if (!failure.isEmpty()) return commit(failure);
                        queue.prepend(id);
                        QTimer::singleShot(0, this, &MarketService::nextPending);
                    }, [target = store, id, op, control = operation](const QString& path) mutable {
                        target.prepareUpdate(id, path, op, control);
                    });
                } else {
                    background([target = store, op, refreshToken, control = operation]() mutable {
                        target.refreshUpdate(op, refreshToken, control);
                    }, commit);
                }
            } catch (const std::exception& e) { commit(QString::fromUtf8(e.what())); }
        }
    } else commit({});
}
} // namespace market
