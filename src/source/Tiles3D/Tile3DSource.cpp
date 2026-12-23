#include "maplite/source/Tiles3D/Tile3DSource.h"

#include <QCryptographicHash>
#include <QDir>
#include <QEventLoop>
#include <QFile>
#include <QFileInfo>
#include <QMetaObject>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimer>
#include <QUrl>
#include <algorithm>
#include <climits>
#include <functional>
#include <memory>

namespace maplite {
namespace source {
namespace {

class FunctionRunnable : public QRunnable {
public:
    explicit FunctionRunnable(std::function<void()> fn)
        : fn_(std::move(fn))
    {
        setAutoDelete(true);
    }
    void run() override
    {
        if (fn_) {
            fn_();
        }
    }

private:
    std::function<void()> fn_;
};

QString sha1Hex(const QString& text, int maxLen = 0)
{
    const QByteArray h = QCryptographicHash::hash(text.toUtf8(), QCryptographicHash::Sha1).toHex();
    const QString s = QString::fromLatin1(h);
    return maxLen > 0 ? s.left(maxLen) : s;
}

bool isHttpUrl(const QUrl& u)
{
    const QString scheme = u.scheme().toLower();
    return scheme == QLatin1String("http") || scheme == QLatin1String("https");
}

QNetworkRequest makeResourceRequest(const QUrl& url, const QHash<QString, QString>& headers,
                                    const QString& token)
{
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "MapLiteQt/0.1 (3D Tiles)");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);
    for (auto it = headers.begin(); it != headers.end(); ++it) {
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    }
    if (!token.isEmpty()) {
        req.setRawHeader("Authorization", QByteArray("Bearer ") + token.toUtf8());
    }
    return req;
}

/** Blocking GET for glTF external resources (images/buffers) on a parse worker thread. */
QByteArray fetchResourceBlocking(QNetworkAccessManager& nam, const QUrl& url,
                                 const QHash<QString, QString>& headers,
                                 const QString& token, QString* error)
{
    QNetworkReply* reply = nam.get(makeResourceRequest(url, headers, token));
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    bool timedOut = false;
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        reply->abort();
        loop.quit();
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    timer.start(15000);
    if (!reply->isFinished()) {
        loop.exec();
    }
    QByteArray data;
    if (timedOut) {
        if (error) *error = QStringLiteral("request timed out");
    } else if (reply->error() != QNetworkReply::NoError) {
        if (error) *error = reply->errorString();
    } else {
        const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        if (status >= 200 && status < 300) {
            data = reply->readAll();
        } else if (error) {
            *error = QStringLiteral("HTTP %1").arg(status);
        }
    }
    reply->disconnect();
    delete reply;
    return data;
}

/** Fetch all external glTF resources concurrently (one QNAM request per URI). */
QHash<QString, QByteArray> fetchResourcesConcurrent(QNetworkAccessManager& nam,
                                                    const QVector<QUrl>& urls,
                                                    const QHash<QString, QString>& headers,
                                                    const QString& token)
{
    QHash<QString, QByteArray> out;
    QVector<QNetworkReply*> replies;
    QHash<QNetworkReply*, QString> keys;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    int remaining = 0;
    bool timedOut = false;
    auto handleFinished = [&](QNetworkReply* r) {
        if (!keys.contains(r)) {
            return;
        }
        const QString key = keys.take(r);
        if (!timedOut && r->error() == QNetworkReply::NoError) {
            const int status = r->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
            if (status >= 200 && status < 300) {
                out.insert(key, r->readAll());
            }
        }
        if (--remaining <= 0) {
            loop.quit();
        }
    };
    for (const QUrl& url : urls) {
        if (url.isLocalFile()) {
            QFile f(url.toLocalFile());
            if (f.open(QIODevice::ReadOnly)) {
                out.insert(url.toString(), f.readAll());
            }
        } else if (isHttpUrl(url)) {
            QNetworkReply* r = nam.get(makeResourceRequest(url, headers, token));
            replies.push_back(r);
            keys.insert(r, url.toString());
            ++remaining;
            QObject::connect(r, &QNetworkReply::finished, &loop,
                             [&, r]() { handleFinished(r); });
            if (r->isFinished()) {
                handleFinished(r);
            }
        }
    }
    if (replies.isEmpty()) {
        return out;
    }
    QObject::connect(&timer, &QTimer::timeout, &loop, [&]() {
        timedOut = true;
        for (QNetworkReply* r : replies) {
            if (keys.contains(r)) {
                r->abort();
            }
        }
        loop.quit();
    });
    timer.start(30000);
    if (remaining > 0) {
        loop.exec();
    }
    timer.stop();
    for (QNetworkReply* r : replies) {
        r->disconnect();
        delete r;
    }
    return out;
}

} // namespace

Tile3DSource::Tile3DSource(QObject* parent)
    : QObject(parent)
{
    nam_ = new QNetworkAccessManager(this);
    retryClock_.start();
    retryTimer_ = new QTimer(this);
    retryTimer_->setSingleShot(true);
    connect(retryTimer_, &QTimer::timeout, this, &Tile3DSource::onRetryTimer);
    pool_.setMaxThreadCount(std::max(1, parseThreadCount_));
    pool_.setExpiryTimeout(30000);
}

Tile3DSource::~Tile3DSource()
{
    if (tilesetReply_) {
        tilesetReply_->disconnect(this);
        tilesetReply_->abort();
        tilesetReply_->deleteLater();
        tilesetReply_ = nullptr;
    }
    for (auto it = inflight_.begin(); it != inflight_.end(); ++it) {
        if (it.value()) {
            it.value()->disconnect(this);
            it.value()->abort();
            it.value()->deleteLater();
        }
    }
    inflight_.clear();
    pool_.waitForDone(3000);
}

void Tile3DSource::setUrl(const QString& url)
{
    url_ = url.trimmed();
}

void Tile3DSource::setLocalPath(const QString& path)
{
    url_ = QUrl::fromLocalFile(QFileInfo(path).absoluteFilePath()).toString();
}

void Tile3DSource::setToken(const QString& token)
{
    token_ = token;
}

void Tile3DSource::setHeaders(const QHash<QString, QString>& headers)
{
    headers_ = headers;
}

void Tile3DSource::setDiskCacheEnabled(bool enabled)
{
    diskCacheEnabled_ = enabled;
}

void Tile3DSource::setCacheDirectory(const QString& dir)
{
    cacheDirectory_ = dir;
}

QString Tile3DSource::cacheDirectory() const
{
    if (!cacheDirectory_.isEmpty()) {
        return cacheDirectory_;
    }
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/maplite/tiles3d");
}

void Tile3DSource::setMemoryBudgetMB(int mb)
{
    memoryBudgetMB_ = std::max(16, mb);
}

void Tile3DSource::setMaxConcurrentRequests(int n)
{
    maxConcurrent_ = std::clamp(n, 1, 64);
}

void Tile3DSource::setParseThreadCount(int n)
{
    parseThreadCount_ = std::clamp(n, 1, 16);
    pool_.setMaxThreadCount(parseThreadCount_);
}

void Tile3DSource::setRetryBackoff(int initialMs, int maxMs)
{
    retryInitialMs_ = std::max(10, initialMs);
    retryMaxMs_ = std::max(retryInitialMs_, maxMs);
}

void Tile3DSource::setMaxRetries(int maxRetries)
{
    maxRetries_ = maxRetries;
}

QString Tile3DSource::resolvedUrlString(const QString& raw) const
{
    QString s = raw;
    if (!token_.isEmpty()) {
        s.replace(QStringLiteral("{token}"), token_);
        s.replace(QStringLiteral("{key}"), token_);
    }
    return s;
}

QNetworkRequest Tile3DSource::makeRequest(const QUrl& url) const
{
    QNetworkRequest req(url);
    req.setRawHeader("User-Agent", "MapLiteQt/0.1 (3D Tiles)");
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
    req.setTransferTimeout(15000);
    for (auto it = headers_.begin(); it != headers_.end(); ++it) {
        req.setRawHeader(it.key().toUtf8(), it.value().toUtf8());
    }
    if (!token_.isEmpty()) {
        req.setRawHeader("Authorization", QByteArray("Bearer ") + token_.toUtf8());
    }
    return req;
}

QByteArray Tile3DSource::readLocalFile(const QUrl& url) const
{
    if (!url.isLocalFile()) {
        return {};
    }
    QFile f(url.toLocalFile());
    if (!f.open(QIODevice::ReadOnly)) {
        return {};
    }
    return f.readAll();
}

bool Tile3DSource::isLocalUrl(const QUrl& url) const
{
    return url.isLocalFile() || url.scheme().isEmpty();
}

QString Tile3DSource::cacheRootDir() const
{
    return cacheDirectory();
}

QString Tile3DSource::tilesetCachePath() const
{
    if (url_.isEmpty() || QUrl(url_).isLocalFile()) {
        return {};
    }
    return cacheRootDir() + QLatin1Char('/') + sha1Hex(url_, 16)
        + QStringLiteral("/tileset.json");
}

QString Tile3DSource::cacheFilePath(const QString& resolvedUrl) const
{
    if (resolvedUrl.isEmpty() || QUrl(resolvedUrl).isLocalFile()) {
        return {};
    }
    return cacheRootDir() + QLatin1Char('/') + sha1Hex(url_, 16)
        + QStringLiteral("/content/") + sha1Hex(resolvedUrl) + QStringLiteral(".bin");
}

void Tile3DSource::load()
{
    if (url_.isEmpty()) {
        lastError_ = QStringLiteral("3D Tiles URL is empty");
        emit tilesetLoadFailed(lastError_);
        return;
    }
    if (loadingTileset_) {
        return;
    }
    loadingTileset_ = true;
    lastError_.clear();
    const QString resolved = resolvedUrlString(url_);
    const QUrl qurl(resolved);
    if (isLocalUrl(qurl)) {
        const QByteArray bytes = readLocalFile(qurl);
        loadingTileset_ = false;
        if (bytes.isEmpty()) {
            lastError_ = QStringLiteral("failed to read local tileset.json: %1").arg(resolved);
            emit tilesetLoadFailed(lastError_);
            return;
        }
        onTilesetBytes(bytes, qurl, QString());
        return;
    }
    if (!isHttpUrl(qurl)) {
        loadingTileset_ = false;
        lastError_ = QStringLiteral("unsupported 3D Tiles URL scheme: %1").arg(qurl.scheme());
        emit tilesetLoadFailed(lastError_);
        return;
    }
    QNetworkReply* reply = nam_->get(makeRequest(qurl));
    tilesetReply_ = reply;
    connect(reply, &QNetworkReply::finished, this, &Tile3DSource::onTilesetReplyFinished);
}

void Tile3DSource::onTilesetReplyFinished()
{
    QNetworkReply* reply = tilesetReply_;
    if (!reply) {
        return;
    }
    tilesetReply_ = nullptr;
    const QByteArray bytes = reply->readAll();
    const QNetworkReply::NetworkError err = reply->error();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString errStr = reply->errorString();
    reply->deleteLater();

    loadingTileset_ = false;
    if (err != QNetworkReply::NoError || status < 200 || status >= 300) {
        // Fallback to disk cache if available.
        const QString cachePath = tilesetCachePath();
        if (diskCacheEnabled_ && !cachePath.isEmpty() && QFile::exists(cachePath)) {
            QFile f(cachePath);
            if (f.open(QIODevice::ReadOnly)) {
                const QByteArray cached = f.readAll();
                if (!cached.isEmpty()) {
                    onTilesetBytes(cached, QUrl(resolvedUrlString(url_)), QString());
                    return;
                }
            }
        }
        lastError_ = QStringLiteral("tileset request failed (%1): %2").arg(status).arg(errStr);
        emit tilesetLoadFailed(lastError_);
        return;
    }
    if (diskCacheEnabled_) {
        const QString cachePath = tilesetCachePath();
        if (!cachePath.isEmpty() && !bytes.isEmpty()) {
            QDir().mkpath(QFileInfo(cachePath).absolutePath());
            QSaveFile f(cachePath);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(bytes);
                f.commit();
            }
        }
    }
    onTilesetBytes(bytes, QUrl(resolvedUrlString(url_)), QString());
}

void Tile3DSource::onTilesetBytes(const QByteArray& bytes, const QUrl& baseUrl,
                                  const QString& error)
{
    if (!error.isEmpty()) {
        loadingTileset_ = false;
        lastError_ = error;
        emit tilesetLoadFailed(error);
        return;
    }
    QString err;
    QSharedPointer<Tileset> ts = parseTilesetJson(bytes, baseUrl, &err);
    loadingTileset_ = false;
    if (!ts) {
        lastError_ = err.isEmpty() ? QStringLiteral("failed to parse tileset.json") : err;
        emit tilesetLoadFailed(lastError_);
        return;
    }
    tileset_ = ts;
    pending_.clear();
    contents_.clear();
    contentLastUsed_.clear();
    contentBytes_.clear();
    totalContentBytes_ = 0;
    retryStates_.clear();
    permanentlyFailed_.clear();
    canceled_.clear();
    emit tilesetLoaded(ts->nodeCount);
}

void Tile3DSource::clear()
{
    if (tilesetReply_) {
        tilesetReply_->disconnect(this);
        tilesetReply_->abort();
        tilesetReply_->deleteLater();
        tilesetReply_ = nullptr;
    }
    for (auto it = inflight_.begin(); it != inflight_.end(); ++it) {
        if (it.value()) {
            it.value()->disconnect(this);
            it.value()->abort();
            it.value()->deleteLater();
        }
    }
    inflight_.clear();
    pending_.clear();
    canceled_.clear();
    parseTasks_.clear();
    contents_.clear();
    contentLastUsed_.clear();
    contentBytes_.clear();
    totalContentBytes_ = 0;
    retryStates_.clear();
    permanentlyFailed_.clear();
    tileset_.reset();
    loadingTileset_ = false;
    if (retryTimer_) {
        retryTimer_->stop();
    }
    pool_.clear();
}

void Tile3DSource::requestTile(const QString& tileId, double priority)
{
    if (!tileset_ || !tileset_->root) {
        return;
    }
    auto node = tileset_->nodeIndex.value(tileId);
    if (!node) node = findTile3DNode(tileset_->root, tileId);
    if (!node) {
        return;
    }
    if (contents_.contains(tileId)) {
        contentLastUsed_[tileId] = ++useClock_;
        return;
    }
    if (permanentlyFailed_.contains(tileId)) {
        return;
    }
    if (parseTasks_.contains(tileId) || inflight_.contains(tileId)) {
        return;
    }
    if (node->contentIsExternalTileset && node->externalTilesetLoaded) {
        return;
    }
    if (!node->content) {
        return;
    }
    if (retryStates_.contains(tileId)) {
        const qint64 now = retryClock_.elapsed();
        if (now < retryStates_[tileId].nextRetryMs) {
            scheduleRetryWake();
            return;
        }
        retryStates_[tileId].nextRetryMs = 0;
    }
    auto it = pending_.find(tileId);
    if (it != pending_.end()) {
        it->priority = std::max(it->priority, priority);
    } else {
        pending_.insert(tileId, PendingRequest{tileId, priority});
    }
    drainPendingQueue();
}

void Tile3DSource::cancelTile(const QString& tileId)
{
    pending_.remove(tileId);
    canceled_.insert(tileId);
    if (inflight_.contains(tileId)) {
        QNetworkReply* reply = inflight_.take(tileId);
        if (reply) {
            reply->abort();
        }
    }
}

void Tile3DSource::touchTile(const QString& tileId)
{
    if (contents_.contains(tileId)) {
        contentLastUsed_[tileId] = ++useClock_;
    }
}

void Tile3DSource::setPinnedTiles(const QSet<QString>& tileIds)
{
    if (pinnedTiles_ == tileIds) {
        return;
    }
    pinnedTiles_ = tileIds;
    trimMemoryCache();
}

void Tile3DSource::drainPendingQueue()
{
    if (!tileset_ || !tileset_->root) {
        return;
    }
    while (true) {
        const int active = inflight_.size() + parseTasks_.size();
        if (active >= maxConcurrent_ || pending_.isEmpty()) {
            break;
        }
        // Pick highest priority request.
        QString bestId;
        double bestPriority = -1e300;
        for (auto it = pending_.begin(); it != pending_.end(); ++it) {
            if (it->priority > bestPriority) {
                bestPriority = it->priority;
                bestId = it.key();
            }
        }
        if (bestId.isEmpty()) {
            break;
        }
        pending_.remove(bestId);
        auto node = tileset_->nodeIndex.value(bestId);
        if (!node) node = findTile3DNode(tileset_->root, bestId);
        if (!node || !node->content) {
            continue;
        }
        const QString resolved = resolvedUrlString(node->content->resolvedUrl);
        const QUrl qurl(resolved);
        const bool external = node->contentIsExternalTileset;
        if (isLocalUrl(qurl)) {
            startParseTask(bestId, resolved, QByteArray(), false, QString(), external,
                           node->gltfUpAxis);
            continue;
        }
        const QString cachePath = diskCacheEnabled_ ? cacheFilePath(resolved) : QString();
        if (!cachePath.isEmpty() && QFile::exists(cachePath)) {
            startParseTask(bestId, resolved, QByteArray(), true, cachePath, external,
                           node->gltfUpAxis);
            continue;
        }
        startContentFetch(bestId, node, resolved);
    }
}

void Tile3DSource::startContentFetch(const QString& tileId,
                                     const QSharedPointer<Tile3DNode>& node,
                                     const QString& resolvedUrl)
{
    Q_UNUSED(node);
    const QUrl url(resolvedUrl);
    QNetworkReply* reply = nam_->get(makeRequest(url));
    inflight_.insert(tileId, reply);
    connect(reply, &QNetworkReply::finished, this,
            [this, reply, tileId]() { handleContentReply(reply, tileId); });
}

void Tile3DSource::handleContentReply(QNetworkReply* reply, const QString& tileId)
{
    if (!reply) {
        return;
    }
    if (inflight_.value(tileId) == reply) {
        inflight_.remove(tileId);
    }
    const bool wasCanceled = canceled_.remove(tileId);
    const QByteArray bytes = reply->readAll();
    const QNetworkReply::NetworkError err = reply->error();
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QString errStr = reply->errorString();
    reply->deleteLater();

    if (wasCanceled) {
        drainPendingQueue();
        return;
    }
    if (err != QNetworkReply::NoError || status < 200 || status >= 300) {
        noteNetworkFailure(tileId, QStringLiteral("content request failed (%1): %2")
                                        .arg(status).arg(errStr));
        drainPendingQueue();
        return;
    }
    auto node = tileset_ ? tileset_->nodeIndex.value(tileId) : nullptr;
    if (tileset_ && !node) node = findTile3DNode(tileset_->root, tileId);
    if (!node || !node->content) {
        drainPendingQueue();
        return;
    }
    const QString resolved = resolvedUrlString(node->content->resolvedUrl);
    const QString cachePath = diskCacheEnabled_ ? cacheFilePath(resolved) : QString();
    startParseTask(tileId, resolved, bytes, false, cachePath, node->contentIsExternalTileset,
                   node->gltfUpAxis);
    drainPendingQueue();
}

void Tile3DSource::startParseTask(const QString& tileId, const QString& resolvedUrl,
                                  const QByteArray& bytes, bool fromDisk,
                                  const QString& cachePath, bool externalTileset,
                                  const QString& gltfUpAxis)
{
    parseTasks_.insert(tileId);
    const QHash<QString, QString> requestHeaders = headers_;
    const QString token = token_;
    auto task = new FunctionRunnable([this, tileId, resolvedUrl, bytes, fromDisk, cachePath,
                                      externalTileset, gltfUpAxis, requestHeaders, token]() {
        QByteArray data = bytes;
        QString readError;
        if (data.isEmpty()) {
            if (fromDisk) {
                QFile f(cachePath);
                if (f.open(QIODevice::ReadOnly)) {
                    data = f.readAll();
                } else {
                    readError = QStringLiteral("failed to read disk cache");
                }
            } else {
                const QUrl u(resolvedUrl);
                if (u.isLocalFile()) {
                    QFile f(u.toLocalFile());
                    if (f.open(QIODevice::ReadOnly)) {
                        data = f.readAll();
                    } else {
                        readError = QStringLiteral("failed to read local tile content");
                    }
                } else {
                    readError = QStringLiteral("empty tile content");
                }
            }
        }

        QSharedPointer<Tile3DContent> content;
        QSharedPointer<Tileset> extTileset;
        QString err = readError;
        if (err.isEmpty()) {
            if (externalTileset) {
                extTileset = parseTilesetJson(data, QUrl(resolvedUrl), &err);
            } else {
                auto nam = std::make_shared<QNetworkAccessManager>();
                GltfLoadOptions opts;
                opts.gltfUpAxis = gltfUpAxis;
                opts.resolveResource = [nam, requestHeaders, token](const QUrl& url) -> QByteArray {
                    if (url.isLocalFile()) {
                        QFile f(url.toLocalFile());
                        if (f.open(QIODevice::ReadOnly)) return f.readAll();
                        return {};
                    }
                    if (isHttpUrl(url)) {
                        return fetchResourceBlocking(*nam, url, requestHeaders, token, nullptr);
                    }
                    return {};
                };
                opts.resolveResources = [nam, requestHeaders, token](const QVector<QUrl>& urls) {
                    return fetchResourcesConcurrent(*nam, urls, requestHeaders, token);
                };
                parseTileContent(data, QUrl(resolvedUrl), content, &err, opts);
            }
        }
        if (err.isEmpty() && !fromDisk && !cachePath.isEmpty() && !data.isEmpty()) {
            QDir().mkpath(QFileInfo(cachePath).absolutePath());
            QSaveFile f(cachePath);
            if (f.open(QIODevice::WriteOnly)) {
                f.write(data);
                f.commit();
            }
        }
        QMetaObject::invokeMethod(
            this,
            [this, tileId, content, err, fromDisk, cachePath, externalTileset, extTileset]() {
                submitParseResult(tileId, content, err, fromDisk, cachePath, externalTileset,
                                  extTileset, err);
            },
            Qt::QueuedConnection);
    });
    pool_.start(task);
}

void Tile3DSource::submitParseResult(const QString& tileId,
                                     const QSharedPointer<Tile3DContent>& content,
                                     const QString& error, bool fromDisk,
                                     const QString& cachePath, bool externalTileset,
                                     const QSharedPointer<Tileset>& extTileset,
                                     const QString& extError)
{
    parseTasks_.remove(tileId);
    if (!tileset_ || !tileset_->root) {
        drainPendingQueue();
        return;
    }
    auto node = tileset_->nodeIndex.value(tileId);
    if (!node) node = findTile3DNode(tileset_->root, tileId);
    if (externalTileset) {
        if (extTileset) {
            if (node) {
                attachExternalTileset(node, extTileset);
            }
            emit tileContentReady(tileId);
        } else {
            if (fromDisk && !cachePath.isEmpty()) {
                QFile::remove(cachePath);
                pending_.insert(tileId, PendingRequest{tileId, 1.0});
            } else {
                if (node) {
                    node->state = Tile3DNode::LoadState::Failed;
                    node->lastError = extError;
                }
                permanentlyFailed_.insert(tileId);
                emit tileContentFailed(tileId, extError);
            }
        }
        drainPendingQueue();
        return;
    }

    if (content) {
        contents_.insert(tileId, content);
        contentLastUsed_[tileId] = ++useClock_;
        const size_t bytes = estimateContentBytes(*content);
        contentBytes_[tileId] = bytes;
        totalContentBytes_ += bytes;
        if (node) {
            node->state = Tile3DNode::LoadState::Ready;
            node->lastError.clear();
        }
        retryStates_.remove(tileId);
        permanentlyFailed_.remove(tileId);
        trimMemoryCache();
        emit tileContentReady(tileId);
        drainPendingQueue();
        return;
    }

    if (fromDisk && !cachePath.isEmpty()) {
        // Corrupt cache: remove and fetch from network/local again.
        QFile::remove(cachePath);
        pending_.insert(tileId, PendingRequest{tileId, 1.0});
        if (node) {
            node->state = Tile3DNode::LoadState::Empty;
        }
        drainPendingQueue();
        return;
    }
    if (node) {
        node->state = Tile3DNode::LoadState::Failed;
        node->lastError = error;
    }
    permanentlyFailed_.insert(tileId);
    emit tileContentFailed(tileId, error);
    drainPendingQueue();
}

void Tile3DSource::noteNetworkFailure(const QString& tileId, const QString& error)
{
    if (!tileset_ || !tileset_->root) {
        return;
    }
    auto node = tileset_->nodeIndex.value(tileId);
    if (!node) node = findTile3DNode(tileset_->root, tileId);
    if (node) {
        node->state = Tile3DNode::LoadState::Failed;
        node->lastError = error;
    }
    RetryState& st = retryStates_[tileId];
    ++st.attempts;
    if (maxRetries_ >= 0 && st.attempts > maxRetries_) {
        permanentlyFailed_.insert(tileId);
        emit tileContentFailed(tileId, error);
        return;
    }
    const qint64 delay = std::min<qint64>(
        retryMaxMs_,
        static_cast<qint64>(retryInitialMs_) * (1LL << std::min(20, st.attempts - 1)));
    st.nextRetryMs = retryClock_.elapsed() + delay;
    emit tileContentFailed(tileId, error);
    scheduleRetryWake();
}

void Tile3DSource::scheduleRetryWake()
{
    if (!retryTimer_) {
        return;
    }
    qint64 earliest = LLONG_MAX;
    const qint64 now = retryClock_.elapsed();
    for (auto it = retryStates_.begin(); it != retryStates_.end(); ++it) {
        if (it->nextRetryMs > now) {
            earliest = std::min(earliest, it->nextRetryMs);
        }
    }
    if (earliest == LLONG_MAX) {
        return;
    }
    const int delay = static_cast<int>(std::max<qint64>(1, earliest - now));
    retryTimer_->start(std::min(delay, 60000));
}

void Tile3DSource::onRetryTimer()
{
    emit tileRetryRequested();
}

void Tile3DSource::attachExternalTileset(const QSharedPointer<Tile3DNode>& node,
                                         const QSharedPointer<Tileset>& ext)
{
    if (!node || !ext || !ext->root) {
        return;
    }
    auto extRoot = ext->root;
    node->externalTilesetLoaded = true;

    auto isJsonUri = [](const QString& url) {
        const int q = url.indexOf(QLatin1Char('?'));
        const QString clean = q >= 0 ? url.left(q) : url;
        return clean.endsWith(QStringLiteral(".json"), Qt::CaseInsensitive);
    };

    // Replace the external tileset reference with the external root's content.
    if (extRoot->content) {
        auto ref = QSharedPointer<TileContentRef>::create();
        ref->uri = extRoot->content->uri;
        ref->resolvedUrl = extRoot->content->resolvedUrl;
        ref->tileId = node->id;
        node->content = ref;
        node->contents.clear();
        node->contents.push_back(ref);
        if (isJsonUri(ref->resolvedUrl)) {
            node->contentIsExternalTileset = true;
            node->externalTilesetLoaded = false;
        } else {
            node->contentIsExternalTileset = false;
        }
    } else {
        node->content.reset();
        node->contents.clear();
        node->contentIsExternalTileset = false;
    }

    // Rebase external subtree under this node and assign unique ids.
    std::function<void(const QSharedPointer<Tile3DNode>&, const Mat4d&, const QString&)> rebase =
        [&](const QSharedPointer<Tile3DNode>& n, const Mat4d& rebaseWorld, const QString& prefix) {
            if (!n) return;
            n->worldEcef = rebaseWorld * n->worldEcef;
            n->id = prefix + QLatin1Char('.') + n->id;
            n->sceneBoundsValid = false;
            for (auto& ref : n->contents) {
                if (ref) ref->tileId = n->id;
            }
            for (auto& child : n->children) {
                rebase(child, rebaseWorld, n->id);
            }
        };
    const Mat4d refWorld = node->worldEcef;
    std::function<void(const QSharedPointer<Tile3DNode>&)> indexNode =
        [&](const QSharedPointer<Tile3DNode>& n) {
            if (!n) return;
            if (tileset_) tileset_->nodeIndex.insert(n->id, n);
            for (const auto& child : n->children) indexNode(child);
        };
    for (auto& child : extRoot->children) {
        rebase(child, refWorld, node->id);
        node->children.push_back(child);
        indexNode(child);
    }
    if (tileset_ && node->content) {
        tileset_->nodeIndex.insert(node->id, node);
    }
    node->sceneBoundsValid = false;
}

void Tile3DSource::trimMemoryCache()
{
    const size_t budget = static_cast<size_t>(std::max(16, memoryBudgetMB_)) * 1024ULL * 1024ULL;
    while (totalContentBytes_ > budget && contents_.size() > 1) {
        QString victim;
        qint64 oldest = LLONG_MAX;
        for (auto it = contentLastUsed_.begin(); it != contentLastUsed_.end(); ++it) {
            const QString& id = it.key();
            if (!contents_.contains(id)) continue;
            if (pending_.contains(id) || inflight_.contains(id) || parseTasks_.contains(id)) continue;
            if (pinnedTiles_.contains(id)) continue;
            if (it.value() < oldest) {
                oldest = it.value();
                victim = id;
            }
        }
        if (victim.isEmpty()) {
            break;
        }
        const size_t bytes = contentBytes_.take(victim);
        totalContentBytes_ = totalContentBytes_ >= bytes ? totalContentBytes_ - bytes : 0;
        contentLastUsed_.remove(victim);
        contents_.remove(victim);
    }
}

size_t Tile3DSource::estimateContentBytes(const Tile3DContent& content) const
{
    size_t bytes = sizeof(Tile3DContent);
    QSet<qint64> seenTextures;
    for (const auto& prim : content.primitives) {
        bytes += prim.vertices.size() * sizeof(Tile3DVertex);
        bytes += prim.indices.size() * sizeof(uint32_t);
        if (prim.material.hasTexture && !prim.material.baseColorTexture.isNull()) {
            const qint64 key = prim.material.baseColorTexture.cacheKey();
            if (!seenTextures.contains(key)) {
                seenTextures.insert(key);
                bytes += static_cast<size_t>(prim.material.baseColorTexture.width())
                    * static_cast<size_t>(prim.material.baseColorTexture.height()) * 4;
            }
        }
    }
    bytes += content.instanceTransforms.size() * sizeof(Mat4d);
    bytes += content.points.size() * sizeof(Tile3DPoint);
    return bytes;
}

QSharedPointer<const Tile3DContent> Tile3DSource::content(const QString& tileId) const
{
    const QSharedPointer<Tile3DContent> c = contents_.value(tileId);
    return c;
}

QString Tile3DSource::resolveNodeContentUrl(const QSharedPointer<Tile3DNode>& node,
                                            QString* outTileId) const
{
    if (outTileId) *outTileId = node ? node->id : QString();
    if (!node || !node->content) return {};
    return resolvedUrlString(node->content->resolvedUrl);
}

} // namespace source
} // namespace maplite
