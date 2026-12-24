#include "maplite/source/XYZTileSource.h"
#include "maplite/core/TileGrid.h"
#include "maplite/format/MvtFormat.h"
#include "maplite/geom/Geometry.h"
#include "maplite/source/TileCoord.h"

#include <QBuffer>
#include <QCryptographicHash>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFont>
#include <QFontMetricsF>
#include <QMetaObject>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPainter>
#include <QPainterPath>
#include <QPointer>
#include <QPolygonF>
#include <QSaveFile>
#include <QStandardPaths>
#include <QThreadPool>
#include <QTimer>
#include <QUrl>
#include <QVariant>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace source {
namespace {

/** 从要素属性中提取地名注记，兼容不同数据源的字段命名。 */
QString featureLabel(const std::shared_ptr<Feature>& feat)
{
    static const char* const kKeys[] = {"NAME", "name", "name_en", "name:latin", "name:zh"};
    for (const char* key : kKeys) {
        const QString value = feat->property(QString::fromLatin1(key)).toString();
        if (!value.isEmpty()) {
            return value;
        }
    }
    return QString();
}

/** 提取 MVT 点要素的文字锚点，供屏幕空间标签层使用。 */
QVector<TileLabel> extractMvtLabels(const format::MvtTile& tile)
{
    constexpr int kMaxLabelsPerTile = 128;
    QVector<TileLabel> labels;
    labels.reserve(64);
    for (const format::MvtLayer& layer : tile.layers) {
        const double extent = static_cast<double>(std::max<quint32>(1, layer.extent));
        for (const auto& feat : layer.features) {
            if (!feat || !feat->geometry()) {
                continue;
            }
            if (feat->geometry()->type() != GeometryType::Point) {
                continue;
            }
            const auto* pt = static_cast<const geom::Point*>(feat->geometry().get());
            const QString text = featureLabel(feat);
            if (text.isEmpty()) {
                continue;
            }
            TileLabel label;
            label.x = pt->coordinate().x;
            label.y = pt->coordinate().y;
            label.extent = extent;
            label.text = text;
            labels.append(label);
            if (labels.size() >= kMaxLabelsPerTile) {
                return labels;
            }
        }
    }
    return labels;
}

QVector<TileLabel> convertStyledLabels(const QVector<style::StyledLabel>& styled)
{
    QVector<TileLabel> out;
    out.reserve(styled.size());
    for (const style::StyledLabel& s : styled) {
        TileLabel tl;
        tl.x = s.x;
        tl.y = s.y;
        tl.extent = s.extent;
        tl.text = s.text;
        tl.fontSize = s.fontSize;
        tl.fontWeight = s.fontWeight;
        tl.textColor = s.textColor;
        tl.haloColor = s.haloColor;
        tl.haloWidth = s.haloWidth;
        tl.layerOrder = s.layerOrder;
        tl.sortKey = s.sortKey;
        tl.hasCustomStyle = s.hasCustomStyle;
        out.append(std::move(tl));
    }
    return out;
}

/**
 * 将 MVT 瓦片光栅化为位图。
 * tileSize 为物理像素尺寸（如 512/1024），labelScale 为文字显示倍率。
 * drawLabels=false 时跳过文字，交由屏幕空间标签层绘制。
 */
QImage renderMvtTileToImage(const format::MvtTile& tile, int tileSize, double labelScale,
                            bool drawLabels, bool useBaseV4Style = false)
{
    tileSize = std::max(64, tileSize);
    const double pixelScale = static_cast<double>(tileSize) / 256.0;
    const double textScale = std::max(1.0, labelScale);

    QImage img(tileSize, tileSize, QImage::Format_RGBA8888);
    if (useBaseV4Style) {
        // MapTiler base-v4 background: hsl(60, 19%, 93%)
        img.fill(QColor(240, 240, 233));
    } else {
        // Soft Amap-like ocean background.
        img.fill(QColor(212, 234, 249));
    }

    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);

    // 同一瓦片内的文字避让矩形，避免注记互相重叠。
    QVector<QRectF> placedLabels;

    for (const format::MvtLayer& layer : tile.layers) {
        const double scale = static_cast<double>(tileSize) / std::max<quint32>(1, layer.extent);
        const QString lname = layer.name.toLower();
        const bool isWater = lname.contains(QStringLiteral("water"))
            || lname.contains(QStringLiteral("ocean"));
        const bool isBoundary = lname.contains(QStringLiteral("border"))
            || lname.contains(QStringLiteral("boundary"))
            || lname.contains(QStringLiteral("boundaries"));
        const bool isRoad = lname.contains(QStringLiteral("road"))
            || lname.contains(QStringLiteral("transport"))
            || lname.contains(QStringLiteral("street"))
            || lname.contains(QStringLiteral("bridge"))
            || lname.contains(QStringLiteral("ferry"))
            || lname.contains(QStringLiteral("ferries"));
        const bool isBuilding = lname.contains(QStringLiteral("building"));
        const bool isSand = lname.contains(QStringLiteral("sand"));
        const bool isVegetation = lname.contains(QStringLiteral("vegetation"));
        const bool isForest = lname.contains(QStringLiteral("forest"))
            || lname.contains(QStringLiteral("scrub"));
        const bool isGreen = lname.contains(QStringLiteral("park"))
            || isForest
            || isVegetation
            || lname.contains(QStringLiteral("wood"))
            || lname.contains(QStringLiteral("grass"))
            || lname.contains(QStringLiteral("green"));
        const bool isRailway = lname.contains(QStringLiteral("rail"));
        const bool isPathway = lname.contains(QStringLiteral("pathway"));
        const bool isBridgeOrPier = lname.contains(QStringLiteral("bridge"))
            || lname.contains(QStringLiteral("pier"));
        const bool isGeolines = lname.contains(QStringLiteral("geoline"));

        QColor fillColor = QColor(244, 240, 230);
        QColor strokeColor = QColor(156, 168, 182);
        double penWidth = 0.8;
        if (useBaseV4Style) {
            if (isWater) {
                fillColor = QColor(183, 217, 239);      // hsl(205, 64%, 83%)
                strokeColor = QColor(155, 198, 226);
                penWidth = 0.6;
            } else if (isVegetation) {
                fillColor = QColor(188, 229, 154);      // hsl(94, 58%, 75%)
                strokeColor = Qt::transparent;
                penWidth = 0.0;
            } else if (isForest) {
                fillColor = QColor(179, 206, 152);      // hsl(91, 35%, 70%)
                strokeColor = Qt::transparent;
                penWidth = 0.0;
            } else if (isGreen) {
                fillColor = QColor(192, 222, 192, 204); // hsla(109, 34%, 80%, 0.8)
                strokeColor = Qt::transparent;
                penWidth = 0.0;
            } else if (isSand) {
                fillColor = QColor(218, 202, 54, 51);   // hsla(54, 68%, 53%, 0.2)
                strokeColor = Qt::transparent;
                penWidth = 0.0;
            } else if (isBuilding) {
                fillColor = QColor(211, 203, 181);      // hsl(47, 27%, 77%)
                strokeColor = QColor(192, 184, 164);
                penWidth = 0.4;
            } else if (isBridgeOrPier) {
                fillColor = QColor(231, 227, 217);      // hsl(47, 22%, 88%)
                strokeColor = QColor(200, 196, 188);
                penWidth = 0.5;
            } else if (isRailway) {
                fillColor = Qt::transparent;
                strokeColor = QColor(177, 171, 163);    // hsl(34, 10%, 66%)
                penWidth = 0.8;
            } else if (isPathway) {
                fillColor = Qt::transparent;
                strokeColor = QColor(255, 255, 255);    // hsl(0, 0%, 100%)
                penWidth = 0.7;
            } else if (isBoundary) {
                fillColor = Qt::transparent;
                strokeColor = lname.contains(QStringLiteral("country"))
                    ? QColor(255, 255, 255)
                    : QColor(255, 255, 255, 166);
                penWidth = lname.contains(QStringLiteral("country")) ? 1.2 : 0.8;
            } else if (isRoad) {
                fillColor = Qt::transparent;
                strokeColor = QColor(198, 199, 200);    // hsl(199, 2%, 78%)
                penWidth = 1.1;
            } else {
                fillColor = Qt::transparent;
                strokeColor = QColor(180, 184, 178, 120);
                penWidth = 0.5;
            }
        } else if (isWater) {
            fillColor = QColor(186, 222, 246);
            strokeColor = QColor(150, 198, 232);
        } else if (isGreen) {
            fillColor = QColor(212, 232, 200);
            strokeColor = QColor(178, 206, 164);
            penWidth = 0.5;
        } else if (isBuilding) {
            fillColor = QColor(224, 218, 208);
            strokeColor = QColor(198, 190, 178);
            penWidth = 0.4;
        } else if (isBoundary) {
            fillColor = Qt::transparent;
            strokeColor = QColor(150, 140, 160, 190);
            penWidth = 1.0;
        } else if (isRoad) {
            fillColor = Qt::transparent;
            strokeColor = QColor(235, 190, 110, 210);
            penWidth = 1.2;
        } else if (isGeolines) {
            fillColor = Qt::transparent;
            strokeColor = QColor(160, 190, 215, 120);
            penWidth = 0.6;
        }
        // 线宽按物理像素比放大，保证高分屏下粗细一致。
        penWidth *= pixelScale;
        const QPen layerPen = (penWidth > 0.0 && strokeColor.alpha() > 0)
            ? QPen(strokeColor, penWidth)
            : QPen(Qt::NoPen);
        const QBrush layerBrush(fillColor);
        const QBrush pointBrush(QColor(80, 96, 118));
        const double pointRadius = 1.8 * pixelScale;

        for (const auto& feat : layer.features) {
            if (!feat || !feat->geometry()) {
                continue;
            }
            const GeometryType gtype = feat->geometry()->type();
            if (gtype == GeometryType::Polygon) {
                const auto* poly = static_cast<const geom::Polygon*>(feat->geometry().get());
                const auto& rings = poly->rings();
                if (rings.isEmpty()) {
                    continue;
                }
                p.setBrush(layerBrush);
                p.setPen(layerPen);
                if (rings.size() == 1) {
                    const auto& ring = rings.first();
                    if (ring.isEmpty()) {
                        continue;
                    }
                    QPolygonF qpoly;
                    qpoly.reserve(ring.size());
                    for (const Coordinate& c : ring) {
                        qpoly.append(QPointF(c.x * scale, c.y * scale));
                    }
                    p.drawPolygon(qpoly, Qt::OddEvenFill);
                } else {
                    QPainterPath path;
                    path.setFillRule(Qt::OddEvenFill);
                    for (const auto& ring : rings) {
                        QPolygonF qpoly;
                        qpoly.reserve(ring.size());
                        for (const Coordinate& c : ring) {
                            qpoly.append(QPointF(c.x * scale, c.y * scale));
                        }
                        if (!qpoly.isEmpty()) {
                            path.addPolygon(qpoly);
                        }
                    }
                    p.drawPath(path);
                }
            } else if (gtype == GeometryType::LineString) {
                const auto* ls = static_cast<const geom::LineString*>(feat->geometry().get());
                const auto& coords = ls->coordinates();
                if (coords.size() < 2) {
                    continue;
                }
                QPolygonF qline;
                qline.reserve(coords.size());
                for (const Coordinate& c : coords) {
                    qline.append(QPointF(c.x * scale, c.y * scale));
                }
                p.setBrush(Qt::NoBrush);
                p.setPen(layerPen);
                p.drawPolyline(qline);
            } else if (gtype == GeometryType::Point) {
                const auto* pt = static_cast<const geom::Point*>(feat->geometry().get());
                const QPointF pos(pt->coordinate().x * scale, pt->coordinate().y * scale);
                p.setBrush(pointBrush);
                p.setPen(Qt::NoPen);
                p.drawEllipse(pos, pointRadius, pointRadius);

                const QString label = drawLabels ? featureLabel(feat) : QString();
                if (!label.isEmpty()) {
                    QFont f = p.font();
                    // 使用 setPixelSize 避免不同系统 pt/dpi 换算出差异。
                    const int fontPixels = std::max(
                        7, static_cast<int>(std::lround(11.0 * pixelScale * textScale)));
                    f.setPixelSize(fontPixels);
                    p.setFont(f);
                    const QFontMetricsF fm(f);
                    const QRectF textBounds = fm.boundingRect(label);
                    const double offsetX = 3.0 * pixelScale;
                    QRectF box(pos.x() + offsetX,
                               pos.y() - textBounds.height() * 0.5,
                               textBounds.width(), textBounds.height());
                    const double pad = 1.5 * pixelScale;
                    QRectF padded = box.adjusted(-pad, -pad, pad, pad);
                    bool overlaps = false;
                    for (const QRectF& existing : placedLabels) {
                        if (existing.intersects(padded)) {
                            overlaps = true;
                            break;
                        }
                    }
                    if (!overlaps) {
                        placedLabels.append(padded);
                        // 先用路径画白色光晕，再用 drawText 保留字体 hinting 绘制清晰深色文字。
                        const QPointF baseline(box.left(), box.top() + fm.ascent());
                        QPainterPath textPath;
                        textPath.addText(baseline, f, label);
                        QPen haloPen(QColor(255, 255, 255, 240),
                                     std::max(1.5, 2.0 * pixelScale * textScale),
                                     Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin);
                        p.setPen(haloPen);
                        p.setBrush(Qt::NoBrush);
                        p.drawPath(textPath);
                        p.setPen(QColor(26, 36, 52));
                        p.setBrush(Qt::NoBrush);
                        p.drawText(baseline, label);
                    }
                }
            }
        }
    }
    p.end();
    return img;
}

} // namespace

XYZTileSource::XYZTileSource(QObject* parent)
    : TileSource(parent)
    , memoryCache_(256)
    , nam_(new QNetworkAccessManager(this))
{
    retryClock_.start();
    retryTimer_ = new QTimer(this);
    retryTimer_->setSingleShot(true);
    connect(retryTimer_, &QTimer::timeout, this, [this]() {
        emit tileRetryRequested();
    });
    fallbackTimer_ = new QTimer(this);
    fallbackTimer_->setSingleShot(true);
    fallbackTimer_->setTimerType(Qt::PreciseTimer);
    connect(fallbackTimer_, &QTimer::timeout, this, &XYZTileSource::processFallbackTiles);
    setPreset(BaseMapPreset::OpenStreetMap);
}

QString XYZTileSource::presetUrl(BaseMapPreset preset)
{
    switch (preset) {
    case BaseMapPreset::EsriWorldImagery:
        return QStringLiteral(
            "https://server.arcgisonline.com/ArcGIS/rest/services/World_Imagery/MapServer/tile/{z}/{y}/{x}");
    case BaseMapPreset::ArcGISWorldStreet:
        return QStringLiteral(
            "https://server.arcgisonline.com/ArcGIS/rest/services/World_Street_Map/MapServer/tile/{z}/{y}/{x}");
    case BaseMapPreset::MapLibreVector:
        return QStringLiteral("https://demotiles.maplibre.org/tiles/{z}/{x}/{y}.pbf");
    case BaseMapPreset::OsmVector:
        return QStringLiteral("https://vector.openstreetmap.org/shortbread_v1/{z}/{x}/{y}.mvt");
    case BaseMapPreset::MapTilerVector:
        return QStringLiteral("https://api.maptiler.com/tiles/v3/{z}/{x}/{y}.pbf?key={key}");
    case BaseMapPreset::MapTilerV4Vector:
        return QStringLiteral("https://api.maptiler.com/tiles/v4/{z}/{x}/{y}?key={key}");
    case BaseMapPreset::CartoVoyager:
        return QStringLiteral("https://a.basemaps.cartocdn.com/rastertiles/voyager/{z}/{x}/{y}.png");
    case BaseMapPreset::OfflineGrid:
        return QString();
    case BaseMapPreset::OpenStreetMap:
    default:
        return QStringLiteral("https://tile.openstreetmap.org/{z}/{x}/{y}.png");
    }
}

void XYZTileSource::setUrlTemplate(const QString& urlTemplate)
{
    cancelStyleFetch();
    urlTemplate_ = urlTemplate;
    preset_ = BaseMapPreset::OpenStreetMap;
    styleUrlTemplate_.clear();
    loadedStyleUrl_.clear();
    style_.reset();
    setOfflineMode(urlTemplate_.isEmpty());
    resetCacheForSourceChange();
    emit sourceChanged();
}

void XYZTileSource::setApiKey(const QString& apiKey)
{
    if (apiKey_ == apiKey) {
        return;
    }
    cancelStyleFetch();
    apiKey_ = apiKey;
    loadedStyleUrl_.clear();
    style_.reset();
    resetCacheForSourceChange();
    fetchStyleIfNeeded();
    emit sourceChanged();
}

void XYZTileSource::setStyle(const std::shared_ptr<const style::MapboxStyle>& style)
{
    // 手动设置样式时取消在途远程样式请求并清除旧模板，防止离线恢复后覆盖手动样式。
    cancelStyleFetch();
    styleUrlTemplate_.clear();
    style_ = style;
    loadedStyleUrl_.clear();
    if (isVectorTileSource()) {
        resetCacheForSourceChange();
    }
    emit renderOptionsChanged();
}

bool XYZTileSource::setStyleJson(const QByteArray& json, QString* error)
{
    auto parsed = style::MapboxStyle::fromJson(json, error);
    if (!parsed) {
        return false;
    }
    setStyle(parsed);
    return true;
}

void XYZTileSource::setStyleUrl(const QString& styleUrlTemplate)
{
    if (styleUrlTemplate_ == styleUrlTemplate && !styleUrlTemplate_.isEmpty()) {
        return;
    }
    cancelStyleFetch();
    styleUrlTemplate_ = styleUrlTemplate;
    loadedStyleUrl_.clear();
    style_.reset();
    if (isVectorTileSource()) {
        resetCacheForSourceChange();
    }
    if (styleUrlTemplate_.isEmpty()) {
        emit renderOptionsChanged();
        return;
    }
    fetchStyleIfNeeded();
    emit renderOptionsChanged();
}

void XYZTileSource::cancelStyleFetch()
{
    ++styleGeneration_;
    if (styleReply_) {
        QNetworkReply* reply = styleReply_.data();
        styleReply_.clear();
        reply->abort();
    }
}

QString XYZTileSource::styleCachePath(const QString& resolvedUrl) const
{
    if (!diskCacheEnabled_ || resolvedUrl.isEmpty()) {
        return QString();
    }
    const QString dir = cacheDirectory();
    if (dir.isEmpty()) {
        return QString();
    }
    // 使用完整解析 URL 的哈希作为缓存键，避免不同样式/API Key 互相污染或明文落盘凭据。
    const QByteArray hash =
        QCryptographicHash::hash(resolvedUrl.toUtf8(), QCryptographicHash::Sha1).toHex().left(16);
    return QDir(dir).filePath(
        QStringLiteral("%1_%2.style.json").arg(sourceId(), QString::fromLatin1(hash)));
}

void XYZTileSource::fetchStyleIfNeeded()
{
    if (styleUrlTemplate_.isEmpty()) {
        return;
    }
    if (styleUrlTemplate_.contains(QStringLiteral("{key}")) && apiKey_.isEmpty()) {
        return;
    }
    QString resolved = styleUrlTemplate_;
    if (!apiKey_.isEmpty()) {
        resolved.replace(QStringLiteral("{key}"), apiKey_);
    }
    if (loadedStyleUrl_ == resolved && style_) {
        return;
    }
    const QString cachePath = styleCachePath(resolved);
    if (!cachePath.isEmpty() && !style_ && QFileInfo::exists(cachePath)) {
        if (auto cached = style::MapboxStyle::fromFile(cachePath)) {
            style_ = cached;
            // 仅从磁盘预热时保持 loadedStyleUrl_ 为空，恢复联网后仍可拉取最新远程样式。
            if (isVectorTileSource()) {
                resetCacheForSourceChange();
            }
            emit renderOptionsChanged();
        }
    }
    if (offlineMode_) {
        return;
    }
    cancelStyleFetch();
    const uint64_t reqGen = styleGeneration_;
    QNetworkRequest req{QUrl(resolved)};
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("MapLiteQt/0.1"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    req.setTransferTimeout(8000);
#endif
    QPointer<XYZTileSource> self(this);
    QNetworkReply* reply = nam_->get(req);
    styleReply_ = reply;
    connect(reply, &QNetworkReply::finished, this,
            [self, reply, resolved, cachePath, reqGen]() {
                reply->deleteLater();
                if (!self) {
                    return;
                }
                if (self->styleGeneration_ != reqGen) {
                    return;
                }
                self->styleReply_.clear();
                if (reply->error() != QNetworkReply::NoError) {
                    return;
                }
                const QByteArray data = reply->readAll();
                auto parsed = style::MapboxStyle::fromJson(data);
                if (!parsed) {
                    return;
                }
                if (!cachePath.isEmpty()) {
                    QDir().mkpath(QFileInfo(cachePath).absolutePath());
                    QSaveFile f(cachePath);
                    if (f.open(QIODevice::WriteOnly | QIODevice::Truncate)) {
                        f.write(data);
                        f.commit();
                    }
                }
                self->style_ = parsed;
                self->loadedStyleUrl_ = resolved;
                if (self->isVectorTileSource()) {
                    self->resetCacheForSourceChange();
                }
                emit self->renderOptionsChanged();
            });
}

void XYZTileSource::setPreset(BaseMapPreset preset)
{
    cancelStyleFetch();
    preset_ = preset;
    urlTemplate_ = presetUrl(preset);
    style_.reset();
    loadedStyleUrl_.clear();
    if (preset == BaseMapPreset::MapTilerV4Vector) {
        styleUrlTemplate_ = QStringLiteral("https://api.maptiler.com/maps/base-v4/style.json?key={key}");
    } else {
        styleUrlTemplate_.clear();
    }
    setOfflineMode(preset == BaseMapPreset::OfflineGrid);
    resetCacheForSourceChange();
    fetchStyleIfNeeded();
    emit sourceChanged();
}

void XYZTileSource::setTileGrid(const TileGrid& grid)
{
    customTileGrid_ = grid;
    resetCacheForSourceChange();
    emit sourceChanged();
}

void XYZTileSource::setPixelRatio(double ratio)
{
    ratio = std::clamp(ratio, 1.0, 4.0);
    if (qFuzzyCompare(ratio, pixelRatio_)) {
        return;
    }
    pixelRatio_ = ratio;
    // 像素比变化会改变 MVT/占位瓦片光栅化尺寸与 @2x 磁盘缓存路径，需丢弃内存与派发状态。
    resetCacheForSourceChange();
    emit renderOptionsChanged();
}

void XYZTileSource::setLabelScale(double scale)
{
    scale = std::clamp(scale, 1.0, 3.0);
    if (qFuzzyCompare(scale, labelScale_)) {
        return;
    }
    labelScale_ = scale;
    resetCacheForSourceChange();
    emit renderOptionsChanged();
}

void XYZTileSource::setHiDpiTilesEnabled(bool enabled)
{
    if (hiDpiTiles_ == enabled) {
        return;
    }
    hiDpiTiles_ = enabled;
    resetCacheForSourceChange();
    emit renderOptionsChanged();
}

bool XYZTileSource::usesHiDpiTiles() const
{
    if (!hiDpiTiles_ || pixelRatio_ < 1.5) {
        return false;
    }
    // 目前仅 CARTO 预设提供 @2x 视网膜瓦片。
    return preset_ == BaseMapPreset::CartoVoyager;
}

int XYZTileSource::tilePixelSize() const
{
    return std::clamp(static_cast<int>(std::lround(256.0 * pixelRatio_)), 256, 1024);
}

void XYZTileSource::setScreenSpaceLabelsEnabled(bool enabled)
{
    if (screenSpaceLabelsEnabled_ == enabled) {
        return;
    }
    screenSpaceLabelsEnabled_ = enabled;
    // 矢量瓦片需要重新光栅化以移除/恢复烘焙文字；栅格瓦片无需重载。
    if (isVectorTileSource()) {
        resetCacheForSourceChange();
    }
    emit renderOptionsChanged();
}

QVector<TileLabel> XYZTileSource::labelsForTile(const TileCoord& coord) const
{
    return tileLabels_.value(cacheKey(coord));
}

bool XYZTileSource::isVectorTileSource() const
{
    if (preset_ == BaseMapPreset::MapLibreVector
        || preset_ == BaseMapPreset::OsmVector
        || preset_ == BaseMapPreset::MapTilerVector
        || preset_ == BaseMapPreset::MapTilerV4Vector) {
        return true;
    }
    const int queryPos = urlTemplate_.indexOf(QLatin1Char('?'));
    const int fragPos = urlTemplate_.indexOf(QLatin1Char('#'));
    int endPos = urlTemplate_.size();
    if (queryPos >= 0 && queryPos < endPos) {
        endPos = queryPos;
    }
    if (fragPos >= 0 && fragPos < endPos) {
        endPos = fragPos;
    }
    const QString path = urlTemplate_.left(endPos);
    return path.endsWith(QStringLiteral(".pbf"), Qt::CaseInsensitive)
        || path.endsWith(QStringLiteral(".mvt"), Qt::CaseInsensitive)
        || path.contains(QStringLiteral("/tiles/v4/"), Qt::CaseInsensitive);
}

void XYZTileSource::setTileUrlBuilder(std::function<QString(const maplite::TileCoord&)> builder)
{
    urlBuilder_ = std::move(builder);
    resetCacheForSourceChange();
    emit sourceChanged();
}

QString XYZTileSource::urlForCoord(const TileCoord& coord) const
{
    if (urlBuilder_) {
        return urlBuilder_(coord);
    }
    QString url = urlTemplate_;
    if (usesHiDpiTiles()) {
        if (preset_ == BaseMapPreset::CartoVoyager) {
            url.replace(QStringLiteral(".png"), QStringLiteral("@2x.png"));
        } else if (url.contains(QStringLiteral("{r}"))) {
            url.replace(QStringLiteral("{r}"), QStringLiteral("2x"));
        }
    } else if (url.contains(QStringLiteral("{r}"))) {
        url.replace(QStringLiteral("{r}"), QStringLiteral("1x"));
    }
    if (!apiKey_.isEmpty() && url.contains(QStringLiteral("{key}"))) {
        url.replace(QStringLiteral("{key}"), apiKey_);
    }
    return expandTileUrl(url, coord);
}

void XYZTileSource::storeLabels(const TileCoord& coord, const format::MvtTile& tile)
{
    const QVector<TileLabel> labels = style_
        ? convertStyledLabels(style_->extractLabels(tile, coord.z))
        : extractMvtLabels(tile);
    const QString key = cacheKey(coord);
    if (labels.isEmpty()) {
        tileLabels_.remove(key);
        return;
    }
    // 简单上限，避免长时间浏览导致标签缓存无限增长。
    if (tileLabels_.size() > 1024 && !tileLabels_.contains(key)) {
        tileLabels_.clear();
    }
    tileLabels_.insert(key, labels);
}

void XYZTileSource::resetCacheForSourceChange()
{
    notifyLoadsCleared();
    ++generation_;
    memoryCache_.clear();
    tileLabels_.clear();
    inflight_.clear();
    decoding_.clear();
    pendingQueue_.clear();
    pendingKeys_.clear();
    pendingDiskQueue_.clear();
    pendingDiskKeys_.clear();
    diskTimerScheduled_ = false;
    fallbackQueue_.clear();
    fallbackQueued_.clear();
    if (fallbackTimer_) {
        fallbackTimer_->stop();
    }
    failedRequests_.clear();
    if (retryTimer_) {
        retryTimer_->stop();
    }
    closeCache();
}

void XYZTileSource::noteTileFailure(const QString& key)
{
    if (failedRequests_.size() >= 2048 && !failedRequests_.contains(key)) {
        // 清理已经过冷却期的旧记录，防止长时间浏览累积。
        const qint64 now = retryClock_.elapsed();
        for (auto it = failedRequests_.begin(); it != failedRequests_.end();) {
            if (it->nextRetryMs <= now) {
                it = failedRequests_.erase(it);
            } else {
                ++it;
            }
        }
        if (failedRequests_.size() >= 4096) {
            failedRequests_.clear();
        }
    }
    FailedRequest& state = failedRequests_[key];
    ++state.attempts;
    const int shift = std::min(state.attempts - 1, 20);
    const qint64 base = static_cast<qint64>(retryInitialDelayMs_) << shift;
    const qint64 delay = std::min<qint64>(retryMaxDelayMs_, std::max<qint64>(1, base));
    state.nextRetryMs = retryClock_.elapsed() + delay;
    scheduleRetryWake(delay);
}

void XYZTileSource::scheduleRetryWake(qint64 delayMs)
{
    if (!retryTimer_) {
        return;
    }
    delayMs = std::max<qint64>(1, delayMs);
    // 已有更早或相同的唤醒计划时不重置计时器。
    if (retryTimer_->isActive() && retryTimer_->remainingTime() <= delayMs) {
        return;
    }
    retryTimer_->start(static_cast<int>(std::min<qint64>(delayMs, 60000)));
}

void XYZTileSource::setOfflineMode(bool offline)
{
    if (offlineMode_ == offline) {
        return;
    }
    offlineMode_ = offline;
    if (!offlineMode_) {
        fetchStyleIfNeeded();
        // 恢复在线后让可见占位瓦片重新请求，避免停留在此前的失败状态。
        emit tileRetryRequested();
    }
    emit offlineModeChanged(offlineMode_);
}

void XYZTileSource::setRetryBackoff(int initialDelayMs, int maxDelayMs)
{
    retryInitialDelayMs_ = std::clamp(initialDelayMs, 1, 600000);
    retryMaxDelayMs_ = std::clamp(maxDelayMs, retryInitialDelayMs_, 600000);
}

void XYZTileSource::setMemoryCacheCapacity(int tiles)
{
    memoryCache_.setMaxCost(std::max(1, tiles));
}

void XYZTileSource::setDiskCacheEnabled(bool enabled)
{
    if (diskCacheEnabled_ == enabled) {
        return;
    }
    diskCacheEnabled_ = enabled;
    if (!diskCacheEnabled_) {
        closeCache();
        pendingDiskQueue_.clear();
        pendingDiskKeys_.clear();
    }
}

void XYZTileSource::setCacheDirectory(const QString& dir)
{
    if (cacheDirectory_ == dir) {
        return;
    }
    cacheDirectory_ = dir;
    closeCache();
    pendingDiskQueue_.clear();
    pendingDiskKeys_.clear();
}

QString XYZTileSource::cacheDirectory() const
{
    if (!cacheDirectory_.isEmpty()) {
        return cacheDirectory_;
    }
    return QStandardPaths::writableLocation(QStandardPaths::CacheLocation)
        + QStringLiteral("/maplite/tiles");
}

QString XYZTileSource::cacheFilePath() const
{
    if (preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()) {
        return QString();
    }
    return cacheDirectory() + QLatin1Char('/') + sourceId() + QStringLiteral(".mbtiles");
}

QString XYZTileSource::sourceId() const
{
    if (preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()) {
        return QStringLiteral("offline");
    }
    QString id;
    if (urlTemplate_ == presetUrl(BaseMapPreset::OpenStreetMap)) {
        id = QStringLiteral("osm");
    } else if (urlTemplate_ == presetUrl(BaseMapPreset::EsriWorldImagery)) {
        id = QStringLiteral("esri_imagery");
    } else if (urlTemplate_ == presetUrl(BaseMapPreset::ArcGISWorldStreet)) {
        id = QStringLiteral("arcgis_street");
    } else if (urlTemplate_ == presetUrl(BaseMapPreset::MapLibreVector)) {
        id = QStringLiteral("maplibre_vector");
    } else if (urlTemplate_ == presetUrl(BaseMapPreset::OsmVector)) {
        id = QStringLiteral("osm_shortbread_vector");
    } else if (urlTemplate_ == presetUrl(BaseMapPreset::MapTilerVector)) {
        id = QStringLiteral("maptiler_vector");
    } else if (urlTemplate_ == presetUrl(BaseMapPreset::MapTilerV4Vector)) {
        id = QStringLiteral("maptiler_v4_vector");
    } else if (urlTemplate_ == presetUrl(BaseMapPreset::CartoVoyager)) {
        id = QStringLiteral("carto_voyager");
    } else {
        const QByteArray hash =
            QCryptographicHash::hash(urlTemplate_.toUtf8(), QCryptographicHash::Sha1).toHex().left(12);
        id = QStringLiteral("custom_") + QString::fromLatin1(hash);
    }
    // 物理像素比 >= 1.5 时 @2x 与 1x 瓦片分开缓存，避免互相污染。
    if (usesHiDpiTiles()) {
        id += QStringLiteral("@2x");
    }
    return id;
}

QString XYZTileSource::cacheKey(const TileCoord& coord) const
{
    return QStringLiteral("%1/%2/%3").arg(coord.z).arg(coord.x).arg(coord.y);
}

QString XYZTileSource::diskPath(const TileCoord& coord) const
{
    Q_UNUSED(coord);
    return cacheFilePath();
}

void XYZTileSource::closeCache() const
{
    if (mbtilesCache_.isOpen()) {
        mbtilesCache_.close();
    }
    openCachePath_.clear();
}

bool XYZTileSource::ensureCacheOpen() const
{
    if (!diskCacheEnabled_) {
        closeCache();
        return false;
    }
    const QString target = cacheFilePath();
    if (target.isEmpty()) {
        closeCache();
        return false;
    }
    if (mbtilesCache_.isOpen() && openCachePath_ == target) {
        return true;
    }
    QVariantMap meta;
    meta.insert(QStringLiteral("name"), sourceId());
    meta.insert(QStringLiteral("format"), isVectorTileSource() ? QStringLiteral("pbf")
                                                               : QStringLiteral("png"));
    meta.insert(QStringLiteral("type"), QStringLiteral("baselayer"));
    meta.insert(QStringLiteral("description"), urlTemplate_);
    if (!mbtilesCache_.openForWrite(target, meta)) {
        openCachePath_.clear();
        return false;
    }
    openCachePath_ = target;
    return true;
}

bool XYZTileSource::hasDiskTile(const TileCoord& coord) const
{
    if (!ensureCacheOpen()) {
        return false;
    }
    return mbtilesCache_.hasTile(coord);
}

QImage XYZTileSource::loadFromDisk(const TileCoord& coord)
{
    if (!ensureCacheOpen()) {
        return QImage();
    }
    if (isVectorTileSource()) {
        // 矢量瓦片磁盘缓存保留原始 PBF，按当前像素比/标签模式重新光栅化。
        const QByteArray raw = mbtilesCache_.getRawTile(coord);
        if (!raw.isEmpty()) {
            format::MvtFormat codec;
            const format::MvtTile tile = codec.readTile(raw);
            if (!tile.layers.isEmpty()) {
                storeLabels(coord, tile);
                if (style_) {
                    return style_->renderTile(tile, coord.z, tilePixelSize(), labelScale_,
                                              !screenSpaceLabelsEnabled_);
                }
                return renderMvtTileToImage(tile, tilePixelSize(), labelScale_,
                                            !screenSpaceLabelsEnabled_,
                                            preset_ == BaseMapPreset::MapTilerV4Vector);
            }
        }
        // 兼容历史版本缓存的已渲染 PNG。
    }
    return mbtilesCache_.getRasterTile(coord);
}

void XYZTileSource::saveToDisk(const TileCoord& coord, const QByteArray& rawData) const
{
    if (rawData.isEmpty() || !ensureCacheOpen()) {
        return;
    }
    mbtilesCache_.putRawTile(coord, rawData);
}

void XYZTileSource::saveToDisk(const TileCoord& coord, const QImage& image) const
{
    if (image.isNull() || !ensureCacheOpen()) {
        return;
    }
    mbtilesCache_.putRasterTile(coord, image, "PNG");
}

QImage XYZTileSource::makeFallback(const TileCoord& coord) const
{
    return ProceduralTileGenerator::generate(coord, tilePixelSize(), labelScale_);
}

QImage XYZTileSource::getTile(const TileCoord& coord)
{
    const QString key = cacheKey(coord);
    if (QImage* cached = memoryCache_.object(key)) {
        return *cached;
    }

    QImage disk = loadFromDisk(coord);
    if (!disk.isNull()) {
        memoryCache_.insert(key, new QImage(disk));
        return disk;
    }

    if (offlineMode_ || preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()
        || (apiKey_.isEmpty() && urlTemplate_.contains(QStringLiteral("{key}")))) {
        QImage fallback = makeFallback(coord);
        memoryCache_.insert(key, new QImage(fallback));
        return fallback;
    }

    requestTile(coord);
    QImage fallback = makeFallback(coord);
    return fallback;
}

QImage XYZTileSource::getMemoryCachedTile(const TileCoord& coord) const
{
    const QString key = cacheKey(coord);
    if (QImage* cached = memoryCache_.object(key)) {
        return *cached;
    }
    return QImage();
}

double XYZTileSource::computePriority(const TileCoord& coord) const
{
    if (focusZ_ < 0) {
        return 0.0;
    }
    const double dx = (coord.x + 0.5) - focusTileX_;
    const double dy = (coord.y + 0.5) - focusTileY_;
    const double dist2 = dx * dx + dy * dy;
    if (coord.z == focusZ_) {
        return dist2;
    }
    const double zoomDiff = std::abs(coord.z - focusZ_);
    return 1e6 + zoomDiff * 1e5 + dist2;
}

void XYZTileSource::reprioritizePending()
{
    auto sortQueue = [this](QList<PendingRequest>& queue) {
        for (PendingRequest& req : queue) {
            req.priority = computePriority(req.coord);
        }
        std::sort(queue.begin(), queue.end(), [](const PendingRequest& a, const PendingRequest& b) {
            return a.priority < b.priority;
        });
    };
    sortQueue(pendingQueue_);
    sortQueue(pendingDiskQueue_);
}

void XYZTileSource::setFocusTile(int z, double centerTileX, double centerTileY)
{
    const bool changed = focusZ_ != z || std::abs(focusTileX_ - centerTileX) >= 1e-3
        || std::abs(focusTileY_ - centerTileY) >= 1e-3;
    focusZ_ = z;
    focusTileX_ = centerTileX;
    focusTileY_ = centerTileY;
    // 视野层级变化后剪枝待处理队列：其他层级的排队请求已过期，避免占用网络/磁盘与解码预算。
    if (focusZ_ >= 0) {
        for (int i = pendingQueue_.size() - 1; i >= 0; --i) {
            if (pendingQueue_.at(i).coord.z != focusZ_) {
                const PendingRequest dropped = pendingQueue_.takeAt(i);
                pendingKeys_.remove(dropped.key);
                notifyLoadDropped(dropped.key);
            }
        }
        for (int i = pendingDiskQueue_.size() - 1; i >= 0; --i) {
            if (pendingDiskQueue_.at(i).coord.z != focusZ_) {
                const PendingRequest dropped = pendingDiskQueue_.takeAt(i);
                pendingDiskKeys_.remove(dropped.key);
                notifyLoadDropped(dropped.key);
            }
        }
        for (int i = fallbackQueue_.size() - 1; i >= 0; --i) {
            if (fallbackQueue_.at(i).z != focusZ_) {
                const TileCoord dropped = fallbackQueue_.takeAt(i);
                fallbackQueued_.remove(cacheKey(dropped));
            }
        }
    }
    if (changed) {
        reprioritizePending();
    }
}

void XYZTileSource::scheduleDiskLoad()
{
    if (diskTimerScheduled_ || pendingDiskQueue_.isEmpty()) {
        return;
    }
    diskTimerScheduled_ = true;
    QTimer::singleShot(0, this, &XYZTileSource::processNextDiskTile);
}

void XYZTileSource::dispatchVectorDecode(const TileCoord& coord, const QString& key,
                                         const QByteArray& rawData, bool saveRawToDisk)
{
    const uint64_t gen = generation_;
    const int pixelSize = tilePixelSize();
    const double lscale = labelScale_;
    const bool useBaseV4 = (preset_ == BaseMapPreset::MapTilerV4Vector);
    const std::shared_ptr<const style::MapboxStyle> style = style_;
    decoding_.insert(key);
    QPointer<XYZTileSource> self(this);

    QThreadPool::globalInstance()->start([self, coord, key, rawData, saveRawToDisk,
                                          gen, pixelSize, lscale, useBaseV4, style]() {
        format::MvtFormat codec;
        const format::MvtTile tile = codec.readTile(rawData);
        const bool ok = !tile.layers.isEmpty();
        QVector<TileLabel> labels;
        QImage image;
        if (ok) {
            if (style) {
                labels = convertStyledLabels(style->extractLabels(tile, coord.z));
                image = style->renderTile(tile, coord.z, pixelSize, lscale, false);
            } else {
                labels = extractMvtLabels(tile);
                // 后台线程仅绘制几何（drawLabels=false），避免跨线程调用 QFont/CoreText。
                image = renderMvtTileToImage(tile, pixelSize, lscale, false, useBaseV4);
            }
        }
        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(
            self.data(),
            [self, coord, key, rawData, saveRawToDisk, gen, ok, labels, image]() {
                if (!self || self->generation_ != gen) {
                    return;
                }
                self->decoding_.remove(key);
                if (!ok) {
                    self->noteTileFailure(key);
                    emit self->tileFailed(coord, QStringLiteral("mvt decode failed"));
                    self->notifyLoadCompleted(key, coord);
                    self->drainPendingQueue();
                    return;
                }
                self->failedRequests_.remove(key);
                if (saveRawToDisk) {
                    self->saveToDisk(coord, rawData);
                }
                if (labels.isEmpty()) {
                    self->tileLabels_.remove(key);
                } else {
                    if (self->tileLabels_.size() > 1024 && !self->tileLabels_.contains(key)) {
                        self->tileLabels_.clear();
                    }
                    self->tileLabels_.insert(key, labels);
                }
                self->memoryCache_.insert(key, new QImage(image));
                emit self->tileReady(coord, image);
                self->notifyLoadCompleted(key, coord);
                self->drainPendingQueue();
            },
            Qt::QueuedConnection);
    });
}

void XYZTileSource::processNextDiskTile()
{
    diskTimerScheduled_ = false;
    while (!pendingDiskQueue_.isEmpty()) {
        const PendingRequest req = pendingDiskQueue_.takeFirst();
        pendingDiskKeys_.remove(req.key);
        if (memoryCache_.contains(req.key) || decoding_.contains(req.key)) {
            notifyLoadDropped(req.key);
            continue;
        }
        if (focusZ_ >= 0 && req.coord.z != focusZ_) {
            notifyLoadDropped(req.key);
            continue;
        }
        if (isVectorTileSource() && screenSpaceLabelsEnabled_ && ensureCacheOpen()) {
            const QByteArray raw = mbtilesCache_.getRawTile(req.coord);
            if (!raw.isEmpty()) {
                dispatchVectorDecode(req.coord, req.key, raw, false);
                if (!pendingDiskQueue_.isEmpty()) {
                    scheduleDiskLoad();
                }
                return;
            }
        }
        QImage disk = loadFromDisk(req.coord);
        if (!disk.isNull()) {
            failedRequests_.remove(req.key);
            memoryCache_.insert(req.key, new QImage(disk));
            emit tileReady(req.coord, disk);
            notifyLoadCompleted(req.key, req.coord);
            // Yield back to the event loop so each loaded tile paints individually.
            if (!pendingDiskQueue_.isEmpty()) {
                scheduleDiskLoad();
            }
            return;
        }
        // Disk file missing or unreadable; fall back to network request.
        if (!offlineMode_ && !urlTemplate_.isEmpty() && !inflight_.contains(req.key)
            && !pendingKeys_.contains(req.key)) {
            pendingQueue_.append(PendingRequest{req.coord, req.key, computePriority(req.coord)});
            pendingKeys_.insert(req.key);
            reprioritizePending();
            drainPendingQueue();
        } else {
            notifyLoadDropped(req.key);
        }
    }
}

void XYZTileSource::processFallbackTiles()
{
    constexpr int kMaxPerTick = 2;
    constexpr qint64 kBudgetNs = 2000000; // 2ms
    QElapsedTimer budget;
    budget.start();
    int processed = 0;
    while (!fallbackQueue_.isEmpty() && processed < kMaxPerTick
           && budget.nsecsElapsed() < kBudgetNs) {
        const TileCoord coord = fallbackQueue_.takeFirst();
        const QString key = cacheKey(coord);
        fallbackQueued_.remove(key);
        if (memoryCache_.contains(key)) {
            continue;
        }
        const QImage fallback = makeFallback(coord);
        memoryCache_.insert(key, new QImage(fallback));
        emit tileReady(coord, fallback);
        ++processed;
    }
    if (!fallbackQueue_.isEmpty() && fallbackTimer_) {
        fallbackTimer_->start(0);
    }
}

void XYZTileSource::requestTile(const TileCoord& coord, double priority)
{
    const QString key = cacheKey(coord);
    if (memoryCache_.contains(key)) {
        return;
    }
    if (offlineMode_ || preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()
        || (apiKey_.isEmpty() && urlTemplate_.contains(QStringLiteral("{key}")))) {
        if (preset_ == BaseMapPreset::OfflineGrid || urlTemplate_.isEmpty()
            || (apiKey_.isEmpty() && urlTemplate_.contains(QStringLiteral("{key}")))) {
            if (focusZ_ >= 0 && coord.z != focusZ_) {
                return;
            }
            if (inflight_.contains(key) || fallbackQueued_.contains(key)
                || decoding_.contains(key)) {
                return;
            }
            // 占位兜底瓦片改为事件循环内按预算逐张生成，避免在渲染帧内集中光栅化。
            fallbackQueued_.insert(key);
            fallbackQueue_.append(coord);
            if (fallbackTimer_ && !fallbackTimer_->isActive()) {
                fallbackTimer_->start(0);
            }
        }
        return;
    }
    if (inflight_.contains(key) || decoding_.contains(key)) {
        return;
    }
    auto failureIt = failedRequests_.constFind(key);
    if (failureIt != failedRequests_.constEnd()) {
        const qint64 now = retryClock_.elapsed();
        if (now < failureIt->nextRetryMs) {
            // 冷却中：安排一次唤醒，等退避结束后由调用方重新请求。
            scheduleRetryWake(failureIt->nextRetryMs - now);
            return;
        }
        // 冷却结束，保留 attempts 以便连续失败时继续指数退避。
    }
    const double effectivePriority = (focusZ_ >= 0) ? computePriority(coord) : priority;

    if (pendingDiskKeys_.contains(key)) {
        for (PendingRequest& req : pendingDiskQueue_) {
            if (req.key == key) {
                req.priority = effectivePriority;
                break;
            }
        }
        reprioritizePending();
        return;
    }
    if (pendingKeys_.contains(key)) {
        for (PendingRequest& req : pendingQueue_) {
            if (req.key == key) {
                req.priority = effectivePriority;
                break;
            }
        }
        reprioritizePending();
        return;
    }

    if (hasDiskTile(coord)) {
        constexpr int kMaxPendingDiskQueue = 160;
        pendingDiskQueue_.append(PendingRequest{coord, key, effectivePriority});
        pendingDiskKeys_.insert(key);
        notifyLoadQueued(key, coord);
        std::sort(pendingDiskQueue_.begin(), pendingDiskQueue_.end(),
                  [](const PendingRequest& a, const PendingRequest& b) {
                      return a.priority < b.priority;
                  });
        while (pendingDiskQueue_.size() > kMaxPendingDiskQueue) {
            const PendingRequest dropped = pendingDiskQueue_.takeLast();
            pendingDiskKeys_.remove(dropped.key);
            notifyLoadDropped(dropped.key);
        }
        scheduleDiskLoad();
        return;
    }

    pendingQueue_.append(PendingRequest{coord, key, effectivePriority});
    pendingKeys_.insert(key);
    notifyLoadQueued(key, coord);
    std::sort(pendingQueue_.begin(), pendingQueue_.end(),
              [](const PendingRequest& a, const PendingRequest& b) {
                  return a.priority < b.priority;
              });
    drainPendingQueue();
}

void XYZTileSource::preloadExtent(const Extent& extent, int minZoom, int maxZoom, double priority)
{
    if (!extent.isValid() || maxZoom < minZoom || minZoom < 0) {
        return;
    }
    const TileGrid grid = TileGrid::createForProjection(projectionCode_, std::max(0, maxZoom), 256);
    const int lo = std::clamp(minZoom, 0, grid.maxZoom());
    const int hi = std::clamp(maxZoom, lo, grid.maxZoom());
    for (int z = lo; z <= hi; ++z) {
        int minX = 0, maxX = -1, minY = 0, maxY = -1;
        grid.tileRangeForExtent(extent, z, minX, maxX, minY, maxY);
        for (int y = minY; y <= maxY; ++y) {
            for (int x = minX; x <= maxX; ++x) {
                requestTile(TileCoord{z, x, y}, priority);
            }
        }
    }
}

void XYZTileSource::cancelPendingLoads()
{
    // 使在途网络响应与后台解码结果失效；已缓存数据保留。
    ++generation_;
    pendingQueue_.clear();
    pendingKeys_.clear();
    pendingDiskQueue_.clear();
    pendingDiskKeys_.clear();
    inflight_.clear();
    decoding_.clear();
    diskTimerScheduled_ = false;
    fallbackQueue_.clear();
    fallbackQueued_.clear();
    if (fallbackTimer_) {
        fallbackTimer_->stop();
    }
    notifyLoadsCleared();
}

void XYZTileSource::drainPendingQueue()
{
    constexpr int kMaxPendingQueue = 160;
    if (pendingQueue_.size() > kMaxPendingQueue) {
        while (pendingQueue_.size() > kMaxPendingQueue) {
            const PendingRequest dropped = pendingQueue_.takeLast();
            pendingKeys_.remove(dropped.key);
            notifyLoadDropped(dropped.key);
        }
    }
    while (inflight_.size() < maxConcurrent_ && !pendingQueue_.isEmpty()) {
        if (offlineMode_ || urlTemplate_.isEmpty()) {
            for (const PendingRequest& dropped : pendingQueue_) {
                notifyLoadDropped(dropped.key);
            }
            pendingQueue_.clear();
            pendingKeys_.clear();
            return;
        }
        const PendingRequest next = pendingQueue_.takeFirst();
        pendingKeys_.remove(next.key);
        if (memoryCache_.contains(next.key) || inflight_.contains(next.key)) {
            notifyLoadDropped(next.key);
            continue;
        }
        fetchNetwork(next.coord);
    }
}

void XYZTileSource::fetchNetwork(const TileCoord& coord)
{
    const QString key = cacheKey(coord);
    const QString url = urlForCoord(coord);
    inflight_.insert(key, coord);

    if (hasCustomTileLoadFunction()) {
        QPointer<XYZTileSource> self(this);
        const uint64_t gen = generation_;
        auto once = std::make_shared<bool>(false);
        TileLoadFunction loader = tileLoadFunction();
        loader(coord, url,
               [self, coord, key, gen, once](const QByteArray& data, const QString& error) {
                   if (*once) {
                       return;
                   }
                   *once = true;
                   if (!self) {
                       return;
                   }
                   QMetaObject::invokeMethod(
                       self.data(),
                       [self, coord, key, gen, data, error]() {
                           if (!self || self->generation_ != gen) {
                               return;
                           }
                           if (!self->inflight_.contains(key)) {
                               return;
                           }
                           self->inflight_.take(key);
                           self->completeTileLoad(coord, key, data, error);
                       },
                       Qt::QueuedConnection);
               });
        return;
    }

    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("MapLiteQt/0.1"));
    for (const auto& header : requestHeaders()) {
        req.setRawHeader(header.first, header.second);
    }
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                     QNetworkRequest::NoLessSafeRedirectPolicy);
#if QT_VERSION >= QT_VERSION_CHECK(5, 15, 0)
    req.setTransferTimeout(requestTimeoutMs());
#endif
    QNetworkReply* reply = nam_->get(req);
    reply->setProperty("tileKey", key);
    reply->setProperty("tileGen", QVariant::fromValue<qulonglong>(generation_));
    connect(reply, &QNetworkReply::finished, this, &XYZTileSource::onNetworkFinished);
}

void XYZTileSource::onNetworkFinished()
{
    auto* reply = qobject_cast<QNetworkReply*>(sender());
    if (!reply) {
        return;
    }
    reply->deleteLater();

    const qulonglong replyGen = reply->property("tileGen").toULongLong();
    if (replyGen != generation_) {
        return;
    }

    const QString key = reply->property("tileKey").toString();
    if (!inflight_.contains(key)) {
        return;
    }
    const TileCoord coord = inflight_.take(key);
    const QString networkError =
        reply->error() == QNetworkReply::NoError ? QString() : reply->errorString();
    completeTileLoad(coord, key, networkError.isEmpty() ? reply->readAll() : QByteArray(),
                     networkError);
}

void XYZTileSource::dispatchRasterDecode(const TileCoord& coord, const QString& key,
                                         const QByteArray& rawData)
{
    const uint64_t gen = generation_;
    decoding_.insert(key);
    QPointer<XYZTileSource> self(this);
    QThreadPool::globalInstance()->start([self, coord, key, rawData, gen]() {
        QImage image;
        const bool ok = !rawData.isEmpty() && image.loadFromData(rawData);
        if (!self) {
            return;
        }
        QMetaObject::invokeMethod(
            self.data(),
            [self, coord, key, rawData, gen, image, ok]() {
                if (!self || self->generation_ != gen) {
                    return;
                }
                self->decoding_.remove(key);
                if (!ok) {
                    self->noteTileFailure(key);
                    emit self->tileFailed(coord, QStringLiteral("decode failed"));
                    self->notifyLoadCompleted(key, coord);
                    self->drainPendingQueue();
                    return;
                }
                self->saveToDisk(coord, rawData);
                self->failedRequests_.remove(key);
                self->memoryCache_.insert(key, new QImage(image));
                emit self->tileReady(coord, image);
                self->notifyLoadCompleted(key, coord);
                self->drainPendingQueue();
            },
            Qt::QueuedConnection);
    });
}

void XYZTileSource::completeTileLoad(const TileCoord& coord, const QString& key,
                                     const QByteArray& rawData, const QString& networkError)
{
    if (!networkError.isEmpty()) {
        // 临时性失败（超时 / 限流 / 网络抖动）按退避重试，而不是永久拉黑该瓦片。
        noteTileFailure(key);
        emit tileFailed(coord, networkError);
        notifyLoadCompleted(key, coord);
        drainPendingQueue();
        return;
    }
    if (focusZ_ >= 0 && coord.z != focusZ_) {
        // 已切换到其它渲染层级：旧层级回包只落盘缓存，不再消耗解码与上传资源。
        saveToDisk(coord, rawData);
        notifyLoadCompleted(key, coord);
        drainPendingQueue();
        return;
    }

    const bool isVectorTile = isVectorTileSource();

    QImage image;
    if (isVectorTile) {
        if (screenSpaceLabelsEnabled_) {
            dispatchVectorDecode(coord, key, rawData, true);
            drainPendingQueue();
            return;
        }
        format::MvtFormat codec;
        const format::MvtTile tile = codec.readTile(rawData);
        if (tile.layers.isEmpty()) {
            noteTileFailure(key);
            emit tileFailed(coord, QStringLiteral("mvt decode failed"));
            notifyLoadCompleted(key, coord);
            drainPendingQueue();
            return;
        }
        storeLabels(coord, tile);
        image = style_
            ? style_->renderTile(tile, coord.z, tilePixelSize(), labelScale_, true)
            : renderMvtTileToImage(tile, tilePixelSize(), labelScale_, true,
                                   preset_ == BaseMapPreset::MapTilerV4Vector);
        // 磁盘缓存保存原始 PBF，切换 DPR 时可重新光栅化。
        saveToDisk(coord, rawData);
    } else {
        // 栅格瓦片解码（PNG/JPEG 等）放到线程池，避免 UI 线程集中解码卡顿。
        dispatchRasterDecode(coord, key, rawData);
        drainPendingQueue();
        return;
    }

    failedRequests_.remove(key);
    memoryCache_.insert(key, new QImage(image));
    emit tileReady(coord, image);
    notifyLoadCompleted(key, coord);
    drainPendingQueue();
}

} // namespace source
} // namespace maplite
