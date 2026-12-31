#include "SafeZip.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QBuffer>
#include <QCryptographicHash>
#include <zlib.h>
#include <QRegularExpression>
#include <QSet>
#include <QUrl>
#include <algorithm>
#include <stdexcept>
#include <sys/stat.h>

namespace market {
namespace {
constexpr quint32 EocdSignature = 0x06054b50;
constexpr quint32 CentralSignature = 0x02014b50;
constexpr quint32 LocalSignature = 0x04034b50;

quint16 read16(const QByteArray& bytes, qsizetype offset) {
    if (offset < 0 || offset > bytes.size() || bytes.size() - offset < 2)
        throw std::runtime_error("ZIP 数据已截断");
    const auto* p = reinterpret_cast<const uchar*>(bytes.constData() + offset);
    return quint16(p[0]) | (quint16(p[1]) << 8);
}

quint32 read32(const QByteArray& bytes, qsizetype offset) {
    return quint32(read16(bytes, offset)) | (quint32(read16(bytes, offset + 2)) << 16);
}

QString decodeName(const QByteArray& name, bool utf8) {
    if (!utf8) {
        for (unsigned char c : name)
            if (c >= 0x80) throw std::runtime_error("ZIP 文件名必须使用 UTF-8 编码");
    }
    const QString decoded = QString::fromUtf8(name.constData(), name.size());
    if (decoded.toUtf8() != name) throw std::runtime_error("ZIP 文件名不是有效 UTF-8");
    return decoded;
}

}

bool isAarch64SharedLibraryHeader(const QByteArray& header) {
    return header.size() == 64 && header.startsWith(QByteArray::fromHex("7f454c46020101")) &&
           read16(header, 16) == 3 && read16(header, 18) == 183;
}

SafeZip::SafeZip(const QString& path, const QString& sha256, OperationControl control)
    : m_file(path), control(control) {
    if (!m_file.open(QIODevice::ReadOnly) || m_file.size() < 22 || m_file.size() > MaxArchive)
        throw std::runtime_error("无法读取 ZIP 或大小超出限制");
    auto* data = m_file.map(0, m_file.size());
    if (!data) throw std::runtime_error("无法映射 ZIP");
    m_bytes = QByteArray::fromRawData(reinterpret_cast<const char*>(data), int(m_file.size()));
    QCryptographicHash hash(QCryptographicHash::Sha256);
    constexpr int blockSize = 64 * 1024;
    for (int offset = 0; offset < m_bytes.size(); offset += blockSize) {
        control.checkpoint();
        hash.addData(m_bytes.constData() + offset, qMin(blockSize, m_bytes.size() - offset));
    }
    if (hash.result().toHex() != sha256.toLatin1())
        throw std::runtime_error("安装包 SHA-256 不匹配");

    const qsizetype lowerBound = qMax<qsizetype>(0, m_bytes.size() - 65557);
    qsizetype end = m_bytes.size() - 22;
    while (end >= lowerBound) {
        if (read32(m_bytes, end) == EocdSignature &&
            end + 22 + read16(m_bytes, end + 20) == m_bytes.size()) break;
        --end;
    }
    if (end < lowerBound) throw std::runtime_error("ZIP 结束目录无效");

    const quint16 disk = read16(m_bytes, end + 4);
    const quint16 centralDisk = read16(m_bytes, end + 6);
    const quint16 diskCount = read16(m_bytes, end + 8);
    const quint16 totalCount = read16(m_bytes, end + 10);
    const quint32 centralSize = read32(m_bytes, end + 12);
    const quint32 centralOffset = read32(m_bytes, end + 16);
    if (disk || centralDisk || diskCount != totalCount || !totalCount || totalCount > 4096 || centralSize > 8 * 1024 * 1024 ||
        quint64(centralOffset) + centralSize != static_cast<quint64>(end))
        throw std::runtime_error("不支持分卷或 ZIP64 插件包");

    qsizetype cursor = centralOffset;
    QSet<QString> names;
    QVector<QPair<quint64, quint64>> dataRanges;
    for (quint16 i = 0; i < totalCount; ++i) {
        control.checkpoint();
        if (cursor + 46 > end || read32(m_bytes, cursor) != CentralSignature)
            throw std::runtime_error("ZIP 中央目录损坏");

        const quint16 flags = read16(m_bytes, cursor + 8);
        const quint16 method = read16(m_bytes, cursor + 10);
        const quint32 crc = read32(m_bytes, cursor + 16);
        const quint32 compressed = read32(m_bytes, cursor + 20);
        const quint32 size = read32(m_bytes, cursor + 24);
        const quint16 nameLength = read16(m_bytes, cursor + 28);
        const quint16 extraLength = read16(m_bytes, cursor + 30);
        const quint16 commentLength = read16(m_bytes, cursor + 32);
        const quint32 externalAttributes = read32(m_bytes, cursor + 38);
        const quint32 localOffset = read32(m_bytes, cursor + 42);
        const qsizetype recordEnd = cursor + 46 + nameLength + extraLength + commentLength;
        if (recordEnd > end || (flags & ~quint16(0x080e)) || (flags & 1) ||
            (method != 0 && method != 8) || read16(m_bytes, cursor + 34) || compressed > MaxArchive)
            throw std::runtime_error("ZIP 含加密、超限或不支持的条目");

        const QByteArray rawName = m_bytes.mid(cursor + 46, nameLength);
        const QString name = decodeName(rawName, flags & 0x0800);
        const bool directory = name.endsWith(QLatin1Char('/'));
        const QString normalizedName = directory ? name.left(name.size() - 1) : name;
        if (!safeRelativePath(name) || names.contains(normalizedName.toCaseFolded()))
            throw std::runtime_error("ZIP 含路径穿越或重复路径");
        names.insert(normalizedName.toCaseFolded());

        const quint32 unixMode = externalAttributes >> 16;
        const quint32 fileType = unixMode & 0170000;
        if (fileType && fileType != (directory ? 0040000 : 0100000))
            throw std::runtime_error("ZIP 不允许软链接或特殊文件");
        const auto creator = read16(m_bytes, cursor + 4) >> 8;
        std::optional<quint16> permissions;
        if ((creator == 3 || creator == 19) && unixMode) // Unix or macOS mode present
            permissions = unixMode & 0777;
        if (directory && size) throw std::runtime_error("ZIP 目录条目包含数据");

        if (quint64(localOffset) + 30 > centralOffset || read32(m_bytes, localOffset) != LocalSignature ||
            read16(m_bytes, localOffset + 6) != flags || read16(m_bytes, localOffset + 8) != method ||
            read16(m_bytes, localOffset + 26) != nameLength || m_bytes.mid(localOffset + 30, nameLength) != rawName)
            throw std::runtime_error("ZIP 本地目录与中央目录不匹配");

        const quint32 dataOffset = localOffset + 30 + nameLength + read16(m_bytes, localOffset + 28);
        if (quint64(dataOffset) + compressed > centralOffset)
            throw std::runtime_error("ZIP 文件数据范围无效");
        if (!(flags & 8) && (read32(m_bytes, localOffset + 14) != crc ||
                            read32(m_bytes, localOffset + 18) != compressed ||
                            read32(m_bytes, localOffset + 22) != size))
            throw std::runtime_error("ZIP 本地文件长度校验失败");

        dataRanges.append({localOffset, quint64(dataOffset) + compressed});
        expandedTotal += size;
        if (expandedTotal > MaxExpanded) throw std::runtime_error("ZIP 解压后超过 512 MiB");
        m_entries.append({name, crc, compressed, size, dataOffset, method, directory, permissions});
        cursor = recordEnd;
    }
    if (cursor != end) throw std::runtime_error("ZIP 中央目录长度不匹配");

    std::sort(dataRanges.begin(), dataRanges.end(), [](const auto& a, const auto& b) { return a.first < b.first; });
    for (qsizetype i = 1; i < dataRanges.size(); ++i)
        if (dataRanges[i].first < dataRanges[i - 1].second) throw std::runtime_error("ZIP 条目数据重叠");

    for (const auto& entry : m_entries) {
        control.checkpoint();
        if (entry.directory) continue;
        const QString prefix = entry.name + QLatin1Char('/');
        for (const auto& other : m_entries)
            if (other.name.startsWith(prefix)) throw std::runtime_error("ZIP 文件与目录发生冲突");
    }
}

// Only the verified in-memory view is read. Bound both input and output per entry.
void SafeZip::write(const Entry& entry, QIODevice& out) const {
    const auto* data = reinterpret_cast<const Bytef*>(m_bytes.constData() + entry.dataOffset);
    quint32 written = 0;
    uLong crc = crc32(0, nullptr, 0);
    auto consume = [&](const Bytef* p, quint32 n) {
        control.checkpoint();
        if (n > entry.size - written || out.write(reinterpret_cast<const char*>(p), n) != n)
            throw std::runtime_error("解压长度异常或磁盘空间不足");
        crc = crc32(crc, p, n);
        written += n;
    };
    if (entry.method == 0) {
        for (quint32 offset = 0; offset < entry.compressedSize; offset += 65536)
            consume(data + offset, qMin<quint32>(65536, entry.compressedSize - offset));
    } else {
        z_stream stream{};
        stream.next_in = const_cast<Bytef*>(data);
        stream.avail_in = entry.compressedSize;
        if (inflateInit2(&stream, -MAX_WBITS) != Z_OK) throw std::runtime_error("解压初始化失败");
        struct End { z_stream* s; ~End() { inflateEnd(s); } } guard{&stream};
        Bytef block[32768];
        int status;
        do {
            stream.next_out = block;
            stream.avail_out = sizeof block;
            status = inflate(&stream, Z_NO_FLUSH);
            consume(block, sizeof block - stream.avail_out);
        } while (status == Z_OK);
        if (status != Z_STREAM_END || stream.avail_in) throw std::runtime_error("ZIP 压缩数据损坏");
    }
    if (written != entry.size || crc != entry.crc) throw std::runtime_error("ZIP 文件校验失败");
}

bool SafeZip::safeRelativePath(const QString& path) {
    if (path.isEmpty() || path.size() > 1024 || path.startsWith(QLatin1Char('/')) || path.contains(QLatin1Char('\\')) ||
        path.contains(QChar::Null) || path.contains(QLatin1Char(':')) ||
        path.contains(QRegularExpression(QStringLiteral("[*?\\[\\]]")))) return false;
    const QStringList parts = path.split(QLatin1Char('/'), Qt::KeepEmptyParts);
    for (int i = 0; i < parts.size(); ++i) {
        const QString& part = parts[i];
        if (part.isEmpty() && i == parts.size() - 1 && path.endsWith(QLatin1Char('/'))) continue;
        if (part.isEmpty() || part == QStringLiteral(".") || part == QStringLiteral(".."))
            return false;
        for (const QChar c : part)
            if (c.category() == QChar::Other_Control) return false;
    }
    return true;
}

QString SafeZip::iconRelativePath(QString value, const QString& directory) {
    if (value.startsWith("file://")) {
        const bool legacy = value.startsWith("file://userdisk/");
        if (!legacy && !value.startsWith("file:///")) return {};
        const QUrl url(value, QUrl::StrictMode);
        if (!url.isValid() || url.hasQuery() || url.hasFragment()) return {};
        const auto bytes = QByteArray::fromPercentEncoding(url.path(QUrl::FullyEncoded).toLatin1());
        auto path = QString::fromUtf8(bytes);
        if (path.toUtf8() != bytes) return {};
        if (legacy) path.prepend("/userdisk");
        const auto prefix = directory + '/';
        if (!path.startsWith(prefix)) return {};
        value = path.mid(prefix.size());
    }
    while (value.startsWith("./")) value.remove(0, 2);
    return safeRelativePath(value) ? value : QString();
}

QString SafeZip::extract(const QString& stagingRoot, const QString& id, const QString& version) const {
    const Entry* metadata = nullptr;
    QSet<QString> files;
    for (const auto& e : m_entries) {
        if (e.directory) continue;
        files.insert(e.name);
        if (e.name.section('/', -1) == "metadata.json") {
            if (metadata || e.name.count('/') > 1 || e.size > MaxPluginMetadata)
                throw std::runtime_error("插件包应包含唯一的顶层 metadata.json");
            metadata = &e;
        }
    }
    if (!metadata) throw std::runtime_error("缺少 metadata.json");
    const QString prefix = metadata->name.left(metadata->name.lastIndexOf('/') + 1);
    const QString folder = prefix.isEmpty() ? id : prefix.chopped(1);
    if (!safeRelativePath(folder) || folder.contains('/') || folder.startsWith('.'))
        throw std::runtime_error("插件目录名无效");

    QBuffer json;
    json.open(QIODevice::WriteOnly);
    write(*metadata, json);
    const auto obj = QJsonDocument::fromJson(json.data()).object();
    if (obj["id"].toString() != id || obj["version"].toString() != version ||
        obj["name"].toString().trimmed().isEmpty())
        throw std::runtime_error("插件 ID、名称或版本不匹配");
    const auto so = obj["main_so"].toString();
    if (obj["main_qml"].toString().isEmpty())
        throw std::runtime_error("插件缺少 main_qml 入口");
    const auto directory = QString::fromLatin1(DevicePluginsDir) + '/' + folder;
    for (const QString& key : QStringList{"main_qml", "main_so", "icon"}) {
        if (!obj.contains(key)) continue;
        auto value = obj[key].toString();
        if (!obj[key].isString()) throw std::runtime_error("入口字段类型错误");
        if (value.isEmpty() || (key == "icon" && value.startsWith("qrc:/"))) continue;
        if (key == "icon") value = iconRelativePath(value, directory);
        else if (!safeRelativePath(value)) value.clear();
        if (value.isEmpty() || !files.contains(prefix + value))
            throw std::runtime_error("缺少入口文件或图标");
    }

    const auto output = stagingRoot + "/" + folder;
    if (!QDir(stagingRoot).mkdir(folder)) throw std::runtime_error("无法创建插件暂存目录");
    QVector<const Entry*> directories;
    for (const auto& e : m_entries) {
        if (e.directory && e.permissions) directories.append(&e);
        if (e.directory && e.name == prefix) continue;
        control.checkpoint();
        const QString rel = e.name.mid(prefix.size());
        if (!e.name.startsWith(prefix) || !safeRelativePath(rel) ||
            QStringList{".disabled", ".loading", ".locked"}.contains(rel.section('/', 0, 0).toLower()))
            throw std::runtime_error("不允许多个插件根目录或宿主标记");
        const QString dest = output + "/" + rel;
        if (!QDir().mkpath(e.directory ? dest : QFileInfo(dest).absolutePath()))
            throw std::runtime_error("无法创建目录");
        if (e.directory) continue;
        QFile f(dest);
        if (!f.open(QIODevice::WriteOnly | QIODevice::NewOnly)) throw std::runtime_error("无法创建插件文件");
        write(e, f);
        if (!f.flush()) throw std::runtime_error("写入插件失败");
        if (e.permissions && ::fchmod(f.handle(), *e.permissions) != 0)
            throw std::runtime_error("无法恢复插件文件权限");
    }
    if (!so.isEmpty()) {
        QFile f(output + "/" + so);
        if (!f.open(QIODevice::ReadOnly)) throw std::runtime_error("无法读取插件共享库");
        if (!isAarch64SharedLibraryHeader(f.read(64)))
            throw std::runtime_error("插件需要 AArch64 共享库");
    }
    // Apply restrictive directory modes only after their descendants are complete.
    std::sort(directories.begin(), directories.end(), [](const Entry* a, const Entry* b) {
        return a->name.size() > b->name.size();
    });
    for (const auto* dir : directories) {
        control.checkpoint();
        const auto path = QFile::encodeName(output + "/" + dir->name.mid(prefix.size()));
        if (::chmod(path.constData(), *dir->permissions) != 0)
            throw std::runtime_error("无法恢复插件目录权限");
    }
    return folder;
}

} // namespace market
