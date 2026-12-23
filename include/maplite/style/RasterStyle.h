#pragma once

#include "maplite/core/Extent.h"

#include <QColor>
#include <QImage>
#include <QString>
#include <QVector>
#include <QJsonObject>
#include <QJsonArray>

namespace maplite {
namespace style {

/** 栅格颜色映射色标（REQ-RAS-03）。 */
struct DataTile;

struct RasterColorStop {
    double value = 0.0;
    QColor color;
};

/** 栅格统计信息。 */
struct RasterStats {
    double min = 0.0;
    double max = 0.0;
    double mean = 0.0;
    double stdDev = 0.0;
    double percentileLow = 0.0;
    double percentileHigh = 0.0;
};

/**
 * 栅格样式：颜色表/渐变映射、波段选择、对比度拉伸（最小最大/百分比截断/标准差）、
 * 亮度/对比度/伽马/反色与 NoData 透明（REQ-RAS-03）。
 */
class RasterStyle {
public:
    enum class StretchMode { None = 0, MinMax, PercentClip, StdDev };
    enum class BandSource { Luminance = 0, Red, Green, Blue };

    void setColorRamp(const QVector<RasterColorStop>& stops);
    QVector<RasterColorStop> colorRamp() const { return ramp_; }
    void setStretchMode(StretchMode mode) { mode_ = mode; }
    StretchMode stretchMode() const { return mode_; }
    void setPercentClip(double percent);
    double percentClip() const { return percentClip_; }
    void setStdDevCount(double count);
    double stdDevCount() const { return stdDevCount_; }
    void setMinMax(double lo, double hi);
    bool hasExplicitRange() const { return hasExplicitRange_; }
    double rangeLow() const { return rangeLow_; }
    double rangeHigh() const { return rangeHigh_; }
    void setBandSource(BandSource band) { band_ = band; }
    BandSource bandSource() const { return band_; }
    void setBrightness(double brightness); // -1..1
    double brightness() const { return brightness_; }
    void setContrast(double contrast); // -1..1
    double contrast() const { return contrast_; }
    void setGamma(double gamma);
    double gamma() const { return gamma_; }
    void setInvert(bool invert) { invert_ = invert; }
    bool invert() const { return invert_; }
    void setNodata(double value, bool enabled);
    bool nodataEnabled() const { return nodataEnabled_; }
    double nodataValue() const { return nodataValue_; }
    void setOpacity(double opacity);
    double opacity() const { return opacity_; }

    static RasterStats computeStats(const QVector<float>& values, double percentileClip = 2.0);
    /** 从图像取波段/亮度值（0..255 归一化到 0..1 之外保持原始 0..255? 统一使用 0..255 值域映射色标）。 */
    QColor mapValue(double value, const RasterStats& range) const;
    QImage apply(const QImage& source) const;
    /** 序列化为 JSON（可保存/加载样式）。 */
    QJsonObject toJson() const;
    static RasterStyle fromJson(const QJsonObject& obj);
    /** 山体阴影（REQ-RAS-07）：基于高程网格与光照方位/高度角生成阴影图。 */
    static QImage hillshade(const DataTile& dem, double azimuthDeg, double altitudeDeg,
                            double zFactor = 1.0);
    /** 海平面上升/淹没模拟：水位以下着色 waterColor，以上按高程色带显示。 */
    static QImage flood(const DataTile& dem, double waterLevel, const QColor& waterColor,
                        bool translucentAbove = false);

private:
    QVector<RasterColorStop> ramp_;
    StretchMode mode_ = StretchMode::None;
    double percentClip_ = 2.0;
    double stdDevCount_ = 2.0;
    bool hasExplicitRange_ = false;
    double rangeLow_ = 0.0;
    double rangeHigh_ = 255.0;
    BandSource band_ = BandSource::Luminance;
    double brightness_ = 0.0;
    double contrast_ = 0.0;
    double gamma_ = 1.0;
    bool invert_ = false;
    bool nodataEnabled_ = false;
    double nodataValue_ = -9999.0;
    double opacity_ = 1.0;
};

/** 栅格分析/派生运算（REQ-RAS-06）。 */
struct DataTile;
class RasterOps {
public:
    /** 逐像元二元运算：add/sub/mul/div/min/max；标量 version 与 b 全部像元运算。 */
    static DataTile binary(const DataTile& a, const QString& op, const DataTile& b);
    static DataTile scalar(const DataTile& a, const QString& op, double value);
    /** 仿射参数（缩放/旋转/平移）重采样到输出网格（最近邻，NaN 保留）。 */
    static DataTile affineTransform(const DataTile& src, double scaleX, double scaleY,
                                    double rotationDeg, double translateX, double translateY,
                                    int outWidth, int outHeight);
    /** 滤镜：invert / brightness / contrast / grayscale / boxblur；amount 参数含义见实现。 */
    static DataTile filter(const DataTile& src, const QString& kind, double amount = 1.0);
    /** 分形栅格（FBM 值噪声）生成，值域 [0,1]。 */
    static DataTile fractal(int width, int height, int seed = 1, double roughness = 0.5,
                            int octaves = 4);
    /** 等高线提取：marching squares 线段列表（坐标为 DataTile extent 的坐标）。 */
    static QVector<QVector<Coordinate>> contours(const DataTile& tile, double interval,
                                                 double base = 0.0);
    /** 区域生长：从种子像元按容差扩展，返回 0/1 mask（与 width*height 对齐）。 */
    static QVector<quint8> regionGrow(const DataTile& tile, int seedX, int seedY,
                                      double tolerance);
    /** 稀疏观测最近邻重采样补全。 */
    static DataTile resampleNearest(const DataTile& src, int outWidth, int outHeight,
                                    float fillValue = 0.0f);
};

/** 数据瓦片/栅格数值数组模型（REQ-RAS-02）。 */
struct DataTile {
    int width = 0;
    int height = 0;
    int bands = 1;
    QVector<float> values; // band-major: values[band * width*height + y*width + x]
    Extent extent;         // 瓦片地理范围
    QString projection = QStringLiteral("EPSG:3857");
    double nodata = -9999.0;
    QStringList bandNames;

    bool isValid() const { return width > 0 && height > 0 && bands > 0
        && values.size() == width * height * bands; }
    float at(int band, int x, int y) const;
    void setAt(int band, int x, int y, float value);
    /** 地理坐标像元查询（最近邻），返回 false 表示越界/无效。 */
    bool sample(const Coordinate& coord, int band, float* out) const;
    /** 转换为多波段/灰度图像用于显示（值域按 min/max 归一化）。 */
    QImage toImage() const;
};

} // namespace style
} // namespace maplite
