#include "maplite/source/TileSource.h"

#include <algorithm>

namespace maplite {
namespace source {

TileSource::TileSource(QObject* parent)
    : QObject(parent)
{
}

void TileSource::setTileLoadFunction(TileLoadFunction function)
{
    loadFunction_ = std::move(function);
}

void TileSource::setRequestHeaders(const QList<QPair<QByteArray, QByteArray>>& headers)
{
    requestHeaders_ = headers;
}

void TileSource::setRequestTimeoutMs(int ms)
{
    requestTimeoutMs_ = std::clamp(ms, 1, 600000);
}

void TileSource::preloadTiles(const QVector<TileCoord>& coords, double priority)
{
    for (const TileCoord& coord : coords) {
        requestTile(coord, priority);
    }
}

void TileSource::cancelPendingLoads()
{
    notifyLoadsCleared();
}

void TileSource::notifyLoadQueued(const QString& key, const TileCoord& coord)
{
    if (key.isEmpty() || activeKeys_.contains(key)) {
        return;
    }
    const bool wasIdle = activeKeys_.isEmpty();
    if (wasIdle) {
        total_ = 0;
        completed_ = 0;
        emit loadStarted();
    }
    activeKeys_.insert(key);
    activeCoords_.insert(key, coord);
    ++total_;
    emit tileLoadStarted(coord);
    emit loadProgress(completed_, total_);
}

void TileSource::notifyLoadCompleted(const QString& key, const TileCoord& coord)
{
    if (!activeKeys_.remove(key)) {
        return;
    }
    activeCoords_.remove(key);
    ++completed_;
    emit tileLoadEnded(coord);
    emit loadProgress(completed_, total_);
    if (activeKeys_.isEmpty()) {
        lastTotal_ = total_;
        lastCompleted_ = completed_;
        emit loadEnded();
    }
}

void TileSource::notifyLoadDropped(const QString& key)
{
    if (!activeKeys_.remove(key)) {
        return;
    }
    activeCoords_.remove(key);
    total_ = std::max(completed_, total_ - 1);
    emit loadProgress(completed_, total_);
    if (activeKeys_.isEmpty()) {
        lastTotal_ = total_;
        lastCompleted_ = completed_;
        emit loadEnded();
    }
}

void TileSource::notifyLoadsCleared()
{
    if (activeKeys_.isEmpty()) {
        return;
    }
    activeKeys_.clear();
    activeCoords_.clear();
    total_ = 0;
    completed_ = 0;
    lastTotal_ = 0;
    lastCompleted_ = 0;
    emit loadEnded();
}

} // namespace source
} // namespace maplite
