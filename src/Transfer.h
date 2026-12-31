#pragma once

#include "Catalog.h"
#include <QCryptographicHash>
#include <QElapsedTimer>
#include <QFile>
#include <QNetworkAccessManager>
#include <QTimer>
#include <functional>

namespace market {
class Transfer final : public QObject {
public:
    using Done = std::function<void(const QByteArray&, const QString&)>;
    using Check = std::function<bool(const QByteArray&)>;
    using Progress = std::function<void(qint64, qint64, bool)>;
    Transfer(QNetworkAccessManager* manager, QString prefix, QString relative, int limit, Done done);
    Transfer(QNetworkAccessManager* manager, QString prefix, QUrl url, int limit, Done done);
    void start(Check check);
    void startZip(const QString& path, const QString& sha256, Progress progress);
    void cancel();

private:
    void request(bool proxy);
    void drain();
    void complete();
    void reportProgress();
    QNetworkAccessManager* manager;
    QNetworkReply* reply = nullptr;
    QString prefix, original, failure, sha256;
    int limit;
    Done done;
    Check check;
    Progress progress;
    QElapsedTimer elapsed;
    QElapsedTimer lastProgress;
    QTimer tick;
    SpeedWindow window;
    qint64 received = 0;
    bool viaProxy = false, cancelled = false;
    QFile zip;
    QByteArray bytes;
    QCryptographicHash hash{QCryptographicHash::Sha256};
};
}
