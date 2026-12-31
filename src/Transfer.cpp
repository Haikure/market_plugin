#include "Transfer.h"
#include <QNetworkReply>
#include <QNetworkRequest>

namespace market {
Transfer::Transfer(QNetworkAccessManager* manager, QString prefix, QString relative, int limit, Done done)
    : Transfer(manager, prefix, QUrl("https://raw.githubusercontent.com/Haikure/market_plugin/main/" + relative),
               limit, std::move(done)) {}

Transfer::Transfer(QNetworkAccessManager* manager, QString prefix, QUrl url, int limit, Done done)
    : QObject(manager), manager(manager), prefix(prefix), original(url.toString()),
      limit(limit), done(std::move(done)) {
    tick.setTimerType(Qt::PreciseTimer);
    connect(&tick, &QTimer::timeout, this, &Transfer::reportProgress);
}

void Transfer::reportProgress() {
    if (cancelled || !progress || (lastProgress.isValid() && lastProgress.elapsed() < 200)) return;
    lastProgress.start();
    progress(received, window.sample(elapsed.elapsed(), received), viaProxy);
}

void Transfer::start(Check validate) {
    check = std::move(validate);
    request(!prefix.isEmpty());
}

void Transfer::startZip(const QString& path, const QString& sha, Progress report) {
    zip.setFileName(path);
    sha256 = sha;
    progress = std::move(report);
    request(!prefix.isEmpty());
}

void Transfer::request(bool proxy) {
    viaProxy = proxy;
    received = 0;
    failure.clear();
    bytes.clear();
    if (progress) {
        if (!zip.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
            done({}, "无法创建下载文件");
            deleteLater();
            return;
        }
        hash.reset();
        window = SpeedWindow();
        elapsed.start();
        tick.start(200);
    }
    QNetworkRequest req{QUrl(proxy ? prefix + "/" + original : original)};
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setMaximumRedirectsAllowed(5);
    req.setTransferTimeout(proxy ? 12000 : 25000);
    req.setRawHeader("User-Agent", "PenMods-Market");
    req.setRawHeader("Accept-Encoding", "identity");
    reply = manager->get(req);
    reply->setReadBufferSize(128 * 1024);
    connect(reply, &QNetworkReply::readyRead, this, &Transfer::drain);
    connect(reply, &QNetworkReply::finished, this, &Transfer::complete);
    if (progress) reportProgress();
}

void Transfer::cancel() {
    cancelled = true;
    if (reply && !reply->isFinished()) reply->abort();
}

void Transfer::drain() {
    while (!cancelled && failure.isEmpty() && reply->bytesAvailable() > 0) {
        const auto block = reply->read(65536);
        if (block.isEmpty()) break;
        received += block.size();
        if (received > limit) failure = "下载超过大小限制";
        else if (progress) {
            if (zip.write(block) != block.size()) failure = "磁盘空间不足";
            hash.addData(block);
        } else bytes.append(block);
        if (!failure.isEmpty() && !reply->isFinished()) {
            reply->abort();
            return;
        }
    }
}

void Transfer::complete() {
    tick.stop();
    drain();
    if (failure.isEmpty() && (reply->error() != QNetworkReply::NoError ||
            reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt() != 200))
        failure = "网络请求失败";
    reply->deleteLater();
    if (progress) {
        if (!zip.flush()) failure = "写入下载文件失败";
        zip.close();
        if (failure.isEmpty() && (received != limit || hash.result().toHex() != sha256.toLatin1()))
            failure = "安装包长度或 SHA-256 不匹配";
    } else if (failure.isEmpty() && (bytes.isEmpty() || !check(bytes))) failure = "服务器返回的内容无效";
    if (cancelled) failure = "已取消";
    else if (!failure.isEmpty() && viaProxy) {
        request(false);
        return;
    }
    if (progress && failure.isEmpty()) reportProgress();
    done(bytes, failure);
    deleteLater();
}
}
