#pragma once

#include "OperationControl.h"

#include <QFile>
#include <QVector>
#include <optional>

namespace market {
constexpr int MaxArchive = 95 * 1024 * 1024;
constexpr int MaxExpanded = 512 * 1024 * 1024;
constexpr int MaxPluginMetadata = 256 * 1024;
inline constexpr char DevicePluginsDir[] = "/userdisk/PenMods/plugins";

bool isAarch64SharedLibraryHeader(const QByteArray& header);

class SafeZip {
public:
    explicit SafeZip(const QString& path, const QString& sha256, OperationControl control = {});
    quint64 expandedSize() const { return expandedTotal; }
    QString extract(const QString& stagingRoot, const QString& id, const QString& version) const;
    static bool safeRelativePath(const QString& path);
    static QString iconRelativePath(QString value, const QString& directory);

private:
    struct Entry {
        QString name;
        quint32 crc, compressedSize, size, dataOffset;
        quint16 method;
        bool directory;
        std::optional<quint16> permissions;
    };
    void write(const Entry& entry, QIODevice& destination) const;
    quint64 expandedTotal = 0;
    QFile m_file;
    OperationControl control;
    QByteArray m_bytes;
    QVector<Entry> m_entries;
};
} // namespace market
