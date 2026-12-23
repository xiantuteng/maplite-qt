#pragma once

#include "maplite/style/RasterStyle.h"

#include <QByteArray>
#include <QHash>
#include <QJsonObject>
#include <QString>
#include <QStringList>
#include <QVector>

namespace maplite {
namespace source {

/**
 * 轻量 Zarr v2 本地数组读取（REQ-RAS-05）：
 * 支持 .zarray/.zattrs、未压缩多 chunk、dtype |u1/<i2/<i4/<f4/<f8、时间/多波段任意维度切片、
 * 稀疏/缺失 chunk 填充；可作为 GeoZarr 数据立方的基础读取器。
 */
class ZarrArray {
public:
    static ZarrArray open(const QString& directory);
    bool isValid() const { return valid_; }
    QVector<int> shape() const { return shape_; }
    QVector<int> chunks() const { return chunks_; }
    QString dtype() const { return dtype_; }
    QJsonObject attrs() const { return attrs_; }
    QStringList dimensions() const { return dimensions_; }
    const QString& error() const { return error_; }

    /** 读取指定逻辑索引处的值（索引长度须等于维数）；缺失 chunk 返回 fillValue/NaN。 */
    bool valueAt(const QVector<int>& index, double* out) const;
    /** 固定第 dim 维索引（如时间维），返回去掉该维后的扁平数组（C 顺序）。 */
    QVector<double> slice(int dim, int index, QVector<int>* outShape = nullptr) const;
    /** 将 2D 数组或固定时间维的 3D 数组转换为 DataTile（用于 RasterStyle/RasterOps）。 */
    style::DataTile toDataTile(int timeIndex = -1, int timeDim = -1) const;

    void setExtent(const Extent& extent) { extent_ = extent; }
    Extent extent() const { return extent_; }

private:
    bool loadChunk(const QVector<int>& chunkCoord, QByteArray* out) const;
    double decode(const QByteArray& chunk, int offset) const;

    bool valid_ = false;
    QString dir_;
    QString error_;
    QVector<int> shape_;
    QVector<int> chunks_;
    QString dtype_;
    QString order_ = QStringLiteral("C");
    double fillValue_ = 0.0;
    bool hasFill_ = false;
    QString encoder_; // "raw"
    QJsonObject attrs_;
    QStringList dimensions_;
    mutable QHash<QString, QByteArray> chunkCache_;
    Extent extent_;
};

} // namespace source
} // namespace maplite
