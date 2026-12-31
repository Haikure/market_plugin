#include "MarketService.h"
#include "SafeZip.h"
#include <QCoreApplication>
#include <QDir>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QQmlContext>
#include <QQmlEngine>
#include <QScreen>
#include <QTimer>
#include <QUuid>
#include <dlfcn.h>

namespace {
QPointer<market::MarketService> service;

QString modulePath() {
    Dl_info info{};
    if (!dladdr(reinterpret_cast<void*>(&modulePath), &info) || !info.dli_fname) return {};
    return QFileInfo(QFile::decodeName(info.dli_fname)).canonicalPath();
}

QString sessionId() {
    // Keep the same id if the host unloads and re-enables the market without restarting.
    auto* app = QCoreApplication::instance();
    const char* key = "com.penmods.market.session";
    if (!app->property(key).isValid()) app->setProperty(key, QUuid::createUuid().toString());
    return app->property(key).toString();
}
}

extern "C" void init_plugin() {}

extern "C" void attach_engine(QQmlEngine* engine) {
    if (!engine) return;
    auto* context = engine->rootContext();
    if (service) {
        context->setContextProperty("penMarket", service.data());
        return;
    }
    try {
        const QString module = modulePath();
        if (module.isEmpty()) throw std::runtime_error("无法定位市场共享库");
        QDir dir(module);
        const QDir parent = QFileInfo(module).dir();
        if (parent.dirName() == "versions") {
            if (!market::validMarketVersionDirectory(dir.dirName()))
                throw std::runtime_error("市场版本目录无效");
            dir = parent;
            if (!dir.cdUp()) throw std::runtime_error("无法定位市场安装目录");
        }
        const QString work = dir.absolutePath();
        const auto meta = QJsonDocument::fromJson(market::readFile(dir.filePath("metadata.json"), market::MaxPluginMetadata)).object();
        if (meta["id"] != market::MarketId || !dir.cdUp() || dir.dirName() != "plugins")
            throw std::runtime_error("无法定位市场插件目录");
        const QString plugins = dir.absolutePath();
        market::Store store(plugins, work, sessionId());
        const auto object = [context](const char* name) { return context->contextProperty(name).value<QObject*>(); };
        auto* mod = object("mod");
        auto* system = object("systemBase");
        const auto version = mod ? mod->property("version").toString() : QString();
        auto model = system ? system->property("deviceModel").toString() : QString();
        if (model != "YDP02X" && model != "YDP03X") {
            auto* screen = QGuiApplication::primaryScreen();
            model = screen ? market::deviceModelForSize(screen->size().width(), screen->size().height()) : QString();
        }
        service = new market::MarketService(store, object("pluginManager"), version, model, engine);
        service->configureRuntime(module, sessionId(), QStringLiteral(MARKET_VERSION),
                                  mod ? qMax(1, mod->property("pluginApiLevel").toInt()) : 1);
        context->setContextProperty("penMarket", service.data());
        // The host iterates its libraries during attach_engine. Defer any rescan until it returns.
        QTimer::singleShot(0, service.data(), &market::MarketService::start);
    } catch (const std::exception& e) { qWarning("PenMods Market: %s", e.what()); }
}

extern "C" void destroy_plugin() {
    delete service.data();
}
