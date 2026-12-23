#pragma once

#include "maplite/core/Extent.h"
#include "maplite/source/Tiles3D/Tile3DTraversal.h"
#include "maplite/source/Tiles3D/TileContent.h"
#include "maplite/source/Tiles3D/Tileset.h"

#include <QElapsedTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QSet>
#include <QSharedPointer>
#include <QString>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>

class QNetworkReply;

namespace maplite {
namespace source {

class Tile3DSource : public QObject {
    Q_OBJECT
public:
    explicit Tile3DSource(QObject* parent = nullptr);
    ~Tile3DSource() override;

    void setUrl(const QString& url);
    QString url() const { return url_; }
    void setLocalPath(const QString& path);
    void setToken(const QString& token);
    QString token() const { return token_; }
    void setHeaders(const QHash<QString, QString>& headers);
    void setDiskCacheEnabled(bool enabled);
    bool diskCacheEnabled() const { return diskCacheEnabled_; }
    void setCacheDirectory(const QString& dir);
    QString cacheDirectory() const;
    void setMemoryBudgetMB(int mb);
    int memoryBudgetMB() const { return memoryBudgetMB_; }
    void setMaxConcurrentRequests(int n);
    void setParseThreadCount(int n);
    void setRetryBackoff(int initialMs, int maxMs);
    void setMaxRetries(int maxRetries);

    /** Start loading tileset.json asynchronously. */
    void load();
    void clear();

    /** Request a tile's content; priority larger = more urgent. */
    void requestTile(const QString& tileId, double priority = 0.0);
    void cancelTile(const QString& tileId);
    /** Mark a tile as recently used so the memory LRU keeps it. */
    void touchTile(const QString& tileId);
    /** Pin currently visible tiles so memory-budget trimming never evicts them. */
    void setPinnedTiles(const QSet<QString>& tileIds);
    QSet<QString> pinnedTiles() const { return pinnedTiles_; }

    QSharedPointer<const Tileset> tileset() const { return tileset_; }
    bool isLoaded() const { return tileset_ != nullptr; }
    bool isLoading() const { return loadingTileset_; }
    QString lastError() const { return lastError_; }
    QSharedPointer<const Tile3DContent> content(const QString& tileId) const;
    bool hasContent(const QString& tileId) const { return contents_.contains(tileId); }
    int loadedTileCount() const { return contents_.size(); }
    int pendingRequestCount() const { return pending_.size(); }
    int inflightRequestCount() const { return inflight_.size(); }
    size_t memoryCacheBytes() const { return totalContentBytes_; }

signals:
    void tilesetLoaded(int nodeCount);
    void tilesetLoadFailed(const QString& error);
    void tileContentReady(const QString& tileId);
    void tileContentFailed(const QString& tileId, const QString& error);
    void progressChanged(int loaded, int requested);
    void tileRetryRequested();

private slots:
    void onTilesetReplyFinished();
    void onRetryTimer();

private:
    void handleContentReply(QNetworkReply* reply, const QString& tileId);
    struct PendingRequest {
        QString tileId;
        double priority = 0.0;
    };
    struct RetryState {
        int attempts = 0;
        qint64 nextRetryMs = 0;
    };

    QString resolvedUrlString(const QString& raw) const;
    QNetworkRequest makeRequest(const QUrl& url) const;
    QByteArray readLocalFile(const QUrl& url) const;
    bool isLocalUrl(const QUrl& url) const;
    QString cacheRootDir() const;
    QString cacheFilePath(const QString& resolvedUrl) const;
    QString tilesetCachePath() const;
    void drainPendingQueue();
    void startContentFetch(const QString& tileId, const QSharedPointer<Tile3DNode>& node,
                           const QString& resolvedUrl);
    void startParseTask(const QString& tileId, const QString& resolvedUrl,
                        const QByteArray& bytes, bool fromDisk, const QString& cachePath,
                        bool externalTileset, const QString& gltfUpAxis = QStringLiteral("Y"));
    void submitParseResult(const QString& tileId, const QSharedPointer<Tile3DContent>& content,
                           const QString& error, bool fromDisk, const QString& cachePath,
                           bool externalTileset, const QSharedPointer<Tileset>& extTileset,
                           const QString& extError);
    void onTilesetBytes(const QByteArray& bytes, const QUrl& baseUrl, const QString& error);
    void attachExternalTileset(const QSharedPointer<Tile3DNode>& node,
                               const QSharedPointer<Tileset>& ext);
    void noteNetworkFailure(const QString& tileId, const QString& error);
    void scheduleRetryWake();
    void trimMemoryCache();
    size_t estimateContentBytes(const Tile3DContent& content) const;
    QString resolveNodeContentUrl(const QSharedPointer<Tile3DNode>& node, QString* outTileId) const;

    QString url_;
    QString token_;
    QHash<QString, QString> headers_;
    bool diskCacheEnabled_ = true;
    QString cacheDirectory_;
    int memoryBudgetMB_ = 256;
    int maxConcurrent_ = 12;
    int parseThreadCount_ = 4;
    int retryInitialMs_ = 500;
    int retryMaxMs_ = 30000;
    int maxRetries_ = -1; // unlimited
    bool loadingTileset_ = false;
    QString lastError_;

    QNetworkAccessManager* nam_ = nullptr;
    QNetworkReply* tilesetReply_ = nullptr;
    QThreadPool pool_;

    QSharedPointer<Tileset> tileset_;
    QHash<QString, QSharedPointer<Tile3DContent>> contents_;
    QHash<QString, qint64> contentLastUsed_;
    QHash<QString, size_t> contentBytes_;
    size_t totalContentBytes_ = 0;
    qint64 useClock_ = 0;

    QHash<QString, PendingRequest> pending_;
    QHash<QString, QNetworkReply*> inflight_;
    QSet<QString> parseTasks_;
    QHash<QString, RetryState> retryStates_;
    QSet<QString> permanentlyFailed_;
    QSet<QString> canceled_;
    QElapsedTimer retryClock_;
    QTimer* retryTimer_ = nullptr;
    QSet<QString> retryingThisTick_;
    QSet<QString> pinnedTiles_;
};

} // namespace source
} // namespace maplite
