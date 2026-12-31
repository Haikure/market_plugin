#include "Store.h"
#include "SafeZip.h"
#include "Preserve.h"
#include <QCryptographicHash>
#include <QDir>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLockFile>
#include <QSaveFile>
#include <QTemporaryDir>
#include <QThreadPool>
#include <QDebug>
#include <QUrl>
#include <QUuid>
#include <cerrno>
#include <linux/fs.h>
#include <stdexcept>
#include <sys/syscall.h>
#include <fcntl.h>
#include <unistd.h>

namespace market {
namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}
class OperationLock final {
public:
    explicit OperationLock(const QString& work) : lock(work + "/.ops.lock") {
        lock.setStaleLockTime(0);
        require(lock.tryLock(1000), "无法锁定待处理操作，请稍后重试");
    }
private:
    QLockFile lock;
};
class RemoveRetired final : public QRunnable {
public:
    explicit RemoveRetired(const QString& path) : path(path) {}
    void run() override {
        QLockFile lock(path + ".lock");
        lock.setStaleLockTime(0);
        if (!lock.tryLock(0)) return; // Another instance may already be cleaning this directory.
        if (QFileInfo::exists(path) && !removeTree(path))
            qWarning() << "市场暂存目录清理失败" << path;
    }
private:
    const QString path;
};

class PrepareDirectory final : public QTemporaryDir {
public:
    using QTemporaryDir::QTemporaryDir;
    ~PrepareDirectory() {
        if (isValid() && autoRemove()) {
            setAutoRemove(false);
            removeTree(path());
        }
    }
};
QString digest(const QByteArray& data) {
    return QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex();
}
QJsonObject metadata(const QString& path) {
    const QString file = path + "/metadata.json";
    if (QFileInfo(path).isSymLink() || QFileInfo(file).isSymLink()) return {};
    return QJsonDocument::fromJson(readFile(file, MaxPluginMetadata)).object();
}

void setInstalledIcon(const QString& unpacked, const QString& destination, QJsonObject& meta) {
    const auto source = meta.value("icon").toString();
    const auto directory = QString::fromLatin1(DevicePluginsDir) + '/' + QFileInfo(unpacked).fileName();
    const auto relative = SafeZip::iconRelativePath(source, directory);
    if (relative.isEmpty()) return;
    const auto url = QUrl::fromLocalFile(QDir(destination).absoluteFilePath(relative)).toString(QUrl::FullyEncoded);
    if (url == source) return;
    meta.insert("icon", url);
    const auto data = QJsonDocument(meta).toJson(QJsonDocument::Indented);
    require(data.size() <= MaxPluginMetadata && saveFile(unpacked + "/metadata.json", data),
            "无法写入安装后的图标地址");
}
QString fingerprint(const QJsonObject& meta) {
    return digest(QJsonDocument(meta).toJson(QJsonDocument::Compact));
}
bool move(const QString& from, const QString& to) {
    if (QFileInfo(to).isSymLink() || QFileInfo::exists(to)) return false;
    return QDir().rename(from, to);
}
bool publishFlag(const QString& from, const QString& to) {
    const auto source = QFile::encodeName(from);
    const auto target = QFile::encodeName(to);
    if (::syscall(SYS_renameat2, AT_FDCWD, source.constData(), AT_FDCWD, target.constData(), RENAME_NOREPLACE) == 0)
        return true;
    // Hard-link publication is also atomic on filesystems without RENAME_NOREPLACE.
    if (errno != ENOSYS && errno != EINVAL && errno != EOPNOTSUPP) return false;
    return ::link(source.constData(), target.constData()) == 0;
}
bool ownedFlag(const QString& path, const QJsonObject& op) {
    const auto token = op["token"].toString().toUtf8();
    return !token.isEmpty() && !QFileInfo(path).isSymLink() && readFile(path, 128) == token;
}

void stageUpdate(const QString& directory, const QString& destination, const QString& unpacked,
                 const QJsonObject& current, const QJsonObject& entry, QJsonObject& op, const OperationControl& control) {
    auto next = metadata(unpacked);
    require(next["id"] == current["id"] && next["version"] == entry["version"] &&
            newer(next["version"].toString(), current["version"].toString()), "更新内容不匹配");
    const auto paths = preservedPaths(entry);
    const auto defaults = directory + "/defaults";
    require(QDir().mkpath(defaults), "无法暂存更新包的默认数据");
    copyPreservedData(unpacked, defaults, paths, current, next, control);
    copyPreservedData(destination, unpacked, paths, current, next, control);
    setInstalledIcon(unpacked, destination, next);
    const auto folder = QFileInfo(unpacked).fileName();
    require(SafeZip::safeRelativePath(folder) && !folder.contains('/') && !folder.startsWith('.') &&
            QDir().mkpath(directory + "/new") && move(unpacked, directory + "/new/" + folder),
            "无法保存准备好的插件目录");
    op.insert("prepared_folder", folder);
    op.insert("replacement", fingerprint(next));
    op.remove("prepared_path");
}
}

QByteArray readFile(const QString& path, int limit) {
    QFile f(path);
    if (!QFileInfo(path).isFile() || !f.open(QIODevice::ReadOnly)) return {};
    const auto data = f.read(limit + 1);
    return data.size() <= limit ? data : QByteArray();
}

bool saveFile(const QString& path, const QByteArray& data) {
    QSaveFile f(path);
    return f.open(QIODevice::WriteOnly) && f.write(data) == data.size() && f.commit();
}

bool qmlOnly(const QJsonObject& meta) {
    return !meta["main_qml"].toString().isEmpty() &&
           (!meta.contains("main_so") || (meta["main_so"].isString() && meta["main_so"].toString().isEmpty()));
}

bool directoryIsUnmapped(const QString& path) {
    QFile mappings("/proc/self/maps");
    if (!mappings.open(QIODevice::ReadOnly)) return false;
    const auto bytes = mappings.readAll();
    if (bytes.isEmpty() || mappings.error() != QFileDevice::NoError) return false;
    const QFileInfo dir(path);
    const auto canonical = dir.canonicalFilePath();
    auto prefix = QFile::encodeName((canonical.isEmpty() ? dir.absoluteFilePath() : canonical) + '/');
    // Linux /proc/pid/maps escapes newline only. Spaces, tabs and backslashes are literal.
    prefix.replace("\n", "\\012");
    for (const auto& line : bytes.split('\n')) {
        const int start = line.indexOf('/');
        if (start >= 0 && line.mid(start).startsWith(prefix)) return false;
    }
    return true;
}

Store::Store(QString plugins, QString work, QString session)
    : plugins(plugins), work(work), session(session), cleanup(std::make_shared<QThreadPool>()) {
    cleanup->setMaxThreadCount(1);
    require(QDir().mkpath(plugins) && QDir().mkpath(work + "/ops") && QDir().mkpath(work + "/icons"),
            "市场目录不可写");
}

void Store::migrateLegacyWork(const QString& previous) const {
    const QFileInfo source(previous), destination(work);
    if (!source.exists() || source.absoluteFilePath() == destination.absoluteFilePath()) return;
    require(source.isDir() && !source.isSymLink() && !destination.isSymLink(), "旧版市场工作目录无效");
    require(!QFileInfo(previous + "/ops").isSymLink() && !QFileInfo(work + "/ops").isSymLink(), "市场待办目录无效");
    OperationLock previousOperations(previous);
    QLockFile previousStaging(previous + "/.staging.lock");
    previousStaging.setStaleLockTime(0);
    require(previousStaging.tryLock(1000), "旧版市场仍在使用工作目录，请重启主程序");
    OperationLock operations(work);
    QLockFile staging(work + "/.staging.lock");
    staging.setStaleLockTime(0);
    require(staging.tryLock(1000), "市场工作目录正在使用，请稍后重试");

    const Store legacy(plugins, previous, session);
    const auto jobs = legacy.pending();
    const auto current = pending();
    for (auto it = jobs.begin(); it != jobs.end(); ++it) {
        require(!current.contains(it.key()) || current.value(it.key()) == it.value(), "新旧目录有冲突的待办，已保留原记录");
        if (!current.contains(it.key()))
            require(move(legacy.job(it.key()), job(it.key())), "无法迁移市场待办，已保留原记录");
    }
    for (const QString& name : QStringList{"settings.json", "catalog.json"}) {
        const auto from = previous + '/' + name, to = work + '/' + name;
        require(!QFileInfo(from).isSymLink() && !QFileInfo(to).isSymLink(), "市场数据不能是符号链接");
        if (QFileInfo::exists(from) && !QFileInfo::exists(to))
            require(QFileInfo(from).isFile() && move(from, to), "无法迁移市场设置或缓存");
    }
    require(!QFileInfo(previous + "/icons").isSymLink() && !QFileInfo(work + "/icons").isSymLink(), "市场图标目录无效");
    for (const auto& file : QDir(previous + "/icons").entryInfoList(QDir::Files | QDir::NoSymLinks)) {
        const auto to = work + "/icons/" + file.fileName();
        require(!QFileInfo(to).isSymLink(), "市场图标不能是符号链接");
        if (!QFileInfo::exists(to)) require(move(file.absoluteFilePath(), to), "无法迁移市场图标缓存");
    }
}

QMap<QString, Local> Store::installed() const {
    QMap<QString, Local> result;
    for (const auto& dir : QDir(plugins).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        const auto meta = metadata(dir.absoluteFilePath());
        const auto id = meta["id"].toString();
        if (id.isEmpty()) continue;
        if (result.contains(id)) result[id].duplicate = true;
        else result.insert(id, Local{dir.fileName(), meta});
    }
    return result;
}

QString Store::job(const QString& id) const { return work + "/ops/" + digest(id.toUtf8()); }
QString Store::package(const QString& id) const { return job(id) + "/update.zip"; }

QString Store::staged(const QString& id) const {
    const auto op = pending().value(id);
    if (!op.contains("prepared_folder")) return {}; // ZIP-only jobs from older markets.
    const auto folder = op["prepared_folder"].toString();
    const auto directory = job(id) + "/new";
    require(SafeZip::safeRelativePath(folder) && !folder.contains('/') && !folder.startsWith('.') &&
            !QFileInfo(directory).isSymLink() && !QFileInfo(directory + '/' + folder).isSymLink(),
            "待更新的暂存目录无效");
    return directory + '/' + folder;
}

QString Store::target(const QJsonObject& op) const {
    const auto name = op["folder"].toString();
    require(SafeZip::safeRelativePath(name) && !name.contains('/') && !name.startsWith('.'),
            "待处理目录名无效");
    const auto path = plugins + "/" + name;
    require(!QFileInfo(path).isSymLink(), "插件目录已变为链接");
    return path;
}

QMap<QString, QJsonObject> Store::pending() const {
    QMap<QString, QJsonObject> result;
    for (const auto& dir : QDir(work + "/ops").entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks)) {
        const auto op = QJsonDocument::fromJson(readFile(dir.absoluteFilePath() + "/op.json")).object();
        const auto id = op["id"].toString();
        if (!id.isEmpty() && job(id) == dir.absoluteFilePath() &&
            (op["action"] == "update" || op["action"] == "remove"))
            result.insert(id, op);
    }
    return result;
}

bool Store::due(const QJsonObject& op) const {
    if (op["qml_only"].toBool())
        return op["action"] == "update" || (op["action"] == "remove" && op["confirmed"].toBool());
    return !session.isEmpty() && !op["session"].toString().isEmpty() && op["session"] != session;
}

void Store::install(const QJsonObject& entry, const QString& unpacked) {
    OperationLock lock(work);
    const auto id = entry["id"].toString();
    require(!installed().contains(id) && !pending().contains(id), "插件已存在，请刷新");
    auto meta = metadata(unpacked);
    require(meta["id"] == id && meta["version"] == entry["version"],
            "暂存插件已变化");
    const auto path = plugins + "/" + QFileInfo(unpacked).fileName();
    setInstalledIcon(unpacked, path, meta);
    require(move(unpacked, path), "安装目录已被占用或不可写");
}

void Store::schedule(const Local& plugin, const QJsonObject& update, const QString& unpacked,
                     const OperationControl& control) {
    OperationLock lock(work);
    const auto id = plugin.meta["id"].toString();
    require(id != MarketId, "请通过 PenMods 插件管理器手动管理市场自身");
    const auto actual = installed().value(id);
    require(!id.isEmpty() && !session.isEmpty() && !actual.duplicate && actual.folder == plugin.folder &&
            actual.meta == plugin.meta, "插件已变化或 ID 重复，请刷新");
    const bool removing = update.isEmpty();
    if (!removing) preservedPaths(update);
    require(removing || (update["id"] == id && newer(update["version"].toString(), plugin.meta["version"].toString())),
            "更新版本无效");
    const auto jobs = pending();
    require(!jobs.contains(id), "插件已有待处理操作");
    require(!(id == MarketId && removing && !jobs.isEmpty()) && jobs.value(MarketId)["action"] != "remove",
            "请先完成其他待处理操作");
    QJsonObject op{{"id", id}, {"session", session}, {"action", removing ? "remove" : "update"},
                   {"folder", plugin.folder}, {"original", fingerprint(plugin.meta)}, {"update", update}};
    op.insert("qml_only", qmlOnly(plugin.meta) && (removing || qmlOnly(metadata(unpacked))));
    const auto path = target(op);
    const auto flag = path + "/.disabled";
    require(!QFileInfo(flag).isSymLink() && !QFileInfo::exists(path + "/.loading"), "插件正在加载或状态异常");
    // Fully prepare outside the scanned tree before publishing the journal and flag.
    PrepareDirectory temp(work + "/prepare-XXXXXX");
    require(temp.isValid(), "无法创建更新准备目录");
    if (!removing) stageUpdate(temp.path(), path, unpacked, plugin.meta, update, op, control);
    const auto latest = installed().value(id);
    require(!latest.duplicate && latest.folder == plugin.folder && latest.meta == plugin.meta &&
            !QFileInfo(flag).isSymLink() && !QFileInfo::exists(path + "/.loading"),
            "准备期间插件已变化，请刷新后重试");
    const bool mark = id != MarketId && !QFileInfo::exists(flag);
    const auto token = QUuid::createUuid().toString(QUuid::WithoutBraces).toUtf8();
    if (mark) op.insert("token", QString::fromLatin1(token));
    require(saveFile(temp.filePath("op.json"), QJsonDocument(op).toJson()), "无法保存待处理操作");
    if (mark) require(saveFile(temp.filePath(".disabled"), token), "无法暂存停用标记");
    const auto dir = job(id);
    control.beginCommit();
    require(move(temp.path(), dir), "无法提交待处理操作");
    temp.setAutoRemove(false);
    if (mark && !publishFlag(dir + "/.disabled", flag)) {
        retire(id);
        throw std::runtime_error("无法创建停用标记");
    }
}

QString retireDirectory(const QString& path, const QString& work) {
    const auto trash = work + "/done-" + QUuid::createUuid().toString(QUuid::WithoutBraces);
    return move(path, trash) ? trash : QString();
}

bool Store::discardDirectory(const QString& path) const {
    const auto trash = retireDirectory(path, work);
    if (trash.isEmpty()) return false;
    cleanup->start(new RemoveRetired(trash));
    return true;
}

void Store::retryCleanup(bool waitForSpace) const {
    const auto retired = QDir(work).entryInfoList({"done-*"}, QDir::Dirs | QDir::NoSymLinks | QDir::NoDotAndDotDot);
    QStringList reclaim;
    for (const auto& dir : retired) {
        const auto suffix = dir.fileName().mid(5);
        const QUuid uuid(suffix);
        if (uuid.isNull() || uuid.toString(QUuid::WithoutBraces) != suffix) continue;
        cleanup->start(new RemoveRetired(dir.absoluteFilePath()));
        if (waitForSpace) reclaim.append(dir.absoluteFilePath());
    }
    if (waitForSpace) {
        cleanup->waitForDone();
        for (const auto& path : reclaim)
            require(!QFileInfo::exists(path), "上次暂存文件尚未清理，请稍后重试");
    }
}

void Store::retire(const QString& id) const {
    require(discardDirectory(job(id)), "无法清理待处理操作");
}

void Store::cancel(const QString& id, const QJsonObject& expected) {
    OperationLock lock(work);
    const auto op = pending().value(id);
    require(expected.isEmpty() || op == expected, "待处理记录已变化");
    const auto path = target(op);
    const auto old = job(id) + "/old";
    if (QFileInfo::exists(old)) {
        require(fingerprint(metadata(old)) == op["original"].toString() && move(old, path), "无法恢复原插件，已保留备份");
    }
    const auto flag = path + "/.disabled";
    if (ownedFlag(flag, op))
        require(metadata(path)["id"] == id && QFile::remove(flag), "无法撤销停用标记");
    retire(id);
}

void Store::confirmUninstall(const QString& id) {
    OperationLock lock(work);
    auto op = pending().value(id);
    require(op["action"] == "remove" && op["qml_only"].toBool(), "请先标记纯 QML 插件卸载");
    checked(op);
    op.insert("confirmed", true);
    require(saveFile(job(id) + "/op.json", QJsonDocument(op).toJson()), "无法确认卸载");
}

Store::Recovery Store::recover(const QString& id) {
    OperationLock lock(work);
    const auto op = pending().value(id);
    require(due(op), "请先确认卸载或重启主程序");
    const auto path = target(op);
    const auto old = job(id) + "/old";
    const bool backedUp = QFileInfo::exists(old);
    if (backedUp)
        require(fingerprint(metadata(old)) == op["original"].toString(), "原插件备份已变化");
    // After a crash the new plugin may already be loaded. Only discard the backup here.
    if (op["action"] == "update" && (backedUp || id == MarketId) &&
        fingerprint(metadata(path)) == op["replacement"].toString()) {
        retire(id);
        return Recovery::Committed;
    }
    if (backedUp && op["action"] == "remove" && !QFileInfo::exists(path)) {
        retire(id);
        return Recovery::Committed;
    }
    const QFileInfo flag(path + "/.disabled");
    if (!backedUp && op.contains("token") && !flag.exists() && !flag.isSymLink() &&
        fingerprint(metadata(path)) == op["original"].toString()) {
        retire(id);
        return Recovery::Cancelled;
    }
    return Recovery::None;
}

Local Store::checked(const QJsonObject& op) const {
    const auto id = op["id"].toString();
    const auto path = target(op);
    const auto old = job(id) + "/old";
    if (QFileInfo::exists(old))
        require(fingerprint(metadata(old)) == op["original"].toString() && move(old, path), "备份待恢复，原目录已被占用");
    const auto local = installed().value(id);
    require(!local.duplicate && local.folder == op["folder"].toString() && fingerprint(local.meta) == op["original"].toString(),
            "插件身份已变化，已停止操作");
    require(!op["qml_only"].toBool() || qmlOnly(local.meta), "插件已不是纯 QML 插件");
    const auto flag = path + "/.disabled";
    require(!QFileInfo::exists(path + "/.loading") &&
            (id == MarketId || (op.contains("token") ? ownedFlag(flag, op) : QFileInfo(flag).isFile() && !QFileInfo(flag).isSymLink())),
            "启用状态已变化，请撤销后重试");
    return local;
}

void Store::prepareUpdate(const QString& id, const QString& unpacked, const QJsonObject& operation,
                          const OperationControl& control) {
    // Migrate an already pending ZIP-only update without discarding the user's request.
    OperationLock lock(work);
    auto op = pending().value(id);
    require(op == operation && due(op) && op["action"] == "update" && !op.contains("prepared_folder"),
            "待更新记录已变化或尚未重启");
    const auto local = checked(op);
    PrepareDirectory temp(work + "/prepare-XXXXXX");
    require(temp.isValid(), "无法创建更新准备目录");
    stageUpdate(temp.path(), target(op), unpacked, local.meta, op["update"].toObject(), op, control);
    control.beginCommit();
    for (const QString& name : QStringList{"defaults", "new"}) {
        const auto destination = job(id) + '/' + name;
        require(!QFileInfo(destination).isSymLink() &&
                (!QFileInfo::exists(destination) || removeTree(destination)) &&
                move(temp.filePath(name), destination), "无法保存准备好的插件目录");
    }
    require(saveFile(job(id) + "/op.json", QJsonDocument(op).toJson()), "无法记录更新准备阶段");
}

void Store::refreshUpdate(const QJsonObject& operation, const QByteArray& refreshToken, const OperationControl& control) {
    const auto id = operation["id"].toString();
    OperationLock lock(work);
    const auto op = pending().value(id);
    require(op == operation && due(op) && op["action"] == "update", "待更新记录已变化或尚未重启");
    const auto local = checked(op);
    const auto unpacked = staged(id);
    const auto next = metadata(unpacked);
    require(!unpacked.isEmpty() && fingerprint(next) == op["replacement"].toString(), "暂存插件已变化");
    const auto defaults = job(id) + "/defaults";
    require(QFileInfo(defaults).isDir() && !QFileInfo(defaults).isSymLink(), "默认数据暂存目录无效");
    // Invalidate every prior refresh before changing the staged tree, including on retries after a crash.
    const auto ready = job(id) + "/sync-ready";
    require(!refreshToken.isEmpty() && (!QFileInfo::exists(ready) || QFile::remove(ready)), "无法开始同步用户数据");
    refreshPreservedData(target(op), defaults, unpacked, preservedPaths(op["update"].toObject()), local.meta, next, control);
    control.checkpoint();
    require(saveFile(ready, refreshToken), "无法记录数据同步完成");
}

void Store::apply(const QJsonObject& operation, const QByteArray& refreshToken) {
    const auto id = operation["id"].toString();
    OperationLock lock(work);
    require(id != MarketId, "请通过 PenMods 插件管理器手动管理市场自身");
    const auto op = pending().value(id);
    require(!operation.isEmpty() && op == operation && due(op), "待处理记录已变化或尚未确认");
    if (op["action"] == "update")
        require(!refreshToken.isEmpty() && readFile(job(id) + "/sync-ready", 128) == refreshToken,
                "本次数据同步已失效，请重新同步");
    const auto local = checked(op);
    const auto path = target(op);
    const auto old = job(id) + "/old";
    const bool updating = op["action"] == "update";
    if (updating) {
        const auto unpacked = staged(id);
        const auto next = metadata(unpacked);
        require(!unpacked.isEmpty() && next["id"] == id && next["version"] == op["update"].toObject()["version"] &&
                fingerprint(next) == op["replacement"].toString() &&
                newer(next["version"].toString(), local.meta["version"].toString()), "更新内容不匹配");
        require(!op["qml_only"].toBool() || qmlOnly(next), "新版包含 SO，请撤销后重新更新");
        if (!op.contains("token"))
            require(saveFile(unpacked + "/.disabled", {}), "无法保留停用状态");
        if (QFileInfo::exists(path + "/.locked"))
            require(saveFile(unpacked + "/.locked", {}), "无法保留密码锁定状态");
        else if (QFileInfo::exists(unpacked + "/.locked"))
            require(QFile::remove(unpacked + "/.locked"), "无法刷新密码锁定状态");
    }
    require(move(path, old), "无法备份插件目录");
    if (updating && !move(staged(id), path)) {
        require(move(old, path), "原目录恢复失败，已保留备份");
        throw std::runtime_error("替换失败，已恢复原目录");
    }
    retire(id);
}
} // namespace market
