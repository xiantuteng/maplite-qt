#include "maplite/source/ZarrArray.h"

#include "maplite/style/RasterStyle.h"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <cmath>
#include <cstring>
#include <limits>

namespace maplite {
namespace source {

namespace {
int dtypeSize(const QString& dtype)
{
    const QString d = dtype.toLower();
    if (d == QStringLiteral("|u1") || d == QStringLiteral("u1") || d == QStringLiteral("|i1")) return 1;
    if (d == QStringLiteral("<i2") || d == QStringLiteral(">i2") || d == QStringLiteral("<u2") || d == QStringLiteral(">u2")) return 2;
    if (d == QStringLiteral("<i4") || d == QStringLiteral(">i4") || d == QStringLiteral("<f4") || d == QStringLiteral(">f4")) return 4;
    if (d == QStringLiteral("<f8") || d == QStringLiteral(">f8") || d == QStringLiteral("<i8")) return 8;
    return 0;
}
} // namespace

ZarrArray ZarrArray::open(const QString& directory)
{
    ZarrArray arr;
    arr.dir_ = directory;
    QFile f(QDir(directory).filePath(QStringLiteral(".zarray")));
    if (!f.open(QIODevice::ReadOnly)) {
        arr.error_ = QStringLiteral("cannot open .zarray");
        return arr;
    }
    QJsonParseError pe;
    const QJsonDocument doc = QJsonDocument::fromJson(f.readAll(), &pe);
    if (pe.error != QJsonParseError::NoError || !doc.isObject()) {
        arr.error_ = QStringLiteral("invalid .zarray JSON");
        return arr;
    }
    const QJsonObject o = doc.object();
    for (const QJsonValue& v : o.value(QStringLiteral("shape")).toArray())
        arr.shape_.append(v.toInt());
    for (const QJsonValue& v : o.value(QStringLiteral("chunks")).toArray())
        arr.chunks_.append(v.toInt());
    arr.dtype_ = o.value(QStringLiteral("dtype")).toString();
    arr.order_ = o.value(QStringLiteral("order")).toString(QStringLiteral("C"));
    if (o.contains(QStringLiteral("fill_value")) && !o.value(QStringLiteral("fill_value")).isNull()) {
        arr.fillValue_ = o.value(QStringLiteral("fill_value")).toDouble();
        arr.hasFill_ = true;
    }
    const QJsonValue comp = o.value(QStringLiteral("compressor"));
    if (!comp.isNull() && !comp.isUndefined()) {
        arr.error_ = QStringLiteral("compressed Zarr chunks are not supported");
        return arr;
    }
    if (arr.shape_.isEmpty() || arr.shape_.size() != arr.chunks_.size()
        || dtypeSize(arr.dtype_) <= 0) {
        arr.error_ = QStringLiteral("unsupported or invalid .zarray metadata");
        return arr;
    }
    if (arr.order_.compare(QStringLiteral("C"), Qt::CaseInsensitive) != 0) {
        arr.error_ = QStringLiteral("only C-order Zarr arrays are supported");
        return arr;
    }
    QFile af(QDir(directory).filePath(QStringLiteral(".zattrs")));
    if (af.open(QIODevice::ReadOnly)) {
        const QJsonDocument ad = QJsonDocument::fromJson(af.readAll());
        if (ad.isObject()) {
            arr.attrs_ = ad.object();
            for (const QJsonValue& v : arr.attrs_.value(QStringLiteral("_ARRAY_DIMENSIONS")).toArray())
                arr.dimensions_.append(v.toString());
        }
    }
    arr.valid_ = true;
    return arr;
}

double ZarrArray::decode(const QByteArray& chunk, int offset) const
{
    const int size = dtypeSize(dtype_);
    if (offset < 0 || offset + size > chunk.size()) {
        return std::numeric_limits<double>::quiet_NaN();
    }
    const auto* p = reinterpret_cast<const uchar*>(chunk.constData() + offset);
    const QString d = dtype_.toLower();
    const bool big = d.startsWith(QLatin1Char('>'));
    QByteArray tmp(reinterpret_cast<const char*>(p), size);
    if (big && size > 1) std::reverse(tmp.begin(), tmp.end());
    const auto* q = reinterpret_cast<const uchar*>(tmp.constData());
    if (d.endsWith(QStringLiteral("u1")) || d.endsWith(QStringLiteral("i1"))) {
        return d.endsWith(QStringLiteral("i1")) ? static_cast<double>(static_cast<qint8>(*q))
                                                : static_cast<double>(*q);
    }
    if (d.endsWith(QStringLiteral("i2"))) {
        qint16 v; std::memcpy(&v, q, 2); return static_cast<double>(v);
    }
    if (d.endsWith(QStringLiteral("u2"))) {
        quint16 v; std::memcpy(&v, q, 2); return static_cast<double>(v);
    }
    if (d.endsWith(QStringLiteral("i4"))) {
        qint32 v; std::memcpy(&v, q, 4); return static_cast<double>(v);
    }
    if (d.endsWith(QStringLiteral("f4"))) {
        float v; std::memcpy(&v, q, 4);
        if (std::isnan(v)) return std::numeric_limits<double>::quiet_NaN();
        return static_cast<double>(v);
    }
    if (d.endsWith(QStringLiteral("f8"))) {
        double v; std::memcpy(&v, q, 8); return v;
    }
    return std::numeric_limits<double>::quiet_NaN();
}

bool ZarrArray::loadChunk(const QVector<int>& chunkCoord, QByteArray* out) const
{
    QStringList parts;
    for (int c : chunkCoord) parts.append(QString::number(c));
    const QString key = parts.join(QLatin1Char('.'));
    auto it = chunkCache_.constFind(key);
    if (it != chunkCache_.constEnd()) {
        *out = it.value();
        return !it.value().isEmpty();
    }
    QFile f(QDir(dir_).filePath(key));
    if (!f.open(QIODevice::ReadOnly)) {
        chunkCache_.insert(key, QByteArray());
        return false;
    }
    const QByteArray data = f.readAll();
    chunkCache_.insert(key, data);
    *out = data;
    return true;
}

bool ZarrArray::valueAt(const QVector<int>& index, double* out) const
{
    if (!valid_ || index.size() != shape_.size()) return false;
    const int nd = shape_.size();
    QVector<int> chunkCoord(nd);
    QVector<int> local(nd);
    int chunkByteOffset = 0;
    int stride = 1;
    for (int d = nd - 1; d >= 0; --d) {
        if (index.at(d) < 0 || index.at(d) >= shape_.at(d)) return false;
        chunkCoord[d] = index.at(d) / chunks_.at(d);
        local[d] = index.at(d) % chunks_.at(d);
    }
    // Find chunk base offset and local element offset for C-order chunk layout.
    int elemOffset = 0;
    int chunkStride = 1;
    int fullStride = 1;
    for (int d = nd - 1; d >= 0; --d) {
        chunkCoord[d] = index.at(d) / chunks_.at(d);
    }
    // chunk file linear index: C order over chunk shape (full chunks stored), last dim fastest.
    int lastDim = nd - 1;
    int size = dtypeSize(dtype_);
    chunkByteOffset = 0;
    int chunkShapeStride = 1;
    for (int d = nd - 1; d >= 0; --d) {
        chunkByteOffset += (local.at(d) * chunkShapeStride);
        chunkShapeStride *= chunks_.at(d);
    }
    chunkByteOffset *= size;
    QByteArray chunk;
    if (!loadChunk(chunkCoord, &chunk)) {
        if (out) *out = hasFill_ ? fillValue_ : std::numeric_limits<double>::quiet_NaN();
        return true;
    }
    if (chunkByteOffset + size > chunk.size()) {
        if (out) *out = hasFill_ ? fillValue_ : std::numeric_limits<double>::quiet_NaN();
        return true;
    }
    if (out) *out = decode(chunk, chunkByteOffset);
    return true;
}

QVector<double> ZarrArray::slice(int dim, int index, QVector<int>* outShape) const
{
    QVector<double> out;
    if (!valid_ || dim < 0 || dim >= shape_.size() || index < 0 || index >= shape_.at(dim)) {
        return out;
    }
    QVector<int> oshape;
    for (int d = 0; d < shape_.size(); ++d) {
        if (d != dim) oshape.append(shape_.at(d));
    }
    if (outShape) *outShape = oshape;
    if (oshape.isEmpty()) {
        QVector<int> idx(shape_.size(), 0);
        idx[dim] = index;
        double v = 0.0;
        if (valueAt(idx, &v)) out.append(v);
        return out;
    }
    const int total = std::accumulate(oshape.begin(), oshape.end(), 1, std::multiplies<int>());
    out.reserve(total);
    QVector<int> coords(oshape.size(), 0);
    for (int flat = 0; flat < total; ++flat) {
        QVector<int> full(shape_.size(), 0);
        int remaining = flat;
        for (int d = oshape.size() - 1; d >= 0; --d) {
            coords[d] = remaining % oshape.at(d);
            remaining /= oshape.at(d);
        }
        int od = 0;
        for (int d = 0; d < shape_.size(); ++d) {
            if (d == dim) full[d] = index;
            else full[d] = coords.at(od++);
        }
        double v = 0.0;
        valueAt(full, &v);
        out.append(v);
    }
    return out;
}

style::DataTile ZarrArray::toDataTile(int timeIndex, int timeDim) const
{
    style::DataTile tile;
    if (!valid_) return tile;
    QVector<int> oshape;
    QVector<double> vals;
    if (timeDim >= 0 && timeIndex >= 0 && timeDim < shape_.size()) {
        vals = slice(timeDim, timeIndex, &oshape);
    } else {
        oshape = shape_;
        const int total = std::accumulate(oshape.begin(), oshape.end(), 1, std::multiplies<int>());
        vals.reserve(total);
        QVector<int> coords(oshape.size(), 0);
        for (int flat = 0; flat < total; ++flat) {
            int remaining = flat;
            for (int d = oshape.size() - 1; d >= 0; --d) {
                coords[d] = remaining % oshape.at(d);
                remaining /= oshape.at(d);
            }
            double v = 0.0;
            valueAt(coords, &v);
            vals.append(v);
        }
    }
    if (oshape.size() == 2) {
        tile.width = oshape.at(1);
        tile.height = oshape.at(0);
        tile.bands = 1;
    } else if (oshape.size() == 3) {
        tile.height = oshape.at(1);
        tile.width = oshape.at(2);
        tile.bands = oshape.at(0);
    } else {
        return tile;
    }
    tile.values.resize(vals.size());
    for (int i = 0; i < vals.size(); ++i) tile.values[i] = static_cast<float>(vals.at(i));
    tile.extent = extent_;
    tile.nodata = hasFill_ ? static_cast<float>(fillValue_) : -9999.0f;
    return tile;
}

} // namespace source
} // namespace maplite
