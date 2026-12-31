#pragma once

#include <QJsonObject>
#include <QVector>

namespace market {
inline const QString MarketId = QStringLiteral("com.penmods.market");
constexpr int MaxCatalog = 2 * 1024 * 1024;
constexpr int MaxIcon = 512 * 1024;
using Catalog = QVector<QJsonObject>;
Catalog parseCatalog(const QByteArray& bytes);
bool newer(const QString& version, const QString& current);
bool supports(const QJsonObject& entry, const QString& model, const QString& penmods);
QString resourcePath(const QJsonObject& entry, bool icon);

class SpeedWindow {
public:
    qint64 sample(qint64 milliseconds, qint64 bytes);
private:
    QVector<QPair<qint64, qint64>> points{{0, 0}};
};
}
