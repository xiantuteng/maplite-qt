#include "maplite/source/MBTilesTileSource.h"

#include <QBuffer>
#include <QDir>
#include <QFileInfo>
#include <QSqlError>
#include <QSqlQuery>
#include <QUuid>
#include <QVariant>

namespace maplite {
namespace source {

MBTilesTileSource::MBTilesTileSource(QObject* parent)
    : QObject(parent)
    , connectionName_(QStringLiteral("mbtiles-%1").arg(QUuid::createUuid().toString(QUuid::WithoutBraces)))
{
}

MBTilesTileSource::~MBTilesTileSource()
{
    close();
}

void MBTilesTileSource::close()
{
    if (db_.isOpen()) {
        db_.close();
    }
    db_ = QSqlDatabase();
    filePath_.clear();
    if (QSqlDatabase::contains(connectionName_)) {
        QSqlDatabase::removeDatabase(connectionName_);
    }
}

bool MBTilesTileSource::isVector() const
{
    const QString f = format_.toLower();
    return f == QLatin1String("pbf") || f == QLatin1String("mvt");
}

qint64 MBTilesTileSource::tmsRow(const TileCoord& xyz) const
{
    return static_cast<qint64>((1LL << xyz.z) - 1 - xyz.y);
}

bool MBTilesTileSource::open(const QString& filePath)
{
    close();
    db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName_);
    db_.setDatabaseName(filePath);
    if (!db_.open()) {
        emit failed(db_.lastError().text());
        return false;
    }
    filePath_ = filePath;
    loadMetadata();
    emit opened();
    return true;
}

bool MBTilesTileSource::openForWrite(const QString& filePath, const QVariantMap& defaultMetadata)
{
    close();
    QDir().mkpath(QFileInfo(filePath).absolutePath());
    db_ = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), connectionName_);
    db_.setDatabaseName(filePath);
    if (!db_.open()) {
        emit failed(db_.lastError().text());
        return false;
    }
    filePath_ = filePath;

    QSqlQuery q(db_);
    q.exec(QStringLiteral("PRAGMA journal_mode=WAL"));
    q.exec(QStringLiteral("PRAGMA synchronous=NORMAL"));
    q.exec(QStringLiteral("CREATE TABLE IF NOT EXISTS metadata (name TEXT, value TEXT)"));
    q.exec(QStringLiteral(
        "CREATE TABLE IF NOT EXISTS tiles (zoom_level INTEGER, tile_column INTEGER, tile_row INTEGER, tile_data BLOB)"));
    q.exec(QStringLiteral(
        "CREATE UNIQUE INDEX IF NOT EXISTS tile_index ON tiles (zoom_level, tile_column, tile_row)"));

    bool hasMetadata = false;
    if (q.exec(QStringLiteral("SELECT 1 FROM metadata LIMIT 1")) && q.next()) {
        hasMetadata = true;
    }
    if (!hasMetadata) {
        QVariantMap meta = defaultMetadata;
        if (!meta.contains(QStringLiteral("format"))) {
            meta.insert(QStringLiteral("format"), QStringLiteral("png"));
        }
        if (!meta.contains(QStringLiteral("type"))) {
            meta.insert(QStringLiteral("type"), QStringLiteral("baselayer"));
        }
        for (auto it = meta.begin(); it != meta.end(); ++it) {
            q.prepare(QStringLiteral("INSERT INTO metadata(name,value) VALUES(?,?)"));
            q.addBindValue(it.key());
            q.addBindValue(it.value().toString());
            q.exec();
        }
    }

    loadMetadata();
    emit opened();
    return true;
}

bool MBTilesTileSource::putRawTile(const TileCoord& xyz, const QByteArray& data)
{
    if (!db_.isOpen() || data.isEmpty()) {
        return false;
    }
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "INSERT OR REPLACE INTO tiles(zoom_level,tile_column,tile_row,tile_data) VALUES(?,?,?,?)"));
    q.addBindValue(xyz.z);
    q.addBindValue(xyz.x);
    q.addBindValue(tmsRow(xyz));
    q.addBindValue(data);
    return q.exec();
}

bool MBTilesTileSource::putRasterTile(const TileCoord& xyz, const QImage& image, const char* format)
{
    if (image.isNull()) {
        return false;
    }
    QByteArray bytes;
    QBuffer buffer(&bytes);
    if (!buffer.open(QIODevice::WriteOnly)) {
        return false;
    }
    if (!image.save(&buffer, format)) {
        return false;
    }
    return putRawTile(xyz, bytes);
}

void MBTilesTileSource::loadMetadata()
{
    metadata_.clear();
    QSqlQuery q(db_);
    if (q.exec(QStringLiteral("SELECT name, value FROM metadata"))) {
        while (q.next()) {
            metadata_.insert(q.value(0).toString(), q.value(1));
        }
    }
    format_ = metadata_.value(QStringLiteral("format")).toString();
    minZoom_ = metadata_.value(QStringLiteral("minzoom"), 0).toInt();
    maxZoom_ = metadata_.value(QStringLiteral("maxzoom"), 0).toInt();

    const QString bounds = metadata_.value(QStringLiteral("bounds")).toString();
    const QStringList parts = bounds.split(QLatin1Char(','));
    if (parts.size() == 4) {
        boundsWgs84_ = Extent(parts[0].toDouble(), parts[1].toDouble(),
                              parts[2].toDouble(), parts[3].toDouble());
    } else {
        boundsWgs84_ = Extent::world4326();
    }
}

bool MBTilesTileSource::hasTile(const TileCoord& xyz) const
{
    if (!db_.isOpen()) {
        return false;
    }
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "SELECT 1 FROM tiles WHERE zoom_level=? AND tile_column=? AND tile_row=? LIMIT 1"));
    q.addBindValue(xyz.z);
    q.addBindValue(xyz.x);
    q.addBindValue(tmsRow(xyz));
    return q.exec() && q.next();
}

QByteArray MBTilesTileSource::getRawTile(const TileCoord& xyz) const
{
    if (!db_.isOpen()) {
        return {};
    }
    QSqlQuery q(db_);
    q.prepare(QStringLiteral(
        "SELECT tile_data FROM tiles WHERE zoom_level=? AND tile_column=? AND tile_row=? LIMIT 1"));
    q.addBindValue(xyz.z);
    q.addBindValue(xyz.x);
    q.addBindValue(tmsRow(xyz));
    if (!q.exec() || !q.next()) {
        return {};
    }
    return q.value(0).toByteArray();
}

QImage MBTilesTileSource::getRasterTile(const TileCoord& xyz) const
{
    const QByteArray data = getRawTile(xyz);
    if (data.isEmpty()) {
        return {};
    }
    QImage image;
    image.loadFromData(data);
    return image;
}

bool MBTilesTileSource::createRasterMbtiles(const QString& filePath,
                                            const QVariantMap& metadata,
                                            const QHash<TileCoord, QImage>& tiles)
{
    const QString conn = QStringLiteral("mbtiles-create-%1")
                             .arg(QUuid::createUuid().toString(QUuid::WithoutBraces));
    {
        QSqlDatabase db = QSqlDatabase::addDatabase(QStringLiteral("QSQLITE"), conn);
        db.setDatabaseName(filePath);
        if (!db.open()) {
            QSqlDatabase::removeDatabase(conn);
            return false;
        }

        QSqlQuery q(db);
        q.exec(QStringLiteral("CREATE TABLE metadata (name TEXT, value TEXT)"));
        q.exec(QStringLiteral(
            "CREATE TABLE tiles (zoom_level INTEGER, tile_column INTEGER, tile_row INTEGER, tile_data BLOB)"));
        q.exec(QStringLiteral(
            "CREATE UNIQUE INDEX tile_index ON tiles (zoom_level, tile_column, tile_row)"));

        for (auto it = metadata.begin(); it != metadata.end(); ++it) {
            q.prepare(QStringLiteral("INSERT INTO metadata(name,value) VALUES(?,?)"));
            q.addBindValue(it.key());
            q.addBindValue(it.value().toString());
            q.exec();
        }
        if (!metadata.contains(QStringLiteral("format"))) {
            q.prepare(QStringLiteral("INSERT INTO metadata(name,value) VALUES(?,?)"));
            q.addBindValue(QStringLiteral("format"));
            q.addBindValue(QStringLiteral("png"));
            q.exec();
        }

        for (auto it = tiles.begin(); it != tiles.end(); ++it) {
            const TileCoord& c = it.key();
            QByteArray bytes;
            QBuffer buffer(&bytes);
            buffer.open(QIODevice::WriteOnly);
            it.value().save(&buffer, "PNG");
            const qint64 row = static_cast<qint64>((1LL << c.z) - 1 - c.y);
            q.prepare(QStringLiteral(
                "INSERT INTO tiles(zoom_level,tile_column,tile_row,tile_data) VALUES(?,?,?,?)"));
            q.addBindValue(c.z);
            q.addBindValue(c.x);
            q.addBindValue(row);
            q.addBindValue(bytes);
            q.exec();
        }
        db.close();
    }
    QSqlDatabase::removeDatabase(conn);
    return true;
}

} // namespace source
} // namespace maplite
