#pragma once

#include <QByteArray>
#include <QColor>
#include <QImage>
#include <QString>
#include <QVector>

namespace maplite {
namespace format {

/**
 * Single glyph entry from a Mapbox/MapTiler/MapLibre SDF font PBF
 * (`/fonts/{fontstack}/{range}.pbf`).
 *
 * When width > 0 and height > 0, `bitmap` holds 8-bit signed distance field
 * samples of size `(width + 2 * buffer) * (height + 2 * buffer)` (default
 * buffer = 3 pixels on each side).
 */
struct Glyph {
    quint32 id = 0;
    QByteArray bitmap;
    quint32 width = 0;
    quint32 height = 0;
    qint32 left = 0;
    qint32 top = 0;
    quint32 advance = 0;

    bool hasBitmap(int buffer = 3) const
    {
        if (width == 0 || height == 0) {
            return false;
        }
        const qint64 expected = static_cast<qint64>(width + 2 * buffer)
            * static_cast<qint64>(height + 2 * buffer);
        return bitmap.size() >= expected;
    }
};

struct FontStack {
    QString name;
    QString range;
    QVector<Glyph> glyphs;
};

struct GlyphsPbf {
    QVector<FontStack> stacks;

    /** Find the first glyph matching the given Unicode code point, or nullptr. */
    const Glyph* findGlyph(quint32 codePoint) const;
};

/**
 * Native Mapbox/MapTiler/MapLibre SDF font glyphs PBF codec without protobuf codegen.
 * Supports optional gzip decompression/compression (magic 1f 8b) via zlib.
 */
class GlyphFormat {
public:
    GlyphsPbf readGlyphs(const QByteArray& data) const;
    QByteArray writeGlyphs(const GlyphsPbf& glyphs, bool gzipCompress = false) const;

    /**
     * Convert an SDF glyph bitmap into an anti-aliased RGBA image.
     * Outline threshold follows the Mapbox SDF convention (~0.75 = 192/255).
     */
    static QImage rasterizeSdfGlyph(const Glyph& glyph,
                                    const QColor& fillColor = QColor(40, 48, 60),
                                    const QColor& haloColor = Qt::transparent,
                                    double threshold = 0.75,
                                    double haloWidth = 0.15,
                                    int buffer = 3);
};

} // namespace format
} // namespace maplite
