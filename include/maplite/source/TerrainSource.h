#pragma once

#include "maplite/core/Extent.h"

#include <QImage>
#include <QString>
#include <cstdint>
#include <memory>
#include <vector>

namespace maplite {
namespace source {

class TerrainSource {
public:
    virtual ~TerrainSource() = default;
    virtual bool isValid() const = 0;
    virtual Extent extentWgs84() const = 0;
    virtual float minElevation() const = 0;
    virtual float maxElevation() const = 0;
    virtual bool sampleElevation(double lonDeg, double latDeg, float& outElev) const = 0;
    virtual uint64_t revision() const = 0;
};

class AsciiGridTerrainSource : public TerrainSource {
public:
    bool load(const QString& filePath);
    bool loadFromString(const QString& ascii);

    bool isValid() const override { return valid_; }
    Extent extentWgs84() const override { return extent_; }
    float minElevation() const override { return minElev_; }
    float maxElevation() const override { return maxElev_; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return revision_; }

private:
    bool parse(const QString& text);

    bool valid_ = false;
    int ncols_ = 0;
    int nrows_ = 0;
    double xll_ = 0.0;
    double yll_ = 0.0;
    double cellsize_ = 1.0;
    bool corner_ = true;
    float nodata_ = -9999.f;
    std::vector<float> data_;
    Extent extent_;
    float minElev_ = 0.f;
    float maxElev_ = 0.f;
    uint64_t revision_ = 0;
};

class HeightmapTerrainSource : public TerrainSource {
public:
    enum class Encoding { Grayscale, Terrarium };

    bool load(const QImage& image,
              const Extent& extentWgs84,
              Encoding encoding,
              float minElev = 0.f,
              float maxElev = 1000.f);

    bool isValid() const override { return valid_; }
    Extent extentWgs84() const override { return extent_; }
    float minElevation() const override { return minElev_; }
    float maxElevation() const override { return maxElev_; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return revision_; }

private:
    float decodePixel(const QRgb pixel) const;

    bool valid_ = false;
    QImage image_;
    Extent extent_;
    Encoding encoding_ = Encoding::Grayscale;
    float minElev_ = 0.f;
    float maxElev_ = 1000.f;
    uint64_t revision_ = 0;
};

class ProceduralTerrainSource : public TerrainSource {
public:
    explicit ProceduralTerrainSource(float amplitude = 800.f);

    bool isValid() const override { return true; }
    Extent extentWgs84() const override { return Extent::world4326(); }
    float minElevation() const override { return -amplitude_; }
    float maxElevation() const override { return amplitude_; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return 1; }

private:
    float amplitude_ = 800.f;
};

#if defined(MLQT_HAVE_GDAL) && MLQT_HAVE_GDAL
class GdalTerrainSource : public TerrainSource {
public:
    bool load(const QString& filePath);
    bool isValid() const override { return valid_; }
    Extent extentWgs84() const override { return extent_; }
    float minElevation() const override { return minElev_; }
    float maxElevation() const override { return maxElev_; }
    bool sampleElevation(double lonDeg, double latDeg, float& outElev) const override;
    uint64_t revision() const override { return revision_; }

private:
    bool valid_ = false;
    std::vector<float> data_;
    int width_ = 0;
    int height_ = 0;
    double geoTransform_[6] = {0, 1, 0, 0, 0, -1};
    Extent extent_;
    float minElev_ = 0.f;
    float maxElev_ = 0.f;
    float nodata_ = -9999.f;
    uint64_t revision_ = 0;
};
#endif

} // namespace source
} // namespace maplite
