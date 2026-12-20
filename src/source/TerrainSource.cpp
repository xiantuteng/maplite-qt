#include "maplite/source/TerrainSource.h"

#include <QFile>
#include <QStringList>
#include <QtMath>
#include <algorithm>
#include <cmath>
#include <limits>

#if defined(MLQT_HAVE_GDAL) && MLQT_HAVE_GDAL
#  include <gdal_priv.h>
#  include <ogr_spatialref.h>
#endif

namespace maplite {
namespace source {
namespace {

float bilinear(float v00, float v10, float v01, float v11, float tx, float ty)
{
    const float a = v00 * (1.f - tx) + v10 * tx;
    const float b = v01 * (1.f - tx) + v11 * tx;
    return a * (1.f - ty) + b * ty;
}

} // namespace

bool AsciiGridTerrainSource::load(const QString& filePath)
{
    QFile f(filePath);
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) {
        return false;
    }
    return loadFromString(QString::fromUtf8(f.readAll()));
}

bool AsciiGridTerrainSource::loadFromString(const QString& ascii)
{
    return parse(ascii);
}

bool AsciiGridTerrainSource::parse(const QString& text)
{
    valid_ = false;
    data_.clear();
    QStringList lines = text.split(QLatin1Char('\n'),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                                   Qt::SkipEmptyParts
#else
                                   QString::SkipEmptyParts
#endif
    );
    for (QString& line : lines) {
        line = line.trimmed();
        if (line.endsWith(QLatin1Char('\r'))) {
            line.chop(1);
        }
    }

    auto splitWs = [](const QString& line) {
        return line.split(QLatin1Char(' '),
#if QT_VERSION >= QT_VERSION_CHECK(5, 14, 0)
                          Qt::SkipEmptyParts
#else
                          QString::SkipEmptyParts
#endif
        );
    };

    auto takeHeader = [&](const QString& key, QString& value) -> bool {
        for (int i = 0; i < lines.size(); ++i) {
            const QString line = lines[i].trimmed();
            if (line.startsWith(key, Qt::CaseInsensitive)) {
                // Allow tabs by normalizing.
                const QString normalized = QString(line).replace(QLatin1Char('\t'), QLatin1Char(' '));
                const QStringList parts = splitWs(normalized);
                if (parts.size() >= 2) {
                    value = parts[1];
                    lines.removeAt(i);
                    return true;
                }
            }
        }
        return false;
    };

    QString v;
    if (!takeHeader(QStringLiteral("NCOLS"), v)) {
        return false;
    }
    ncols_ = v.toInt();
    if (!takeHeader(QStringLiteral("NROWS"), v)) {
        return false;
    }
    nrows_ = v.toInt();

    corner_ = true;
    if (takeHeader(QStringLiteral("XLLCORNER"), v)) {
        xll_ = v.toDouble();
    } else if (takeHeader(QStringLiteral("XLLCENTER"), v)) {
        xll_ = v.toDouble();
        corner_ = false;
    } else {
        return false;
    }
    if (takeHeader(QStringLiteral("YLLCORNER"), v)) {
        yll_ = v.toDouble();
        corner_ = true;
    } else if (takeHeader(QStringLiteral("YLLCENTER"), v)) {
        yll_ = v.toDouble();
        corner_ = false;
    } else {
        return false;
    }
    if (!takeHeader(QStringLiteral("CELLSIZE"), v)) {
        return false;
    }
    cellsize_ = v.toDouble();
    if (takeHeader(QStringLiteral("NODATA_VALUE"), v)) {
        nodata_ = v.toFloat();
    }

    data_.reserve(ncols_ * nrows_);
    for (const QString& line : lines) {
        const QString normalized = QString(line).replace(QLatin1Char('\t'), QLatin1Char(' '));
        const QStringList vals = splitWs(normalized);
        for (const QString& s : vals) {
            data_.push_back(s.toFloat());
        }
    }
    if (static_cast<int>(data_.size()) < ncols_ * nrows_) {
        return false;
    }

    const double half = corner_ ? 0.0 : cellsize_ * 0.5;
    const double minX = xll_ - (corner_ ? 0.0 : half);
    const double minY = yll_ - (corner_ ? 0.0 : half);
    extent_ = Extent(minX, minY, minX + ncols_ * cellsize_, minY + nrows_ * cellsize_);

    minElev_ = std::numeric_limits<float>::max();
    maxElev_ = std::numeric_limits<float>::lowest();
    for (float e : data_) {
        if (e == nodata_) {
            continue;
        }
        minElev_ = std::min(minElev_, e);
        maxElev_ = std::max(maxElev_, e);
    }
    if (minElev_ > maxElev_) {
        minElev_ = maxElev_ = 0.f;
    }

    valid_ = true;
    ++revision_;
    return true;
}

bool AsciiGridTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    outElev = 0.f;
    if (!valid_ || !extent_.contains(lonDeg, latDeg)) {
        return false;
    }
    const double half = corner_ ? 0.0 : cellsize_ * 0.5;
    const double originX = xll_ - (corner_ ? 0.0 : half);
    const double originY = yll_ - (corner_ ? 0.0 : half);
    const double fx = (lonDeg - originX) / cellsize_;
    const double fy = (latDeg - originY) / cellsize_; // 0 at south edge, nrows at north edge
    // ASC rows are top-to-bottom; row 0 is northernmost.
    const double rowF = static_cast<double>(nrows_) - fy;
    const double colF = fx;

    if (colF < 0 || rowF < 0 || colF > ncols_ - 1 || rowF > nrows_ - 1) {
        return false;
    }

    const int c0 = static_cast<int>(std::floor(colF));
    const int r0 = static_cast<int>(std::floor(rowF));
    const int c1 = std::min(c0 + 1, ncols_ - 1);
    const int r1 = std::min(r0 + 1, nrows_ - 1);
    const float tx = static_cast<float>(colF - c0);
    const float ty = static_cast<float>(rowF - r0);

    const auto at = [&](int r, int c) {
        return data_[static_cast<size_t>(r * ncols_ + c)];
    };
    const float v00 = at(r0, c0);
    const float v10 = at(r0, c1);
    const float v01 = at(r1, c0);
    const float v11 = at(r1, c1);
    if (v00 == nodata_ || v10 == nodata_ || v01 == nodata_ || v11 == nodata_) {
        return false;
    }
    outElev = bilinear(v00, v10, v01, v11, tx, ty);
    return true;
}

bool HeightmapTerrainSource::load(const QImage& image,
                                  const Extent& extentWgs84,
                                  Encoding encoding,
                                  float minElev,
                                  float maxElev)
{
    if (image.isNull() || !extentWgs84.isValid()) {
        return false;
    }
    image_ = image.convertToFormat(QImage::Format_ARGB32);
    extent_ = extentWgs84;
    encoding_ = encoding;
    minElev_ = minElev;
    maxElev_ = maxElev;
    if (encoding_ == Encoding::Terrarium) {
        minElev_ = -32768.f;
        maxElev_ = 32767.f;
    }
    valid_ = true;
    ++revision_;
    return true;
}

float HeightmapTerrainSource::decodePixel(const QRgb pixel) const
{
    if (encoding_ == Encoding::Terrarium) {
        const int r = qRed(pixel);
        const int g = qGreen(pixel);
        const int b = qBlue(pixel);
        return static_cast<float>(r * 256 + g + b / 256.0 - 32768.0);
    }
    const float t = qRed(pixel) / 255.f;
    return minElev_ + t * (maxElev_ - minElev_);
}

bool HeightmapTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    outElev = 0.f;
    if (!valid_ || !extent_.contains(lonDeg, latDeg)) {
        return false;
    }
    const double u = (lonDeg - extent_.minX) / extent_.width();
    const double v = 1.0 - (latDeg - extent_.minY) / extent_.height();
    const double x = u * (image_.width() - 1);
    const double y = v * (image_.height() - 1);
    const int x0 = static_cast<int>(std::floor(x));
    const int y0 = static_cast<int>(std::floor(y));
    const int x1 = std::min(x0 + 1, image_.width() - 1);
    const int y1 = std::min(y0 + 1, image_.height() - 1);
    const float tx = static_cast<float>(x - x0);
    const float ty = static_cast<float>(y - y0);
    const float v00 = decodePixel(image_.pixel(x0, y0));
    const float v10 = decodePixel(image_.pixel(x1, y0));
    const float v01 = decodePixel(image_.pixel(x0, y1));
    const float v11 = decodePixel(image_.pixel(x1, y1));
    outElev = bilinear(v00, v10, v01, v11, tx, ty);
    return true;
}

ProceduralTerrainSource::ProceduralTerrainSource(float amplitude)
    : amplitude_(amplitude)
{
}

bool ProceduralTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    // Simple multi-frequency ridges.
    const double a = std::sin(lonDeg * 0.15) * std::cos(latDeg * 0.2);
    const double b = std::sin(lonDeg * 0.6 + latDeg * 0.4) * 0.35;
    const double c = std::sin((lonDeg + latDeg) * 1.3) * 0.15;
    outElev = static_cast<float>((a + b + c) * amplitude_);
    return true;
}

#if defined(MLQT_HAVE_GDAL) && MLQT_HAVE_GDAL
bool GdalTerrainSource::load(const QString& filePath)
{
    valid_ = false;
    GDALAllRegister();
    GDALDataset* ds = static_cast<GDALDataset*>(GDALOpen(filePath.toUtf8().constData(), GA_ReadOnly));
    if (!ds) {
        return false;
    }
    width_ = ds->GetRasterXSize();
    height_ = ds->GetRasterYSize();
    ds->GetGeoTransform(geoTransform_);
    GDALRasterBand* band = ds->GetRasterBand(1);
    int hasNoData = 0;
    nodata_ = static_cast<float>(band->GetNoDataValue(&hasNoData));
    if (!hasNoData) {
        nodata_ = -9999.f;
    }
    data_.resize(static_cast<size_t>(width_ * height_));
    if (band->RasterIO(GF_Read, 0, 0, width_, height_, data_.data(), width_, height_, GDT_Float32, 0, 0)
        != CE_None) {
        GDALClose(ds);
        return false;
    }

    // Assume source already in WGS84 for simplicity when no SRS; otherwise approximate.
    const double minX = geoTransform_[0];
    const double maxY = geoTransform_[3];
    const double maxX = minX + width_ * geoTransform_[1];
    const double minY = maxY + height_ * geoTransform_[5];
    extent_ = Extent(std::min(minX, maxX), std::min(minY, maxY), std::max(minX, maxX),
                     std::max(minY, maxY));

    minElev_ = std::numeric_limits<float>::max();
    maxElev_ = std::numeric_limits<float>::lowest();
    for (float e : data_) {
        if (hasNoData && e == nodata_) {
            continue;
        }
        minElev_ = std::min(minElev_, e);
        maxElev_ = std::max(maxElev_, e);
    }
    GDALClose(ds);
    valid_ = true;
    ++revision_;
    return true;
}

bool GdalTerrainSource::sampleElevation(double lonDeg, double latDeg, float& outElev) const
{
    outElev = 0.f;
    if (!valid_ || !extent_.contains(lonDeg, latDeg)) {
        return false;
    }
    const double colF = (lonDeg - geoTransform_[0]) / geoTransform_[1];
    const double rowF = (latDeg - geoTransform_[3]) / geoTransform_[5];
    if (colF < 0 || rowF < 0 || colF > width_ - 1 || rowF > height_ - 1) {
        return false;
    }
    const int c0 = static_cast<int>(std::floor(colF));
    const int r0 = static_cast<int>(std::floor(rowF));
    const int c1 = std::min(c0 + 1, width_ - 1);
    const int r1 = std::min(r0 + 1, height_ - 1);
    const float tx = static_cast<float>(colF - c0);
    const float ty = static_cast<float>(rowF - r0);
    const auto at = [&](int r, int c) { return data_[static_cast<size_t>(r * width_ + c)]; };
    const float v00 = at(r0, c0);
    const float v10 = at(r0, c1);
    const float v01 = at(r1, c0);
    const float v11 = at(r1, c1);
    if (v00 == nodata_ || v10 == nodata_ || v01 == nodata_ || v11 == nodata_) {
        return false;
    }
    outElev = bilinear(v00, v10, v01, v11, tx, ty);
    return true;
}
#endif

} // namespace source
} // namespace maplite
