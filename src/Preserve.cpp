#include "Preserve.h"
#include "SafeZip.h"
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QSaveFile>
#include <QSet>
#include <algorithm>
#include <cerrno>
#include <dirent.h>
#include <fcntl.h>
#include <memory>
#include <sys/stat.h>
#include <unistd.h>
#include <stdexcept>

namespace market {
namespace {
void require(bool ok, const char* message) {
    if (!ok) throw std::runtime_error(message);
}

bool within(const QString& path, const QString& directory) {
    return path == directory || path.startsWith(directory + '/');
}

bool existingPath(const QString& root, const QString& relative) {
    QString path = root;
    const auto parts = relative.split('/');
    for (int i = 0; i < parts.size(); ++i) {
        path += '/' + parts[i];
        const QFileInfo info(path);
        require(!info.isSymLink(), "保留数据的路径不能包含符号链接");
        if (!info.exists()) return false;
        require(i == parts.size() - 1 || info.isDir(), "保留数据的父路径不是目录");
    }
    return true;
}

struct CloseDirectory {
    void operator()(DIR* dir) const { ::closedir(dir); }
};
using Directory = std::unique_ptr<DIR, CloseDirectory>;

class DirectoryPath {
public:
    DirectoryPath() = default;
    ~DirectoryPath() { if (fd != AT_FDCWD) ::close(fd); }
    void descend(const QString& name) {
        const int next = ::openat(fd, QFile::encodeName(name).constData(), O_PATH | O_CLOEXEC | O_NOFOLLOW | O_DIRECTORY);
        require(next >= 0, "无法进入用户数据目录");
        if (fd != AT_FDCWD) ::close(fd);
        fd = next;
    }
    int descriptor() const { return fd; }
private:
    Q_DISABLE_COPY(DirectoryPath)
    int fd = AT_FDCWD;
};

Directory openDirectory(int parent, const QByteArray& name) {
    int fd = ::openat(parent, name.constData(), O_RDONLY | O_CLOEXEC | O_NOFOLLOW | O_DIRECTORY);
    require(fd >= 0, "无法打开用户数据目录");
    Directory dir(::fdopendir(fd));
    if (!dir) ::close(fd);
    require(bool(dir), "无法读取用户数据目录");
    return dir;
}

void copyNode(int parent, const QByteArray& name, const QString& destination, int depth,
              const OperationControl& control) {
    control.checkpoint();
    require(depth <= 128, "保留数据的目录层级过深");
    struct stat source;
    require(::fstatat(parent, name.constData(), &source, AT_SYMLINK_NOFOLLOW) == 0, "无法检查用户数据");
    const QFileInfo to(destination);
    require(!S_ISLNK(source.st_mode) && !to.isSymLink(), "保留数据不能包含符号链接");
    const auto target = QFile::encodeName(destination);
    if (S_ISDIR(source.st_mode)) {
        require(!to.exists() || to.isDir(), "用户数据与更新包的文件类型冲突");
        auto dir = openDirectory(parent, name);
        require((to.exists() || ::mkdir(target.constData(), 0700) == 0) && ::chmod(target.constData(), 0700) == 0,
                "无法创建用户数据目录");
        for (;;) {
            control.checkpoint();
            errno = 0;
            const auto* child = ::readdir(dir.get());
            if (!child) {
                require(errno == 0, "无法枚举用户数据目录");
                break;
            }
            const QByteArray childName(child->d_name);
            if (childName == "." || childName == "..") continue;
            const auto decoded = QFile::decodeName(childName);
            require(QFile::encodeName(decoded) == childName, "用户数据文件名无效");
            copyNode(::dirfd(dir.get()), childName, destination + '/' + decoded, depth + 1, control);
        }
        require(::chmod(target.constData(), source.st_mode & 0777) == 0, "无法保留用户数据目录权限");
        return;
    }
    require(S_ISREG(source.st_mode) && (!to.exists() || to.isFile()), "用户数据与更新包的文件类型冲突或包含特殊文件");
    int fd = ::openat(parent, name.constData(), O_RDONLY | O_CLOEXEC | O_NONBLOCK | O_NOFOLLOW);
    require(fd >= 0, "无法读取用户数据");
    QFile input;
    if (!input.open(fd, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
        ::close(fd);
        throw std::runtime_error("无法读取用户数据");
    }
    require(::fstat(fd, &source) == 0 && S_ISREG(source.st_mode), "用户数据已变为特殊文件");
    // Only unlink the private staging name. Link the open inode even if the live name is replaced.
    require(!to.exists() || QFile::remove(destination), "无法替换暂存数据");
    const auto handle = QByteArray("/proc/self/fd/") + QByteArray::number(fd);
    if (::linkat(AT_FDCWD, handle.constData(), AT_FDCWD, target.constData(), AT_SYMLINK_FOLLOW) == 0) return;
    QSaveFile output(destination);
    require(output.open(QIODevice::WriteOnly), "无法写入待保留的用户数据");
    while (true) {
        control.checkpoint();
        const auto block = input.read(64 * 1024);
        require(input.error() == QFileDevice::NoError, "读取用户数据失败");
        if (block.isEmpty()) break;
        require(output.write(block) == block.size(), "保留用户数据失败，请检查剩余空间");
    }
    require(::fchmod(output.handle(), source.st_mode & 0777) == 0 && output.commit(), "无法保存用户数据");
}
}

QStringList preservedPaths(const QJsonObject& entry) {
    if (!entry.contains("preserve_paths")) return {};
    const auto value = entry["preserve_paths"];
    require(value.isArray() && value.toArray().size() <= 64, "preserve_paths 必须为最多 64 项的路径数组");
    const QStringList reserved{"metadata.json", ".disabled", ".loading", ".locked"};
    QSet<QString> seen;
    QStringList paths;
    for (const auto& item : value.toArray()) {
        require(item.isString() && SafeZip::safeRelativePath(item.toString()), "preserve_paths 包含无效的相对路径");
        auto path = item.toString();
        if (path.endsWith('/')) path.chop(1);
        const auto key = path.toCaseFolded();
        require(!reserved.contains(key.section('/', 0, 0)) && !seen.contains(key),
                "preserve_paths 不能包含重复路径、metadata.json 或宿主状态标记");
        seen.insert(key);
        paths.append(path);
    }
    std::sort(paths.begin(), paths.end());
    return paths;
}

void copyPreservedData(const QString& source, const QString& destination, const QStringList& paths,
                       const QJsonObject& current, const QJsonObject& replacement, const OperationControl& control) {
    // Validate all declarations before copying, including paths not created yet.
    for (const auto& path : paths) {
        const auto key = path.toCaseFolded();
        for (const auto& meta : {current, replacement}) {
            for (const QString& field : QStringList{"main_qml", "main_so"}) {
                const auto entry = meta[field].toString().toCaseFolded();
                require(entry.isEmpty() || (!within(entry, key) && !within(key, entry)),
                        "保留路径不能包含插件程序入口");
            }
        }
    }
    if (paths.isEmpty()) return;
    const QFileInfo from(source), to(destination);
    require(from.isDir() && to.isDir() && !from.isSymLink() && !to.isSymLink() &&
            !within(to.canonicalFilePath(), from.canonicalFilePath()) &&
            !within(from.canonicalFilePath(), to.canonicalFilePath()), "用户数据暂存目录无效");
    QStringList copied;
    for (const auto& path : paths) {
        control.checkpoint();
        if (std::any_of(copied.begin(), copied.end(), [&path](const QString& parent) {
                return within(path, parent);
            })) continue;
        if (!existingPath(source, path)) continue;
        existingPath(destination, path);
        const auto parts = path.split('/');
        DirectoryPath dir;
        dir.descend(source);
        for (int i = 0; i < parts.size() - 1; ++i)
            dir.descend(parts[i]);
        const auto target = destination + '/' + path;
        require(QDir().mkpath(QFileInfo(target).absolutePath()), "无法创建用户数据目录");
        copyNode(dir.descriptor(), QFile::encodeName(parts.last()), target, 0, control);
        copied.append(path);
    }
}

// Called only on discarded trees and private staging paths. Never chmod a shared file inode.
bool removeTree(const QString& path, const OperationControl& control) {
    control.checkpoint();
    const QFileInfo info(path);
    if (info.isSymLink() || !info.isDir()) return QFile::remove(path);
    if (!info.isReadable() || !info.isWritable() || !info.isExecutable()) {
        if (!QFile::setPermissions(path, info.permissions() | QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner))
            return false;
    }
    QDirIterator it(path, QDir::AllEntries | QDir::NoDotAndDotDot | QDir::Hidden | QDir::System);
    while (it.hasNext())
        if (!removeTree(it.next(), control)) return false;
    return QDir().rmdir(path);
}

void refreshPreservedData(const QString& source, const QString& defaults, const QString& destination,
                          const QStringList& paths, const QJsonObject& current, const QJsonObject& replacement,
                          const OperationControl& control) {
    // Rebuild from package defaults so files deleted while awaiting restart stay deleted.
    // Only the staged copy is changed; the installed data remains available for rollback.
    for (const auto& path : paths) {
        if (!existingPath(destination, path)) continue;
        const auto file = destination + '/' + path;
        require(removeTree(file, control), "无法刷新暂存的用户数据");
    }
    copyPreservedData(defaults, destination, paths, current, replacement, control);
    copyPreservedData(source, destination, paths, current, replacement, control);
}
}
