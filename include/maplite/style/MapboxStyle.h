#pragma once

#include "maplite/feature/Feature.h"
#include "maplite/format/MvtFormat.h"

#include <QColor>
#include <QImage>
#include <QJsonObject>
#include <QJsonValue>
#include <QString>
#include <QVector>
#include <memory>

namespace maplite {
namespace style {

/** Styled label extracted from a vector tile by a Mapbox/MapLibre GL symbol layer. */
struct StyledLabel {
    double x = 0.0;
    double y = 0.0;
    double extent = 4096.0;
    QString text;
    double fontSize = 13.0;
    int fontWeight = 500;
    QColor textColor = QColor(26, 36, 52);
    QColor haloColor = QColor(255, 255, 255, 245);
    double haloWidth = 1.5;
    int layerOrder = 0;
    double sortKey = 0.0;
    bool hasCustomStyle = true;
};

/**
 * Lightweight Mapbox/MapLibre GL Style v8 parser and software tile renderer.
 * Immutable after construction so it can safely be shared with worker threads.
 */
class MapboxStyle {
public:
    struct Layer {
        QString id;
        QString type; // background, fill, line, symbol, circle
        QString source;
        QString sourceLayer;
        double minzoom = 0.0;
        double maxzoom = 24.0;
        bool visible = true;
        QJsonValue filter;
        QJsonObject paint;
        QJsonObject layout;
    };

    static std::shared_ptr<const MapboxStyle> fromJson(const QByteArray& json,
                                                       QString* error = nullptr);
    static std::shared_ptr<const MapboxStyle> fromFile(const QString& path,
                                                       QString* error = nullptr);

    static QColor parseColor(const QString& text);
    static QColor parseColor(const QJsonValue& value, const QColor& fallback = QColor());

    bool isValid() const { return !layers_.isEmpty(); }
    QString name() const { return name_; }
    const QVector<Layer>& layers() const { return layers_; }

    /**
     * Evaluate a GL expression or legacy stops object for the given zoom and feature.
     * Returned QVariant may hold bool, double, QString, QColor, or null.
     */
    static QVariant evaluateExpression(const QJsonValue& expr, double zoom,
                                       const Feature* feature);

    /** Evaluate a layer filter against a feature. */
    static bool matchesFilter(const QJsonValue& filter, double zoom, const Feature& feature);

    /**
     * Render an MVT tile according to this style's layer order, filters, and paint properties.
     * Safe to invoke from worker threads when `drawLabels == false` (no QFont usage).
     */
    QImage renderTile(const format::MvtTile& tile, int zoom, int tileSize,
                      double labelScale, bool drawLabels) const;

    /** Extract styled, filtered, priority-ordered point labels from an MVT tile. */
    QVector<StyledLabel> extractLabels(const format::MvtTile& tile, int zoom,
                                       const QString& preferredLang = QStringLiteral("zh"),
                                       int maxLabels = 160) const;

private:
    QString name_;
    QVector<Layer> layers_;
};

} // namespace style
} // namespace maplite
