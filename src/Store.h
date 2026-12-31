#pragma once

#include "Catalog.h"
#include "OperationControl.h"
#include <QMap>
#include <memory>

class QThreadPool;

namespace market {
QByteArray readFile(const QString& path, int limit = MaxCatalog);
bool saveFile(const QString& path, const QByteArray& data);
bool qmlOnly(const QJsonObject& meta);
bool directoryIsUnmapped(const QString& path);
// Move into the done-* queue. The caller decides when cleanup can start.
QString retireDirectory(const QString& path, const QString& work);

struct Local {
    QString folder;
    QJsonObject meta;
    bool duplicate = false;
};

class Store {
public:
    enum class Recovery { None, Committed, Cancelled };

    Store(QString plugins, QString work, QString session);
    bool discardDirectory(const QString& path) const;
    void retryCleanup(bool waitForSpace = false) const;
    void migrateLegacyWork(const QString& previous) const;
    QMap<QString, Local> installed() const;
    QMap<QString, QJsonObject> pending() const;
    QString package(const QString& id) const;
    QString staged(const QString& id) const;
    void install(const QJsonObject& entry, const QString& unpacked);
    void schedule(const Local& plugin, const QJsonObject& update = {}, const QString& unpacked = {},
                  const OperationControl& control = {});
    void cancel(const QString& id, const QJsonObject& expected = {});
    void confirmUninstall(const QString& id);
    Recovery recover(const QString& id);
    void prepareUpdate(const QString& id, const QString& unpacked, const QJsonObject& operation,
                       const OperationControl& control = {});
    void refreshUpdate(const QJsonObject& operation, const QByteArray& refreshToken, const OperationControl& control = {});
    void apply(const QJsonObject& operation, const QByteArray& refreshToken = {});
    bool due(const QJsonObject& op) const;
    const QString plugins, work;
private:
    QString job(const QString& id) const;
    QString target(const QJsonObject& op) const;
    Local checked(const QJsonObject& op) const;
    void retire(const QString& id) const;
    QString session;
    std::shared_ptr<QThreadPool> cleanup;
};
}
