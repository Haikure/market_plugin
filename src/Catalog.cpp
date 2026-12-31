#include "Catalog.h"
#include "Preserve.h"
#include "SafeZip.h"
#include <QDate>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSet>
#include <QVersionNumber>
#include <stdexcept>

namespace market {
namespace {
QVersionNumber versionNumber(const QString& text) {
    static const QRegularExpression pattern(R"(\A(?:0|[1-9][0-9]{0,8})(?:\.(?:0|[1-9][0-9]{0,8})){2}\z)");
    return pattern.match(text).hasMatch() ? QVersionNumber::fromString(text) : QVersionNumber();
}
}

bool newer(const QString& version, const QString& current) {
    const auto installed = versionNumber(current);
    return !installed.isNull() && versionNumber(version) > installed;
}

bool supports(const QJsonObject& entry, const QString& model, const QString& penmods) {
    auto models = entry["models"].toArray();
    const bool matches = model.isEmpty() ? models.size() == 2 : models.contains(model);
    return matches && (entry["min_penmods"].isUndefined() ||
                       versionNumber(penmods) >= versionNumber(entry["min_penmods"].toString()));
}

QString resourcePath(const QJsonObject& entry, bool icon) {
    return "plugins/" + entry["id"].toString() + "/" +
           (icon ? QString("icon.png") : entry["version"].toString() + ".zip");
}

Catalog parseCatalog(const QByteArray& bytes) {
    const auto root = QJsonDocument::fromJson(bytes).object();
    if (bytes.size() > MaxCatalog || root["schema_version"].toInt() != 1 || !root["plugins"].isArray())
        throw std::runtime_error("市场目录格式错误");
    static const QRegularExpression idPattern(R"(\A[A-Za-z0-9][A-Za-z0-9_.-]{0,126}\z)");
    static const QRegularExpression hashPattern(R"(\A[a-f0-9]{64}\z)");
    QSet<QString> ids;
    Catalog catalog;
    for (const auto& value : root["plugins"].toArray()) {
        const auto entry = value.toObject();
        const auto id = entry["id"].toString();
        const auto models = entry["models"].toArray();
        if (!idPattern.match(id).hasMatch() || ids.contains(id.toLower()) ||
            versionNumber(entry["version"].toString()).isNull() ||
            (entry.contains("min_penmods") && versionNumber(entry["min_penmods"].toString()).isNull()) ||
            !hashPattern.match(entry["sha256"].toString()).hasMatch() ||
            entry["size"].toInt() < 22 || entry["size"].toInt() > MaxArchive ||
            models.isEmpty() || models.size() != int(models.contains("YDP02X")) + int(models.contains("YDP03X")))
            throw std::runtime_error("市场条目、机型或包大小无效");
        for (const QString& key : QStringList{"name", "author", "description", "changelog"})
            if (entry[key].toString().trimmed().isEmpty()) throw std::runtime_error("市场条目信息不完整");
        if (entry.contains("source") && entry["source"].toString().trimmed().isEmpty())
            throw std::runtime_error("市场条目来源无效");
        if (entry.contains("date")) {
            const auto text = entry["date"].toString();
            const auto date = QDate::fromString(text, Qt::ISODate);
            if (!date.isValid() || date.toString(Qt::ISODate) != text)
                throw std::runtime_error("市场条目日期应为有效的 YYYY-MM-DD 日期");
        }
        preservedPaths(entry);
        ids.insert(id.toLower());
        catalog.append(entry);
    }
    return catalog;
}

qint64 SpeedWindow::sample(qint64 ms, qint64 bytes) {
    if (ms == points.last().first) points.last().second = bytes;
    else points.append(qMakePair(ms, bytes));
    const qint64 start = qMax<qint64>(0, ms - 2000);
    while (points.size() > 1 && points[1].first <= start) points.removeFirst();
    if (points.size() < 2) return 0;
    // Interpolate the oldest partial interval, including when the transfer stalls.
    const auto a = points[0], b = points[1];
    const auto initial = a.second + (b.second - a.second) * (start - a.first) / (b.first - a.first);
    return (bytes - initial) * 1000 / (ms - start);
}
}
