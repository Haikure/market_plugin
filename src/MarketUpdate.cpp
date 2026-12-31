#include "MarketService.h"
#include "Transfer.h"
#include <QDir>
#include <QQmlComponent>
#include <QQmlContext>
#include <QQmlEngine>
#include <stdexcept>

namespace market {
namespace {
bool checkPage(QQmlEngine* engine, const QUrl& url, bool instantiate) {
    if (!engine || !QFileInfo(url.toLocalFile()).isFile()) return false;
    QQmlComponent component(engine, url, QQmlComponent::PreferSynchronous);
    if (component.isReady()) {
        if (!instantiate) return true;
        std::unique_ptr<QObject> page(component.create(engine->rootContext()));
        if (page && page->inherits("QQuickItem")) return true;
    }
    qWarning().noquote() << "PenMods Market:" << component.errorString();
    return false;
}

bool checkMarketPages(QQmlEngine* engine, const QString& root, const QUrl& pageUrl, bool instantiate) {
    // The stable entry's Loader stays closed while the service is exclusive.
    return checkPage(engine, QUrl::fromLocalFile(root + "/qml/Main.qml"), instantiate) &&
           checkPage(engine, pageUrl, instantiate);
}

bool checkPagesOnDisk(QQmlEngine* host, const QString& root, const QUrl& pageUrl, bool instantiate) {
    if (!host) return false;
    // Use a fresh component cache on every attempt, including after the user repairs an import.
    QQmlEngine disk;
    disk.setImportPathList(host->importPathList());
    disk.setPluginPathList(host->pluginPathList());
    auto* context = host->rootContext();
    disk.rootContext()->setContextObject(context->contextObject());
    for (const char* name : {"penMarket", "mod", "qmlGlobal", "keyBoard"}) {
        if (auto* object = context->contextProperty(name).value<QObject*>())
            disk.rootContext()->setContextProperty(name, object);
    }
    return checkMarketPages(&disk, root, pageUrl, instantiate);
}
}

int MarketService::pendingRestartCount() const {
    int count = 0;
    const auto pending = store.pending();
    for (auto it = pending.begin(); it != pending.end(); ++it)
        if (it.key() != MarketId && !it.value()["qml_only"].toBool()) ++count;
    return count;
}

void MarketService::configureRuntime(const QString& module, const QString& session, const QString& version, int level) {
    runtimeSession = session;
    runningVersion = version;
    apiLevel = level;
    runningLibrary = QDir(store.work).relativeFilePath(module + "/libmarket_plugin.so");
    marketPage = QUrl::fromLocalFile(module + "/qml/MarketPage.qml");
    runtimeLock = std::make_unique<QLockFile>(store.work + "/.market-service.lock");
    runtimeLock->setStaleLockTime(0);
    selfPhase = "checking";
    if (!runtimeLock->tryLock(0)) {
        selfPhase = "blocked";
        error = "另一进程正在使用市场，请重启应用";
    } else selfStore.bindRunningLibrary(runningLibrary);
}

bool MarketService::resumeMarketUpdate() {
    try {
        const auto job = selfStore.journal();
        if (job.isEmpty()) return true;
        selfTarget = job["version"].toString();
        const bool published = selfStore.pointsTo(job, true);
        if (!published && !selfStore.pointsTo(job, false))
            throw std::runtime_error("市场入口与更新记录冲突，请手动恢复");
        auto* engine = qobject_cast<QQmlEngine*>(parent());
        if (job["phase"] != "restore") {
            if (!published) {
                selfFailure("上次准备未完成");
                return false;
            }
            if (selfStore.metadata(job, true)["main_so"] != runningLibrary || job["session"] == runtimeSession) {
                selfPhase = "ready";
                status = "新版已准备，等待重启";
                emit stateChanged();
                return false;
            }
            if (runningVersion == selfTarget && checkPagesOnDisk(engine, store.work, marketPage, true) &&
                checkMarketPages(engine, store.work, marketPage, true)) {
                selfStore.finish(runningLibrary, runningVersion, true);
                status = "市场更新完成";
                qInfo("PenMods Market: confirmed %s", qPrintable(runningVersion));
                return true;
            }
            selfStore.requestRestore();
        }
        const auto previous = selfStore.metadata(job, false);
        const auto library = previous["main_so"].toString();
        const bool runningPrevious = runningLibrary == library;
        const auto directory = QFileInfo(store.work + '/' + library).absolutePath();
        if (runningPrevious && previous["version"] != runningVersion)
            throw std::runtime_error("上一版市场运行版本不匹配，请检查旧版程序文件后重试撤销");
        if (!checkPagesOnDisk(engine, store.work, QUrl::fromLocalFile(directory + "/qml/MarketPage.qml"), runningPrevious))
            throw std::runtime_error("上一版市场页面验证失败，请修复旧版文件后重试撤销");
        selfStore.restore();
        // The host may have scanned the published candidate. Refresh its SO path before retiring it.
        if (job.contains("next")) rescan(Qt::AutoConnection);
        if (runningPrevious) {
            selfStore.finish(runningLibrary, runningVersion, false);
            status = "已恢复原版市场";
            return true;
        }
        selfPhase = "restart";
        status = job["phase"] == "restore" ? "已恢复原版入口，请重启应用" : "新版验证失败，已恢复原版入口，请重启";
        emit stateChanged();
    } catch (const std::exception& e) { selfFailure(QString::fromUtf8(e.what())); }
    return false;
}

void MarketService::checkRelease() {
    if (checkingRelease || exclusive()) return;
    checkingRelease = true;
    releaseStatus = "正在检查正式版";
    auto parsed = std::make_shared<QJsonObject>();
    const QUrl endpoint("https://api.github.com/repos/Haikure/market_plugin/releases/latest");
    // Fetch the expected digest directly from GitHub, including when a mirror serves the ZIP.
    auto* transfer = new Transfer(network, {}, endpoint, MaxCatalog,
        [this, parsed, epoch = refreshEpoch](const QByteArray&, const QString& failure) {
            checkingRelease = false;
            if (exclusive() || epoch != refreshEpoch) return;
            release = failure.isEmpty() ? *parsed : QJsonObject();
            releaseStatus = !failure.isEmpty() ? "正式版检查失败，请刷新重试" :
                newer(release["version"].toString(), runningVersion) ? "有新的正式版" : "已是最新版本";
            reload();
        });
    releaseRequest = transfer;
    transfer->setParent(this);
    transfer->start([parsed](const QByteArray& bytes) {
        *parsed = marketRelease(bytes);
        return !parsed->isEmpty();
    });
}

void MarketService::selfFailure(const QString& message) {
    busy = false;
    operation = {};
    progress = -1;
    speed.clear();
    selfPhase = "failed";
    try {
        const auto job = selfStore.journal();
        if (job["phase"] == "prepare" && selfStore.pointsTo(job, false))
            selfPhase = "retry";
    } catch (const std::exception&) { /* Keep the original error for manual recovery. */ }
    error = message;
    emit stateChanged();
}

void MarketService::undoMarketUpdate() {
    if (selfPhase == "prepare") {
        if (operation.cancel() && download) download->cancel();
        return;
    }
    if (selfPhase != "ready" && selfPhase != "failed" && selfPhase != "retry") return;
    auto* engine = qobject_cast<QQmlEngine*>(parent());
    auto* mod = engine ? engine->rootContext()->contextProperty("mod").value<QObject*>() : nullptr;
    if (mod && mod->property("applicationRestartPending").toBool()) return;
    try {
        selfStore.requestRestore();
        error.clear();
        selfPhase = "checking";
        start();
    } catch (const std::exception& e) { selfFailure(QString::fromUtf8(e.what())); }
}
} // namespace market
