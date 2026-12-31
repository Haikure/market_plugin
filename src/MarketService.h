#pragma once

#include "Store.h"
#include "SelfUpdate.h"
#include <QLockFile>
#include <QUrl>
#include <QNetworkAccessManager>
#include <QPointer>
#include <QVariantList>
#include <functional>

class QThread;

namespace market {
class Transfer;
QString deviceModelForSize(int width, int height);

class MarketService final : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString selfPhase READ marketUpdatePhase NOTIFY stateChanged)
    Q_PROPERTY(QUrl marketPage MEMBER marketPage CONSTANT)
    Q_PROPERTY(QString selfTarget READ targetVersion NOTIFY stateChanged)
    Q_PROPERTY(QVariantList entries READ entries NOTIFY entriesChanged)
    Q_PROPERTY(bool catalogBusy MEMBER refreshing NOTIFY stateChanged)
    Q_PROPERTY(QString catalogStatus MEMBER catalogStatus NOTIFY stateChanged)
    Q_PROPERTY(bool busy MEMBER busy NOTIFY stateChanged)
    Q_PROPERTY(bool canCancel READ canCancel NOTIFY stateChanged)
    Q_PROPERTY(QString status MEMBER status NOTIFY stateChanged)
    Q_PROPERTY(QString error MEMBER error NOTIFY stateChanged)
    Q_PROPERTY(qreal progress MEMBER progress NOTIFY stateChanged)
    Q_PROPERTY(QString downloadSpeed MEMBER speed NOTIFY stateChanged)
    Q_PROPERTY(QString deviceModel MEMBER model NOTIFY settingsChanged)
    Q_PROPERTY(QString detectedModel READ detectedModel NOTIFY settingsChanged)
    Q_PROPERTY(QString modelOverride READ modelOverride NOTIFY settingsChanged)
    Q_PROPERTY(bool proxyEnabled MEMBER proxyEnabled NOTIFY settingsChanged)
    Q_PROPERTY(QString proxyPrefix MEMBER prefix NOTIFY settingsChanged)
    Q_PROPERTY(QString discoverySort READ discoverySort NOTIFY settingsChanged)

public:
    MarketService(Store store, QObject* host, QString version, QString detected, QObject* parent,
                  QNetworkAccessManager* network = nullptr);
    ~MarketService() override;
    QString marketUpdatePhase() const { return selfPhase; }
    QString targetVersion() const { return selfTarget; }
    QVariantList entries() const { return rows; }
    QString detectedModel() const { return automaticModel; }
    QString modelOverride() const { return selectedModel; }
    QString discoverySort() const { return sortMode; }
    void configureRuntime(const QString& moduleDir, const QString& session, const QString& compiledVersion, int apiLevel);
    void start();
    Q_INVOKABLE void undoMarketUpdate();
    Q_INVOKABLE void retryMarketUpdate();
    Q_INVOKABLE int pendingRestartCount() const;
    bool canCancel() const { return operation.canCancel(); }
    Q_INVOKABLE void cancelOperation();
    Q_INVOKABLE void detectDevice(int width, int height);
    Q_INVOKABLE void refreshCatalog();
    Q_INVOKABLE void installPlugin(const QString& id, const QString& version);
    Q_INVOKABLE void markUninstall(const QString& id);
    Q_INVOKABLE void confirmUninstall(const QString& id);
    Q_INVOKABLE void cancelPending(const QString& id);
    Q_INVOKABLE bool saveSettings(bool useProxy, QString prefix, const QString& device, QString order = QString());
    Q_INVOKABLE void dismiss();

signals:
    void entriesChanged();
    void stateChanged();
    void settingsChanged();
    void notificationRequested(const QString& message, bool failure);

private slots:
    void reload();

private:
    void readSettings();
    void checkRelease();
    void prepareMarket(const QJsonObject& entry, bool retry = false);
    void downloadMarket(const QJsonObject& entry);
    void completeMarketPreparation(const QString& failure);
    void installMarket(const QString& version);
    bool resumeMarketUpdate();
    void selfFailure(const QString& message);
    bool exclusive() const { return !selfPhase.isEmpty(); }
    void startOperation(const QString& commitStatus);
    void nextPending();
    bool isInactive(const QString& id) const;
    void rescan(Qt::ConnectionType connection = Qt::QueuedConnection);
    void updateIcons();
    void finish(const QString& message, const QString& failure = {});
    void background(std::function<void()> task, std::function<void(QString)> done);
    void unpack(const QJsonObject& entry, const QString& zip,
                std::function<void(QString, QString)> done,
                std::function<void(const QString&)> prepare = {});
    QString iconPath(const QJsonObject& entry) const;
    QString proxy() const { return proxyEnabled ? prefix : QString(); }
    Store store;
    SelfUpdate selfStore{store.work};
    std::unique_ptr<QLockFile> runtimeLock;
    QUrl marketPage;
    QString runningLibrary, runningVersion, runtimeSession, selfPhase, selfTarget, releaseStatus;
    QJsonObject release;
    bool checkingRelease = false;
    int apiLevel = 1;
    quint64 refreshEpoch = 0;
    QPointer<QObject> host;
    QString penmods, model, automaticModel, selectedModel;
    QString sortMode;
    QNetworkAccessManager* network;
    QThread* worker = nullptr;
    OperationControl operation;
    QPointer<Transfer> download, catalogRequest, iconRequest, releaseRequest;
    Catalog catalog, icons;
    QStringList queue, startupErrors;
    QVariantList rows;
    bool proxyEnabled = true, busy = false, refreshing = false, fetchingIcon = false;
    bool refreshedOnce = false;
    QString prefix = "https://gh-proxy.com";
    QString catalogStatus, status, error, speed;
    qreal progress = -1;
};
}
