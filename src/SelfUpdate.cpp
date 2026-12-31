#include "SelfUpdate.h"
#include "SafeZip.h"
#include "Store.h"
#include <QCryptographicHash>
#include <QDateTime>
#include <QDirIterator>
#include <QJsonArray>
#include <QJsonDocument>
#include <QRegularExpression>
#include <QSaveFile>
#include <QTimeZone>
#include <QUrl>
#include <fcntl.h>
#include <unistd.h>
#include <cstdio>
#include <stdexcept>

namespace market {
namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
bool validDigest(const QString& value) {
    static const QRegularExpression re(QStringLiteral("\\A[0-9a-f]{64}\\z"));
    return re.match(value).hasMatch();
}
QString releaseDate(const QString& timestamp) {
    const auto published = QDateTime::fromString(timestamp, Qt::ISODate);
    if (!published.isValid() || published.timeSpec() == Qt::LocalTime) return {};
    static const QTimeZone shanghai("Asia/Shanghai");
    // Some pen images omit zoneinfo. Shanghai uses UTC+8 for GitHub Release dates.
    const auto local = shanghai.isValid() ? published.toTimeZone(shanghai) : published.toOffsetFromUtc(8 * 3600);
    return local.date().toString(Qt::ISODate);
}
void syncPath(const QString& path) {
    const auto name = QFile::encodeName(path);
    const int fd = ::open(name.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
    require(fd >= 0, "无法打开待同步文件");
    const bool ok = ::fsync(fd) == 0;
    ::close(fd);
    require(ok, "存储同步失败");
}
void directory(const QString& path) {
    const QFileInfo info(path);
    require(!info.isSymLink() && (info.isDir() || QDir().mkdir(path)), "更新目录异常");
    syncPath(info.absolutePath());
}
void atomicWrite(const QString& path, const QByteArray& bytes) {
    require(!QFileInfo(path).isSymLink(), "更新文件不能是链接");
    QSaveFile file(path);
    require(file.open(QIODevice::WriteOnly) && file.write(bytes) == bytes.size() && file.flush() &&
            ::fsync(file.handle()) == 0 && file.commit(), "无法提交更新文件");
    syncPath(QFileInfo(path).absolutePath());
}
QByteArray descriptor(const QJsonObject& job, bool candidate) {
    return QByteArray::fromBase64(job[candidate ? "next" : "previous"].toString().toLatin1());
}
bool validLibrary(const QString& path) {
    return path == "libmarket_plugin.so" || (path.section('/', 0, 0) == "versions" &&
        validMarketVersionDirectory(path.section('/', 1, 1)) && path.section('/', 2) == "libmarket_plugin.so");
}

const QDir::Filters generationEntries = QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot;
const QString markerName = QStringLiteral(".market-generation");

QByteArray fileDigest(QFile& file) {
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!hash.addData(&file) || file.error() != QFileDevice::NoError) return {};
    return hash.result().toHex();
}

QString libraryDigest(const QString& root, const QString& relative) {
    const QFileInfo info(QDir(root).filePath(relative));
    QFile file(info.absoluteFilePath());
    if (!validLibrary(relative) || !info.isFile() || info.canonicalFilePath() != QDir(root).canonicalPath() + '/' + relative ||
        !file.open(QIODevice::ReadOnly) || !isAarch64SharedLibraryHeader(file.peek(64))) return {};
    return QString::fromLatin1(fileDigest(file));
}

struct GenerationFiles {
    QJsonObject entries;
    int bytes = 0;
};

bool readGeneration(const QDir& dir, GenerationFiles& files, int byteLimit, bool sync) {
    const QFileInfo root(dir.absolutePath());
    if (root.isSymLink() || !root.isDir() || !root.isReadable() || !root.isExecutable()) return false;
    QDirIterator entries(dir.absolutePath(), generationEntries, QDirIterator::Subdirectories);
    while (entries.hasNext()) {
        const auto path = entries.next();
        const auto info = entries.fileInfo();
        const auto relative = dir.relativeFilePath(path);
        if (info.isSymLink()) return false;
        if (relative == markerName) {
            if (!info.isFile()) return false;
        } else if (info.isDir()) {
            if (!info.isReadable() || !info.isExecutable()) return false;
            files.entries.insert(relative, true);
        } else {
            QFile file(path);
            const auto size = info.size();
            if (!info.isFile() || size < 0 || size > byteLimit - files.bytes || !file.open(QIODevice::ReadOnly))
                return false;
            const auto digest = fileDigest(file);
            if (digest.isEmpty() || file.pos() != size) return false;
            files.entries.insert(relative, QString::fromLatin1(digest));
            files.bytes += int(size);
        }
        if (sync) syncPath(path);
    }
    if (sync) syncPath(dir.absolutePath());
    return true;
}

QJsonObject generationMarker(const QString& name, const QString& archiveDigest, const GenerationFiles& files) {
    const auto manifest = QJsonDocument(files.entries).toJson(QJsonDocument::Compact);
    const auto hash = QCryptographicHash::hash(manifest, QCryptographicHash::Sha256).toHex();
    QJsonObject marker{{"archive_sha256", archiveDigest}, {"files_sha256", QString::fromLatin1(hash)}, {"bytes", files.bytes}};
    // Legacy directories already bind the package digest in their name.
    if (name != archiveDigest) marker["version"] = name;
    return marker;
}

void retireGeneration(const QString& path, const QString& root) {
    require(!retireDirectory(path, root).isEmpty(), "无法移出旧版本目录");
    // Make the rename durable before Store::retryCleanup can unlink anything in done-*.
    syncPath(root);
    syncPath(QFileInfo(path).absolutePath());
}
}
bool validMarketVersionDirectory(const QString& name) {
    return newer(name, "0.0.0") || validDigest(name);
}
QString marketAssetUrl(const QString& version) {
    return "https://github.com/Haikure/market_plugin/releases/download/v" + version +
           "/com.penmods.market-" + version + ".zip";
}
QJsonObject marketRelease(const QByteArray& response) {
    const auto obj = QJsonDocument::fromJson(response).object();
    const auto tag = obj["tag_name"].toString();
    const auto version = tag.mid(1);
    if (obj["draft"].toBool(true) || obj["prerelease"].toBool(true) || !tag.startsWith('v') ||
        !newer(version, "0.0.0")) return {};
    QJsonObject result;
    for (const auto& value : obj["assets"].toArray()) {
        const auto asset = value.toObject();
        if (asset["name"].toString() != marketAssetUrl(version).section('/', -1)) continue;
        const auto digest = asset["digest"].toString();
        const int size = asset["size"].toInt();
        if (!result.isEmpty() || asset["browser_download_url"].toString() != marketAssetUrl(version) ||
            !digest.startsWith("sha256:") || !validDigest(digest.mid(7)) || size < 22 || size > MaxArchive)
            return {};
        result = QJsonObject{{"id", MarketId}, {"version", version}, {"sha256", digest.mid(7)},
                             {"size", size}, {"changelog", obj["body"].toString()},
                             {"date", releaseDate(obj["published_at"].toString())}};
    }
    return result;
}
QJsonObject SelfUpdate::journal() const {
    const auto path = records() + "/state.json";
    require(!QFileInfo(records()).isSymLink() && !QFileInfo(path).isSymLink(), "更新记录路径异常");
    if (!QFileInfo::exists(path)) return {};
    const auto job = QJsonDocument::fromJson(readFile(path)).object();
    const auto phase = job["phase"].toString();
    require((phase == "prepare" || phase == "publish" || phase == "restore") &&
            validDigest(job["digest"].toString()) && !job["session"].toString().isEmpty() &&
            newer(job["version"].toString(), "0.0.0") && job["size"].toInt() >= 22 &&
            job["size"].toInt() <= MaxArchive && !metadata(job, false).isEmpty() &&
            (!job.contains("previous_so_sha256") || validDigest(job["previous_so_sha256"].toString())) &&
            ((!job.contains("next") && phase != "publish") || !metadata(job, true).isEmpty()), "更新记录损坏，请手动恢复");
    return job;
}
QJsonObject SelfUpdate::metadata(const QJsonObject& job, bool candidate) const {
    const auto meta = QJsonDocument::fromJson(descriptor(job, candidate)).object();
    const auto library = meta["main_so"].toString();
    if (meta["id"] != MarketId || meta["main_qml"] != QStringLiteral("qml/Main.qml") ||
        !validLibrary(library)) return {};
    const auto name = library.section('/', 1, 1);
    if (!name.isEmpty() && !validDigest(name) && name != meta["version"].toString()) return {};
    if (candidate && (meta["version"] != job["version"] || name.isEmpty() ||
                      (validDigest(name) && name != job["digest"].toString()))) return {};
    return meta;
}
bool SelfUpdate::pointsTo(const QJsonObject& job, bool candidate) const {
    const auto data = descriptor(job, candidate);
    return !data.isEmpty() && !QFileInfo(root + "/metadata.json").isSymLink() &&
           data == readFile(root + "/metadata.json", MaxPluginMetadata);
}
void SelfUpdate::record(const QJsonObject& job) const {
    atomicWrite(records() + "/state.json", QJsonDocument(job).toJson());
}
void SelfUpdate::bindRunningLibrary(const QString& relative) {
    loadedLibrary = relative;
    loadedDigest = libraryDigest(root, relative);
}
QString SelfUpdate::verifiedPreviousDigest(const QJsonObject& job) const {
    const auto library = metadata(job, false)["main_so"].toString();
    // Older journals may lack a digest. Only the loaded previous service can supply a reference.
    const auto expected = job["previous_so_sha256"].toString(library == loadedLibrary ? loadedDigest : QString());
    require(validDigest(expected), "缺少可核对的上一版共享库摘要，请使用已知可用的市场包恢复");
    require(libraryDigest(root, library) == expected, "上一版市场共享库缺失或已变化，请修复旧版文件后重试");
    require(library != loadedLibrary || loadedDigest == expected, "已加载的共享库与上一版不符，请重启应用后重试");
    return expected;
}
void SelfUpdate::begin(const QJsonObject& entry, const QString& session) {
    require(journal().isEmpty() && validDigest(entry["sha256"].toString()), "已有市场更新或摘要无效");
    directory(records());
    const auto old = readFile(root + "/metadata.json", MaxPluginMetadata);
    QJsonObject job{{"phase", "prepare"}, {"session", session}, {"digest", entry["sha256"]},
                    {"version", entry["version"]}, {"size", entry["size"]}, {"previous", QString::fromLatin1(old.toBase64())}};
    const auto previous = metadata(job, false);
    require(!previous.isEmpty() && pointsTo(job, false) &&
            newer(entry["version"].toString(), previous["version"].toString()),
            "当前市场入口或版本不匹配");
    job["previous_so_sha256"] = verifiedPreviousDigest(job);
    record(job);
}
void SelfUpdate::publish(const QString& unpacked, int apiLevel, const QString& session) {
    auto job = journal();
    require(job["phase"] == "prepare" && pointsTo(job, false), "市场入口已变化");
    auto next = QJsonDocument::fromJson(readFile(unpacked + "/metadata.json", MaxPluginMetadata)).object();
    const auto wrapper = readFile(root + "/qml/Main.qml");
    require(next["id"] == MarketId && next["version"] == job["version"] &&
            next["main_qml"] == QStringLiteral("qml/Main.qml") && next["main_so"] == QStringLiteral("libmarket_plugin.so") &&
            next["min_api_level"].toVariant().toInt() <= apiLevel && !wrapper.isEmpty() &&
            readFile(unpacked + "/qml/Main.qml") == wrapper && QFileInfo(unpacked + "/qml/MarketPage.qml").isFile(),
            "新版市场与当前入口协议或宿主不兼容");

    const auto parent = root + "/versions";
    directory(parent);
    const auto version = job["version"].toString();
    const auto relative = "versions/" + version + '/';
    const auto target = parent + '/' + version;
    auto icon = next["icon"].toString();
    if (!icon.isEmpty() && !icon.startsWith("qrc:/")) {
        icon = SafeZip::iconRelativePath(icon, QString::fromLatin1(DevicePluginsDir) + '/' + MarketId);
        require(!icon.isEmpty() && QFileInfo(unpacked + '/' + icon).isFile(), "新版市场图标无效");
        next["icon"] = QUrl::fromLocalFile(root + '/' + relative + icon).toString(QUrl::FullyEncoded);
    }
    next["main_so"] = relative + "libmarket_plugin.so";
    const auto bytes = QJsonDocument(next).toJson();
    require(bytes.size() <= MaxPluginMetadata, "新版市场入口描述超出大小限制");
    const QDir staged(unpacked), installed(target);
    GenerationFiles verified;
    require(!QFileInfo::exists(staged.filePath(markerName)) && readGeneration(staged, verified, MaxExpanded, true),
            "无法校验候选版本目录");
    for (auto it = verified.entries.begin(); it != verified.entries.end(); ++it) {
        const auto rel = it.key();
        require(rel == "metadata.json" || rel == "libmarket_plugin.so" ||
                (rel == "LICENSE" && it.value().isString()) || rel == "qml" || rel.startsWith("qml/") ||
                rel == icon || icon.startsWith(rel + '/'), "市场包含未声明的资源");
    }
    const auto digest = job["digest"].toString();
    const auto marker = QJsonDocument(generationMarker(version, digest, verified)).toJson(QJsonDocument::Compact);
    atomicWrite(staged.filePath(markerName), marker);
    const QFileInfo existing(target);
    require(!existing.isSymLink(), "候选版本目录异常");
    const bool present = existing.exists();
    const auto markerPath = installed.filePath(markerName);
    QByteArray existingMarker;
    bool complete = false;
    if (present) {
        GenerationFiles files;
        require(readGeneration(installed, files, verified.bytes, true), "已有版本与安装包内容冲突");
        // An interrupted cleanup can leave a subset. Every survivor must belong to the verified ZIP.
        for (auto it = files.entries.begin(); it != files.entries.end(); ++it)
            require(verified.entries.value(it.key()) == it.value(), "已有版本与安装包内容冲突");
        existingMarker = readFile(markerPath, marker.size());
        require(!QFileInfo::exists(markerPath) || existingMarker == digest.toLatin1() || existingMarker == marker,
                "已有版本标记与安装包冲突");
        complete = !existingMarker.isEmpty() && files.entries.size() == verified.entries.size();
        require(complete || directoryIsUnmapped(target), "候选版本仍在使用，请重启应用后重试");
    }
    // Record ownership after checking any existing tree and before the first rename.
    job["previous_so_sha256"] = verifiedPreviousDigest(job);
    job["next"] = QString::fromLatin1(bytes.toBase64());
    job["phase"] = "publish";
    job["session"] = session;
    record(job);
    if (!complete) {
        if (present) retireGeneration(target, root);
        require(QDir().rename(unpacked, target), "无法发布候选版本目录");
    } else if (existingMarker != marker) {
        atomicWrite(markerPath, marker);
    }
    syncPath(parent);
    require(pointsTo(job, false), "市场入口已变化");
    std::fprintf(stdout, "PenMods Market: publishing %s -> %s (%s)\n",
        qPrintable(QJsonDocument::fromJson(descriptor(job, false)).object()["version"].toString()),
        qPrintable(job["version"].toString()), qPrintable(job["digest"].toString()));
    std::fflush(stdout);
    atomicWrite(root + "/metadata.json", bytes);
    std::fprintf(stdout, "PenMods Market: published %s; restart pending\n", qPrintable(job["version"].toString()));
    std::fflush(stdout);
}
void SelfUpdate::requestRestore() {
    auto job = journal();
    require(!job.isEmpty() && (pointsTo(job, false) || pointsTo(job, true)), "市场入口冲突，请手动恢复");
    if (job["phase"] == "restore") return;
    job["phase"] = "restore";
    record(job);
}
void SelfUpdate::restore() {
    auto job = journal();
    require(job["phase"] == "restore" && (pointsTo(job, false) || pointsTo(job, true)), "市场入口冲突，请手动恢复");
    const auto digest = verifiedPreviousDigest(job);
    if (!job.contains("previous_so_sha256")) {
        job["previous_so_sha256"] = digest;
        record(job);
    }
    if (!pointsTo(job, false)) {
        require(pointsTo(job, true), "市场入口冲突，请手动恢复");
        atomicWrite(root + "/metadata.json", descriptor(job, false));
        require(pointsTo(job, false), "恢复后的市场入口与记录不匹配");
    }
}
void SelfUpdate::finish(const QString& runningLibrary, const QString& runningVersion, bool confirmed) {
    const auto job = journal();
    const auto active = metadata(job, confirmed);
    require(!active.isEmpty() && pointsTo(job, confirmed) && active["main_so"] == runningLibrary &&
            active["version"] == runningVersion, "运行版本与恢复记录不匹配");
    const auto parent = root + "/versions";
    require(!QFileInfo(parent).isSymLink(), "版本目录异常");
    const auto keep = metadata(job, false)["main_so"].toString().section('/', 1, 1);
    const auto candidate = metadata(job, true)["main_so"].toString().section('/', 1, 1);
    QStringList names;
    if (confirmed) {
        names = QDir(parent).entryList(QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot);
        names.removeAll(candidate);
    } else if (job.contains("next")) {
        names.append(candidate);
    }
    for (const auto& name : names) {
        if (!validMarketVersionDirectory(name) || name == keep) continue;
        const auto path = parent + '/' + name;
        const QFileInfo marker(QDir(path).filePath(markerName));
        if (QFileInfo(path).isSymLink() || marker.isSymLink()) continue;
        const auto recorded = QJsonDocument::fromJson(readFile(marker.filePath(), MaxPluginMetadata)).object();
        const auto bytes = recorded["bytes"].toInt(-1);
        const auto digest = recorded["archive_sha256"].toString();
        if (!validDigest(digest) || (validDigest(name) && digest != name) ||
            (!confirmed && digest != job["digest"].toString()) ||
            bytes < 0 || bytes > MaxExpanded || !directoryIsUnmapped(path)) continue;
        GenerationFiles files;
        if (readGeneration(QDir(path), files, bytes, false) && recorded == generationMarker(name, digest, files)) {
            require(pointsTo(job, confirmed), "市场入口已变化");
            retireGeneration(path, root);
        }
    }
    if (QFileInfo(parent).isDir()) syncPath(parent);
    syncPath(root);
    require(pointsTo(job, confirmed), "市场入口已变化");
    require(QFile::remove(records() + "/state.json"), "无法结束市场更新");
    syncPath(records());
}
}
