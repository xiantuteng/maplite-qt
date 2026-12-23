#include "maplite/source/TileWMTSSource.h"

#include "maplite/core/Projection.h"

#include <QUrl>
#include <QUrlQuery>
#include <QXmlStreamReader>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace source {

TileWMTSSource::TileWMTSSource(QObject* parent)
    : QObject(parent)
{
}

void TileWMTSSource::setUrl(const QString& url)
{
    if (url_ == url) return;
    url_ = url;
    emit changed();
}

bool TileWMTSSource::loadCapabilitiesXml(const QByteArray& xml)
{
    caps_ = parseCapabilities(xml);
    emit changed();
    if (!caps_.getTileUrlTemplate.isEmpty() && url_.isEmpty()) {
        url_ = caps_.getTileUrlTemplate;
    }
    return !caps_.layers.isEmpty() || !caps_.tileMatrixSetList.isEmpty();
}

QString TileWMTSSource::getKvpTileUrl(const QString& layer, const QString& style,
                                      const QString& format, const QString& tileMatrixSet,
                                      const TileCoord& tile, const QVariantMap& dimensions) const
{
    const QString endpoint = url_.isEmpty() ? caps_.getTileUrlTemplate : url_;
    if (endpoint.isEmpty()) {
        return QString();
    }
    QString matrix = QString::number(tile.z);
    for (const WmtsTileMatrixSet& set : caps_.tileMatrixSetList) {
        if (set.identifier == tileMatrixSet
            || set.identifier.compare(tileMatrixSet, Qt::CaseInsensitive) == 0) {
            for (const WmtsTileMatrix& m : set.matrices) {
                if (m.zoom == tile.z && !m.identifier.isEmpty()) {
                    matrix = m.identifier;
                    break;
                }
            }
            break;
        }
    }
    QUrl url(endpoint);
    QUrlQuery q(url);
    auto set = [&](const QString& k, const QString& v) {
        const auto items = q.queryItems(QUrl::FullyDecoded);
        for (const auto& it : items) {
            if (it.first.compare(k, Qt::CaseInsensitive) == 0) {
                q.removeAllQueryItems(it.first);
            }
        }
        q.addQueryItem(k, v);
    };
    set(QStringLiteral("SERVICE"), QStringLiteral("WMTS"));
    set(QStringLiteral("REQUEST"), QStringLiteral("GetTile"));
    set(QStringLiteral("VERSION"), caps_.version.isEmpty() ? QStringLiteral("1.0.0") : caps_.version);
    set(QStringLiteral("LAYER"), layer);
    set(QStringLiteral("STYLE"), style.isEmpty() ? QStringLiteral("default") : style);
    set(QStringLiteral("FORMAT"), format.isEmpty() ? QStringLiteral("image/png") : format);
    set(QStringLiteral("TILEMATRIXSET"), tileMatrixSet);
    set(QStringLiteral("TILEMATRIX"), matrix);
    set(QStringLiteral("TILEROW"), QString::number(tile.y));
    set(QStringLiteral("TILECOL"), QString::number(tile.x));
    // Dimensions: default from layer definitions then overrides.
    for (const WmtsLayerInfo& li : caps_.layers) {
        if (li.identifier == layer) {
            for (auto it = li.dimensions.cbegin(); it != li.dimensions.cend(); ++it) {
                set(it.key(), it.value().toString());
            }
            break;
        }
    }
    for (auto it = dimensions.cbegin(); it != dimensions.cend(); ++it) {
        set(it.key(), it.value().toString());
    }
    url.setQuery(q);
    return url.toString(QUrl::FullyEncoded);
}

QString TileWMTSSource::getRestTileUrl(const QString& layer, const QString& style,
                                       const QString& format, const QString& tileMatrixSet,
                                       const QString& tileMatrix, int row, int col) const
{
    QString tmpl = caps_.resourceUrlTemplate;
    if (tmpl.isEmpty()) {
        return QString();
    }
    QString ext = format;
    const int slash = ext.lastIndexOf(QLatin1Char('/'));
    if (slash >= 0) ext = ext.mid(slash + 1);
    const int dot = ext.lastIndexOf(QLatin1Char('.'));
    if (dot >= 0) ext = ext.mid(dot + 1);
    tmpl.replace(QStringLiteral("{Layer}"), layer);
    tmpl.replace(QStringLiteral("{Style}"), style.isEmpty() ? QStringLiteral("default") : style);
    tmpl.replace(QStringLiteral("{Format}"), ext);
    tmpl.replace(QStringLiteral("{TileMatrixSet}"), tileMatrixSet);
    tmpl.replace(QStringLiteral("{TileMatrix}"), tileMatrix);
    tmpl.replace(QStringLiteral("{TileRow}"), QString::number(row));
    tmpl.replace(QStringLiteral("{TileCol}"), QString::number(col));
    return tmpl;
}

TileGrid TileWMTSSource::tileGridFor(const WmtsTileMatrixSet& set, double metersPerUnit,
                                     bool geographic)
{
    if (set.matrices.isEmpty()) {
        return TileGrid();
    }
    QVector<WmtsTileMatrix> sorted = set.matrices;
    std::sort(sorted.begin(), sorted.end(),
              [](const WmtsTileMatrix& a, const WmtsTileMatrix& b) {
                  return a.scaleDenominator > b.scaleDenominator;
              });
    // Standard OGC pixel size 0.28mm: resolution = scaleDenominator * 0.00028 (meters per pixel).
    QVector<double> res;
    for (const WmtsTileMatrix& m : sorted) {
        double r = m.scaleDenominator * 0.00028;
        if (geographic) {
            r = r / std::max(1.0, metersPerUnit);
        }
        res.append(r);
    }
    const WmtsTileMatrix& top = sorted.first();
    Extent e = set.extent;
    if (!e.isValid()) {
        const double w = top.matrixWidth * top.tileWidth * res.first();
        const double h = top.matrixHeight * top.tileHeight * res.first();
        e = Extent(top.topLeftX - w, top.topLeftY - h, top.topLeftX, top.topLeftY);
    }
    const int tileSize = static_cast<int>(std::lround(top.tileWidth));
    return TileGrid(e, Coordinate(top.topLeftX, top.topLeftY), res,
                    tileSize > 0 ? tileSize : 256);
}

TileCoord TileWMTSSource::coordinateToTile(const WmtsTileMatrixSet& set, int zoom,
                                           const Coordinate& coord)
{
    for (const WmtsTileMatrix& m : set.matrices) {
        if (m.zoom != zoom) continue;
        const double res = m.scaleDenominator * 0.00028;
        const double col = (coord.x - m.topLeftX) / (res * m.tileWidth);
        const double row = (m.topLeftY - coord.y) / (res * m.tileHeight);
        return TileCoord{zoom, static_cast<int>(std::floor(col)),
                         static_cast<int>(std::floor(row))};
    }
    return TileCoord{zoom, 0, 0};
}

WmtsCapabilities TileWMTSSource::parseCapabilities(const QByteArray& xml)
{
    WmtsCapabilities caps;
    QXmlStreamReader r(xml);
    WmtsLayerInfo* layer = nullptr;
    WmtsTileMatrixSet* tms = nullptr;
    WmtsTileMatrix* matrix = nullptr;
    while (!r.atEnd()) {
        r.readNext();
        if (r.isEndElement()) {
            const QString end = r.name().toString();
            if (end == QLatin1String("Layer")) layer = nullptr;
            else if (end == QLatin1String("TileMatrixSet") && tms
                     && tms->matrices.isEmpty() == false) {
                // keep pointer harmless; close only when parent closes
            } else if (end == QLatin1String("TileMatrix")) matrix = nullptr;
            continue;
        }
        if (!r.isStartElement()) continue;
        const QString tag = r.name().toString();
        if (tag == QLatin1String("Capabilities")) {
            caps.version = r.attributes().value(QStringLiteral("version")).toString();
        } else if (tag == QLatin1String("OperationsMetadata")
                   || tag == QLatin1String("Operation")) {
            // handled in GetTile branch below
        } else if (tag == QLatin1String("GetTile")) {
            // parse Restful/Get URLs by scanning nested elements generically
            while (r.readNextStartElement()) {
                if (r.name() == QLatin1String("ResourceURL")) {
                    const QString resTpl = r.attributes().value(QStringLiteral("template")).toString();
                    const QString resType = r.attributes().value(QStringLiteral("resourceType")).toString();
                    if (resType.compare(QStringLiteral("tile"), Qt::CaseInsensitive) == 0) {
                        caps.resourceUrlTemplate = resTpl;
                    }
                    r.skipCurrentElement();
                } else {
                    r.skipCurrentElement();
                }
            }
            if (caps.getTileUrlTemplate.isEmpty() && !caps.resourceUrlTemplate.isEmpty()) {
                caps.getTileUrlTemplate = caps.resourceUrlTemplate;
            }
        } else if (tag == QLatin1String("Layer")) {
            caps.layers.append(WmtsLayerInfo{});
            layer = &caps.layers.last();
            if (layer) layer->identifier = r.attributes().value(QStringLiteral("Identifier")).toString();
        } else if (layer && tag == QLatin1String("Identifier")) {
            layer->identifier = r.readElementText().trimmed();
        } else if (layer && tag == QLatin1String("Title")) {
            if (layer->title.isEmpty()) layer->title = r.readElementText().trimmed();
        } else if (layer && tag == QLatin1String("Format")) {
            layer->formats.append(r.readElementText().trimmed());
        } else if (layer && tag == QLatin1String("Style")) {
            const bool isDefault = r.attributes().value(QStringLiteral("isDefault")).toString()
                == QLatin1String("true");
            QString styleId;
            while (r.readNextStartElement()) {
                if (r.name() == QLatin1String("Identifier")) {
                    styleId = r.readElementText().trimmed();
                } else {
                    r.skipCurrentElement();
                }
            }
            if (!styleId.isEmpty()) {
                layer->styles.append(styleId);
                if (isDefault) layer->defaultStyle = styleId;
            }
        } else if (layer && tag == QLatin1String("TileMatrixSetLink")) {
            while (r.readNextStartElement()) {
                if (r.name() == QLatin1String("TileMatrixSet")) {
                    layer->tileMatrixSetLinks.append(r.readElementText().trimmed());
                } else {
                    r.skipCurrentElement();
                }
            }
        } else if (layer && tag == QLatin1String("Dimension")) {
            QString name = r.attributes().value(QStringLiteral("identifier")).toString();
            QString def;
            while (r.readNextStartElement()) {
                if (r.name() == QLatin1String("Identifier")) {
                    name = r.readElementText().trimmed();
                } else if (r.name() == QLatin1String("Default")) {
                    def = r.readElementText().trimmed();
                } else {
                    r.skipCurrentElement();
                }
            }
            if (!name.isEmpty()) layer->dimensions.insert(name, def);
        } else if (tag == QLatin1String("TileMatrixSet") && layer == nullptr) {
            // Could be top-level definition or Link child; inspect attributes/parent text heuristic.
            caps.tileMatrixSetList.append(WmtsTileMatrixSet{});
            tms = &caps.tileMatrixSetList.last();
            tms->identifier = r.attributes().value(QStringLiteral("Identifier")).toString();
        } else if (tms && tag == QLatin1String("Identifier")) {
            if (tms->identifier.isEmpty()) tms->identifier = r.readElementText().trimmed();
        } else if (tms && tag == QLatin1String("CRS")) {
            tms->crs = r.readElementText().trimmed();
        } else if (tag == QLatin1String("TileMatrix")) {
            // Attach to last top-level TileMatrixSet; if none create one.
            if (caps.tileMatrixSetList.isEmpty()) {
                caps.tileMatrixSetList.append(WmtsTileMatrixSet{});
                tms = &caps.tileMatrixSetList.last();
            } else if (!tms) {
                tms = &caps.tileMatrixSetList.last();
            }
            WmtsTileMatrix m;
            m.identifier = r.attributes().value(QStringLiteral("Identifier")).toString();
            tms->matrices.append(m);
            matrix = &tms->matrices.last();
        } else if (matrix) {
            if (tag == QLatin1String("Identifier")) {
                if (matrix->identifier.isEmpty()) matrix->identifier = r.readElementText().trimmed();
            } else if (tag == QLatin1String("ScaleDenominator")) {
                matrix->scaleDenominator = r.readElementText().toDouble();
            } else if (tag == QLatin1String("TopLeftCorner")) {
                const QStringList p = r.readElementText().trimmed().split(QLatin1Char(' '), Qt::SkipEmptyParts);
                if (p.size() >= 2) {
                    matrix->topLeftX = p.at(0).toDouble();
                    matrix->topLeftY = p.at(1).toDouble();
                }
            } else if (tag == QLatin1String("TileWidth")) {
                matrix->tileWidth = r.readElementText().toDouble();
            } else if (tag == QLatin1String("TileHeight")) {
                matrix->tileHeight = r.readElementText().toDouble();
            } else if (tag == QLatin1String("MatrixWidth")) {
                matrix->matrixWidth = r.readElementText().toInt();
            } else if (tag == QLatin1String("MatrixHeight")) {
                matrix->matrixHeight = r.readElementText().toInt();
            }
        }
        if (r.hasError()) break;
    }
    // Fill zoom indices from scale ordering and tile size defaults.
    for (WmtsTileMatrixSet& set : caps.tileMatrixSetList) {
        for (int z = 0; z < set.matrices.size(); ++z) {
            set.matrices[z].zoom = z;
        }
    }
    return caps;
}

} // namespace source
} // namespace maplite
