#pragma once

#include <QJsonObject>
#include <QString>

namespace market {
QJsonObject marketRelease(const QByteArray& response);
QString marketAssetUrl(const QString& version);
bool validMarketVersionDirectory(const QString& name);

// Only metadata.json selects an installed generation. Runtime data stays in root.
class SelfUpdate {
public:
    explicit SelfUpdate(const QString& root) : root(root) {}
    void bindRunningLibrary(const QString& relative);
    QJsonObject journal() const;
    void begin(const QJsonObject& release, const QString& session);
    void publish(const QString& unpacked, int apiLevel, const QString& session);
    void requestRestore();
    void restore();
    void finish(const QString& runningLibrary, const QString& runningVersion, bool confirmed);
    bool pointsTo(const QJsonObject& job, bool candidate) const;
    QJsonObject metadata(const QJsonObject& job, bool candidate) const;
private:
    QString root;
    QString loadedLibrary, loadedDigest;
    QString verifiedPreviousDigest(const QJsonObject& job) const;
    QString records() const { return root + "/self-update"; }
    void record(const QJsonObject& job) const;
};
}
