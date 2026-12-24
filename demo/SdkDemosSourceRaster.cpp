#include "DemoAssets.h"
#include "MainWindow.h"

#include "maplite/core/Extent.h"
#include "maplite/core/Map.h"
#include "maplite/core/TileGrid.h"
#include "maplite/core/View.h"
#include "maplite/feature/Feature.h"
#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"
#include "maplite/layer/BaseLayer.h"
#include "maplite/qt/MapWidget.h"
#include "maplite/source/ImageryServices.h"
#include "maplite/source/MBTilesTileSource.h"
#include "maplite/source/OfflineDirectoryTileSource.h"
#include "maplite/source/ProceduralTileGenerator.h"
#include "maplite/source/ServiceParsers.h"
#include "maplite/source/TileSource.h"
#include "maplite/source/TileWMSSource.h"
#include "maplite/source/TileWMTSSource.h"
#include "maplite/source/VectorSource.h"
#include "maplite/source/XYZTileSource.h"
#include "maplite/source/ZarrArray.h"
#include "maplite/style/RasterStyle.h"

#include <QBuffer>
#include <QByteArray>
#include <QColor>
#include <QDate>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QTime>
#include <QTimer>
#include <QTemporaryDir>
#include <QVector>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <memory>

namespace {

void appendBE32(QByteArray& b, quint32 v)
{
    for (int i = 3; i >= 0; --i) {
        b.append(static_cast<char>((v >> (i * 8)) & 0xff));
    }
}

void appendBE64(QByteArray& b, quint64 v)
{
    for (int i = 7; i >= 0; --i) {
        b.append(static_cast<char>((v >> (i * 8)) & 0xff));
    }
}

QByteArray minimalPmTilesHeader()
{
    QByteArray header = QByteArrayLiteral("PMTiles");
    header.append(char(3)); // version
    appendBE64(header, 127); // root dir offset
    appendBE64(header, 5);   // root dir length
    appendBE64(header, 132); // metadata offset
    appendBE64(header, 0);   // metadata length
    appendBE64(header, 0);   // leaf offset
    appendBE64(header, 0);   // leaf length
    appendBE64(header, 132); // tile data offset
    appendBE64(header, 4);   // tile data length
    appendBE64(header, 1);   // addressed tiles
    appendBE64(header, 1);   // tile entries
    appendBE64(header, 1);   // tile contents
    header.append(char(0));  // clustered
    header.append(char(0));  // internal compression none
    header.append(char(0));  // tile compression none
    header.append(char(1));  // tile type mvt
    header.append(char(0));  // min zoom
    header.append(char(0));  // max zoom
    appendBE32(header, static_cast<quint32>(static_cast<qint32>(-1800000000)));
    appendBE32(header, static_cast<quint32>(static_cast<qint32>(-850000000)));
    appendBE32(header, static_cast<quint32>(static_cast<qint32>(1800000000)));
    appendBE32(header, static_cast<quint32>(static_cast<qint32>(850000000)));
    header.append(char(0));
    appendBE32(header, 0);
    appendBE32(header, 0);
    return header;
}

} // namespace

void MainWindow::addSourceDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("数据源与服务"));

    // REQ-SRC-01 数据源加载生命周期 / 进度 / 自定义加载函数
    struct SavedBaseMapState {
        maplite::source::BaseMapPreset preset = maplite::source::BaseMapPreset::OfflineGrid;
        QString url;
        bool offline = false;
    };
    auto savedBaseMap = std::make_shared<SavedBaseMapState>();
    auto baseMapCaptured = std::make_shared<bool>(false);
    addDemoButton(s, QStringLiteral("SRC-01"), QStringLiteral("自定义瓦片加载与进度"),
                  QStringLiteral("setTileLoadFunction 自定义加载 + loadStarted/loadProgress/loadEnded 事件"),
                  [this, savedBaseMap, baseMapCaptured]() {
                      auto* map = mapWidget_->map();
                      if (auto existing = map->layerById(QStringLiteral("basemap"))) {
                          if (auto tl = std::dynamic_pointer_cast<layer::TileLayer>(existing)) {
                              auto* src = dynamic_cast<source::XYZTileSource*>(tl->tileSource());
                              if (src) {
                                  if (!*baseMapCaptured) {
                                      savedBaseMap->preset = src->preset();
                                      savedBaseMap->url = src->urlTemplate();
                                      savedBaseMap->offline = src->offlineMode();
                                      *baseMapCaptured = true;
                                  }
                                  QObject::disconnect(src, nullptr, this, nullptr);
                                  src->setTileLoadFunction(
                                      [this](const TileCoord& coord, const QString&,
                                             source::TileLoadCallback cb) {
                                          QTimer::singleShot(35, this, [coord, cb]() {
                                              QImage img =
                                                  source::ProceduralTileGenerator::generate(
                                                      coord, 256, 1.0);
                                              QByteArray bytes;
                                              QBuffer buf(&bytes);
                                              buf.open(QIODevice::WriteOnly);
                                              img.save(&buf, "PNG");
                                              cb(bytes, QString());
                                          });
                                      });
                                  connect(src, &source::TileSource::loadStarted, this,
                                          [this]() {
                                              setStatus(
                                                  QStringLiteral("SRC-01: 开始加载瓦片…"));
                                          },
                                          Qt::UniqueConnection);
                                  connect(src, &source::TileSource::loadProgress, this,
                                          [this](int loaded, int total) {
                                              setStatus(QStringLiteral(
                                                            "SRC-01 加载进度: %1 / %2")
                                                            .arg(loaded)
                                                            .arg(total));
                                          },
                                          Qt::UniqueConnection);
                                  connect(src, &source::TileSource::loadEnded, this,
                                          [this]() {
                                              setStatus(
                                                  QStringLiteral("SRC-01: 本批瓦片加载完成"));
                                          },
                                          Qt::UniqueConnection);
                                  src->setUrlTemplate(
                                      QStringLiteral("custom://example/{z}/{x}/{y}.png"));
                                  src->setOfflineMode(false);
                                  src->setMemoryCacheCapacity(64);
                                  setStatus(QStringLiteral(
                                      "SRC-01: 已安装自定义瓦片加载函数，等待重绘触发加载"));
                                  mapWidget_->update();
                              }
                          }
                      }
                  },
                  QStringLiteral("点击将底图改用自定义异步加载函数（模拟 35ms 延迟）并显示加载进度；"
                                 "缩放或平移地图触发瓦片加载，退出演示恢复原底图数据源与加载方式。"),
                  [this, savedBaseMap, baseMapCaptured]() {
                      auto* src = mapWidget_->baseMapSource();
                      if (!src || !*baseMapCaptured) {
                          return;
                      }
                      *baseMapCaptured = false;
                      QObject::disconnect(src, nullptr, this, nullptr);
                      src->setTileLoadFunction({});
                      src->setPreset(savedBaseMap->preset);
                      if (!savedBaseMap->url.isEmpty()
                          && src->urlTemplate() != savedBaseMap->url) {
                          src->setUrlTemplate(savedBaseMap->url);
                      }
                      if (src->offlineMode() != savedBaseMap->offline) {
                          src->setOfflineMode(savedBaseMap->offline);
                      }
                      mapWidget_->update();
                  });

    // REQ-SRC-02 WMS
    addDemoButton(s, QStringLiteral("SRC-02"), QStringLiteral("WMS 图层（GetMap URL）"),
                  QStringLiteral("addWmsLayer 在线 WMS 图层，自动生成 GetMap 瓦片请求"),
                  [this]() {
                      const QString id = mapWidget_->addWmsLayer(
                          QStringLiteral("https://ows.terrestris.de/osm/service"),
                          {{QStringLiteral("LAYERS"), QStringLiteral("OSM-WMS")},
                           {QStringLiteral("STYLES"), QString()},
                           {QStringLiteral("FORMAT"), QStringLiteral("image/png")},
                           {QStringLiteral("VERSION"), QStringLiteral("1.3.0")}},
                          1.0, QStringLiteral("example-wms"));
                      refreshLayerPanel();
                      setStatus(id.isEmpty()
                                    ? QStringLiteral("SRC-02: WMS 图层添加失败")
                                    : QStringLiteral("SRC-02: 已添加 WMS 图层（在线示例服务）"));
                  },
                  QStringLiteral("点击通过 addWmsLayer 叠加在线 OSM-WMS 图层（在线环境需联网）；"
                                 "可在右侧图层面板隐藏或调整透明度，退出演示移除该 WMS 图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-wms")); });

    addDemoButton(s, QStringLiteral("SRC-02"), QStringLiteral("WMS 能力解析与图例 URL"),
                  QStringLiteral("TileWMSSource::parseCapabilities + getGetMapUrl + getLegendGraphicUrl"),
                  [this]() {
                      using namespace maplite;
                      const QByteArray xml = QByteArrayLiteral(
                          "<?xml version=\"1.0\"?><WMS_Capabilities version=\"1.3.0\">"
                          "<Capability><Layer><Title>Root</Title><Layer><Name>roads</Name>"
                          "<Title>Road Network</Title><CRS>EPSG:3857</CRS>"
                          "<Format>image/png</Format><Style><Name>line</Name></Style>"
                          "</Layer></Layer></Capability></WMS_Capabilities>");
                      const auto caps = source::TileWMSSource::parseCapabilities(xml);
                      source::TileWMSSource wms;
                      wms.setUrl(QStringLiteral("https://ows.terrestris.de/osm/service"));
                      wms.setParams({{QStringLiteral("LAYERS"), QStringLiteral("OSM-WMS")},
                                     {QStringLiteral("VERSION"), QStringLiteral("1.3.0")}});
                      const QString legend = wms.getLegendGraphicUrl(QStringLiteral("OSM-WMS"));
                      const QString getMap = wms.getGetMapUrl(
                          Extent(116.2, 39.8, 116.6, 40.0), 640, 480,
                          QStringLiteral("EPSG:3857"));
                      setStatus(QStringLiteral(
                                    "SRC-02: GetCapabilities 解析 %1 图层；GetLegendGraphic 可用；"
                                    "单幅 GetMap 长度 %2")
                                    .arg(caps.layers.size())
                                    .arg(getMap.size()));
                      Q_UNUSED(legend);
                  },
                  QStringLiteral("点击解析示例 WMS GetCapabilities XML 并生成 GetLegendGraphic 与单幅 GetMap URL，"
                                 "结果见状态栏；纯接口演示无需退出。"));

    // REQ-SRC-03 WMTS
    addDemoButton(s, QStringLiteral("SRC-03"), QStringLiteral("WMTS 能力文档与 URL 生成"),
                  QStringLiteral("TileWMTSSource::loadCapabilitiesXml + KVP/REST URL + TileGrid 映射"),
                  [this]() {
                      using namespace maplite;
                      const QByteArray xml = QByteArrayLiteral(
                          "<?xml version=\"1.0\"?><Capabilities xmlns=\"http://www.opengis.net/wmts/1.0\" "
                          "xmlns:ows=\"http://www.opengis.net/ows/1.1\" version=\"1.0.0\">"
                          "<Contents><Layer><ows:Identifier>base</ows:Identifier>"
                          "<Style isDefault=\"true\"><ows:Identifier>default</ows:Identifier></Style>"
                          "<Format>image/png</Format><TileMatrixSetLink><TileMatrixSet>WebMercatorQuad"
                          "</TileMatrixSet></TileMatrixSetLink></Layer>"
                          "<TileMatrixSet><ows:Identifier>WebMercatorQuad</ows:Identifier>"
                          "<ows:SupportedCRS>EPSG:3857</ows:SupportedCRS>"
                          "<TileMatrix><ows:Identifier>0</ows:Identifier>"
                          "<ScaleDenominator>559082264.0287178</ScaleDenominator>"
                          "<TopLeftCorner>-20037508.3427892 20037508.3427892</TopLeftCorner>"
                          "<TileWidth>256</TileWidth><TileHeight>256</TileHeight>"
                          "<MatrixWidth>1</MatrixWidth><MatrixHeight>1</MatrixHeight>"
                          "</TileMatrix></TileMatrixSet></Contents></Capabilities>");
                      source::TileWMTSSource src;
                      src.setUrl(QStringLiteral("https://tiles.example/wmts"));
                      const bool ok = src.loadCapabilitiesXml(xml);
                      const auto caps = src.capabilities();
                      const QString kvp = src.getKvpTileUrl(
                          QStringLiteral("base"), QStringLiteral("default"),
                          QStringLiteral("image/png"), QStringLiteral("WebMercatorQuad"),
                          TileCoord{0, 0, 0});
                      const int gridLevels =
                          caps.tileMatrixSetList.isEmpty()
                              ? 0
                              : source::TileWMTSSource::tileGridFor(
                                    caps.tileMatrixSetList.first())
                                    .resolutions()
                                    .size();
                      setStatus(QStringLiteral(
                                    "SRC-03: WMTS 解析%1，图层 %2，矩阵集 %3，网格层级 %4，GetTile: %5")
                                    .arg(ok ? QStringLiteral("成功") : QStringLiteral("失败"))
                                    .arg(caps.layers.size())
                                    .arg(caps.tileMatrixSetList.size())
                                    .arg(gridLevels)
                                    .arg(kvp.left(72)));
                  },
                  QStringLiteral("点击解析示例 WMTS Capabilities 文档，生成 KVP GetTile URL 与瓦片网格，"
                                 "结果见状态栏；纯接口演示无需退出。"));

    // REQ-SRC-04 ArcGIS REST
    addDemoButton(s, QStringLiteral("SRC-04"), QStringLiteral("ArcGIS REST 瓦片图层"),
                  QStringLiteral("ArcGisRestSource::tileUrl 构建 ArcGIS MapServer 瓦片请求"),
                  [this]() {
                      using namespace maplite;
                      mapWidget_->map()->removeLayer(QStringLiteral("example-arcgis"));
                      auto* src = new source::XYZTileSource(mapWidget_);
                      const QString service = QStringLiteral(
                          "https://server.arcgisonline.com/ArcGIS/rest/services/"
                          "World_Street_Map/MapServer");
                      src->setUrlTemplate(service);
                      src->setTileUrlBuilder([service](const TileCoord& coord) {
                          return source::ArcGisRestSource::tileUrl(service, coord);
                      });
                      auto lyr = std::make_shared<layer::TileLayer>();
                      lyr->setId(QStringLiteral("example-arcgis"));
                      lyr->setName(QStringLiteral("ArcGIS REST 瓦片"));
                      lyr->setTileSource(src);
                      lyr->setZIndex(5);
                      lyr->setOpacity(0.9);
                      mapWidget_->map()->addLayer(lyr);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "SRC-04: 已添加 ArcGIS REST MapServer 瓦片图层（tile/z/y/x）"));
                  },
                  QStringLiteral("点击添加 ArcGIS World_Street_Map MapServer 瓦片图层（在线环境需联网）；"
                                 "缩放/平移查看加载，退出演示移除该图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-arcgis")); });

    addDemoButton(s, QStringLiteral("SRC-04"), QStringLiteral("ArcGIS 影像/要素服务接口"),
                  QStringLiteral("exportImageUrl / featureQueryUrl / parseQueryResponse / applyEdits"),
                  [this]() {
                      using namespace maplite;
                      const QString exportUrl = source::ArcGisRestSource::exportImageUrl(
                          QStringLiteral(
                              "https://server.arcgisonline.com/ArcGIS/rest/services/"
                              "World_Imagery/ImageServer"),
                          Extent(116.2, 39.8, 116.6, 40.0), 800, 600,
                          QStringLiteral("4326"), QStringLiteral("jpg"));
                      const QString queryUrl = source::ArcGisRestSource::featureQueryUrl(
                          QStringLiteral("https://services.example/FeatureServer"), 0,
                          {{QStringLiteral("where"), QStringLiteral("1=1")},
                           {QStringLiteral("outFields"), QStringLiteral("*")}});
                      const QByteArray response = QByteArrayLiteral(
                          "{\"features\":[{\"attributes\":{\"OBJECTID\":7,\"name\":\"A\"},"
                          "\"geometry\":{\"x\":116.4,\"y\":39.9}}]}");
                      const auto feats = source::ArcGisRestSource::parseQueryResponse(
                          response, QStringLiteral("EPSG:4326"), QStringLiteral("EPSG:3857"));
                      setStatus(QStringLiteral(
                                    "SRC-04: exportImage URL(%1) / query URL(%2) / 解析要素 %3 条")
                                    .arg(exportUrl.left(36), queryUrl.left(36))
                                    .arg(feats.size()));
                  },
                  QStringLiteral("点击生成 ArcGIS exportImage / featureQuery URL 并解析示例查询响应，"
                                 "结果见状态栏；纯接口演示无需退出。"));

    // REQ-SRC-05 TileJSON / Zoomify / IIIF / Bing
    addDemoButton(s, QStringLiteral("SRC-05"),
                  QStringLiteral("TileJSON/Zoomify/IIIF/Bing 解析"),
                  QStringLiteral("parseTileJson + ZoomifySource + IiifSource + BingMaps"),
                  [this]() {
                      using namespace maplite;
                      const auto info = source::parseTileJson(QByteArrayLiteral(
                          "{\"tilejson\":\"3.0.0\",\"tiles\":[\"https://tile.example/{z}/{x}/{y}.png\"],"
                          "\"minzoom\":2,\"maxzoom\":14,\"scheme\":\"tms\",\"attribution\":\"© Demo\"}"));
                      const source::ZoomifySource zoom(4096, 3072, 256);
                      const source::IiifSource::Info info2 = source::IiifSource::parseInfo(
                          QByteArrayLiteral("{\"@id\":\"https://iiif.example/iiif/2/img\","
                                            "\"width\":1000,\"height\":500}"));
                      const QString iiif = source::IiifSource::tileUrl(
                          QStringLiteral("https://iiif.example/iiif/2/img"), 4096, 3072,
                          TileCoord{2, 1, 0}, 256);
                      const QString bing = source::BingMaps::tileUrl(
                          QStringLiteral("A"), 3, 5, 3, QString());
                      setStatus(QStringLiteral(
                                    "SRC-05: TileJSON %1（%2 级）；Zoomify 层级 %3；IIIF %4；Bing quadkey=%5")
                                    .arg(info.valid ? QStringLiteral("有效")
                                                    : QStringLiteral("无效"))
                                    .arg(info.maxzoom)
                                    .arg(zoom.zoomLevels())
                                    .arg(iiif.left(44))
                                    .arg(source::BingMaps::quadkey(3, 5, 3)));
                      Q_UNUSED(info2);
                      Q_UNUSED(bing);
                  },
                  QStringLiteral("点击解析 TileJSON、Zoomify 层级、IIIF 瓦片 URL 与 Bing quadkey，"
                                 "结果见状态栏；纯接口演示无需退出。"));

    addDemoButton(s, QStringLiteral("SRC-05"), QStringLiteral("PMTiles 头解析"),
                  QStringLiteral("PmTilesReader::parseHeader / tileId 解析 PMTiles v3 头信息"),
                  [this]() {
                      using namespace maplite;
                      const QByteArray header = minimalPmTilesHeader();
                      const auto h = source::PmTilesReader::parseHeader(header);
                      const quint64 id = source::PmTilesReader::tileId(1, 0, 0);
                      setStatus(QStringLiteral(
                                    "SRC-05: PMTiles 头%1，version=%2，zoom %3..%4，tileId(1/0/0)=%5")
                                    .arg(h.valid ? QStringLiteral("有效")
                                                 : QStringLiteral("无效"))
                                    .arg(h.version)
                                    .arg(h.minZoom)
                                    .arg(h.maxZoom)
                                    .arg(id));
                  },
                  QStringLiteral("点击解析内置最小 PMTiles v3 头信息并计算 tileId(1/0/0)，"
                                 "结果见状态栏；纯接口演示无需退出。"));

    // REQ-SRC-06 WFS
    addDemoButton(s, QStringLiteral("SRC-06"), QStringLiteral("WFS 请求与要素解析"),
                  QStringLiteral("WfsSource::getFeatureUrl + parseGeoJson 解析并添加到矢量源"),
                  [this]() {
                      using namespace maplite;
                      const Extent bbox(mapWidget_->centerLon() - 0.1,
                                        mapWidget_->centerLat() - 0.1,
                                        mapWidget_->centerLon() + 0.1,
                                        mapWidget_->centerLat() + 0.1);
                      const QString url = source::WfsSource::getFeatureUrl(
                          QStringLiteral("https://wfs.example/ows"), QStringLiteral("demo:roads"),
                          QStringLiteral("2.0.0"), &bbox, QStringLiteral("EPSG:4326"), 100, 0);
                      const QByteArray geo = QByteArrayLiteral(
                          "{\"type\":\"FeatureCollection\",\"features\":[{\"type\":\"Feature\","
                          "\"properties\":{\"name\":\"WFS示例\"},\"geometry\":{\"type\":\"Point\","
                          "\"coordinates\":[116.4,39.9]}}]}");
                      auto feats = source::WfsSource::parseGeoJson(
                          geo, QStringLiteral("EPSG:4326"),
                          mapWidget_->map()->view()->projectionCode());
                      removeDemoFeatures(QStringLiteral("SRC-06"));
                      for (const auto& f : feats) {
                          if (f) {
                              f->properties().insert(QStringLiteral("example"),
                                                     QStringLiteral("SRC-06"));
                          }
                      }
                      mapWidget_->demoVectorSource()->addFeatures(feats);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                                    "SRC-06: WFS GetFeature URL 已生成（%1），解析示例要素 %2 条")
                                    .arg(url.left(48))
                                    .arg(feats.size()));
                  },
                  QStringLiteral("点击生成 WFS GetFeature URL 并解析示例 GeoJSON 响应，"
                                 "将要素加入矢量数据源；退出演示移除新增的 WFS 示例要素。"),
                  [this]() { removeDemoFeatures(QStringLiteral("SRC-06")); });

    // REQ-SRC-07 UTFGrid
    addDemoButton(s, QStringLiteral("SRC-07"), QStringLiteral("UTFGrid 属性查询"),
                  QStringLiteral("UtfGrid::parse + queryAtPixel 从瓦片网格查询要素属性"),
                  [this]() {
                      using namespace maplite;
                      const auto grid = source::UtfGrid::parse(
                          QByteArrayLiteral(
                              "{\"cols\":2,\"rows\":2,\"grid\":\" ! !\",\"keys\":[\"\",\"road\"],"
                              "\"data\":{\"road\":{\"name\":\"Main St\",\"lanes\":4}}}"),
                          256);
                      const QVariantMap attr = grid.queryAtPixel(192, 32);
                      setStatus(QStringLiteral("SRC-07: UTFGrid 命中 %1，属性 name=%2 lanes=%3")
                                    .arg(attr.isEmpty() ? QStringLiteral("无")
                                                        : QStringLiteral("road"))
                                    .arg(attr.value(QStringLiteral("name")).toString())
                                    .arg(attr.value(QStringLiteral("lanes")).toInt()));
                  },
                  QStringLiteral("点击解析示例 UTFGrid 并查询像素 (192,32) 命中属性，"
                                 "结果见状态栏；纯接口演示无需退出。"));

    // 离线目录 / MBTiles 扩展能力
    addDemoButton(s, QStringLiteral("SRC-OFFLINE"), QStringLiteral("离线目录与 MBTiles 数据源"),
                  QStringLiteral("OfflineDirectoryTileSource 读取 + MBTilesTileSource 读写校验"),
                  [this]() {
                      using namespace maplite;
                      source::OfflineDirectoryTileSource dir;
                      const bool okDir = dir.open(demoAssetPath(QStringLiteral("tiles")));
                      const QImage dirImg = dir.getTile(TileCoord{0, 0, 0});
                      source::MBTilesTileSource mb;
                      const bool okMb = mb.open(
                          demoAssetPath(QStringLiteral("tiles/demo_raster.mbtiles")));
                      const QImage mbImg = mb.getRasterTile(TileCoord{0, 0, 0});
                      QTemporaryDir tmp;
                      const QString outPath = tmp.path() + QStringLiteral("/created.mbtiles");
                      QImage tileImg(256, 256, QImage::Format_ARGB32);
                      tileImg.fill(QColor(30, 136, 229));
                      const bool created = source::MBTilesTileSource::createRasterMbtiles(
                          outPath, {{QStringLiteral("name"), QStringLiteral("demo-created")}},
                          {{TileCoord{0, 0, 0}, tileImg}});
                      source::MBTilesTileSource createdMb;
                      const bool reopened = created && createdMb.open(outPath);
                      const QImage createdTile = reopened
                          ? createdMb.getRasterTile(TileCoord{0, 0, 0})
                          : QImage();
                      setStatus(QStringLiteral(
                                    "SRC-OFFLINE: 离线目录%1(%2x%3)；MBTiles 读取%4(%5x%6)；写入/重开%7(%8x%9)")
                                    .arg(okDir ? QStringLiteral("成功") : QStringLiteral("失败"))
                                    .arg(dirImg.width())
                                    .arg(dirImg.height())
                                    .arg(okMb ? QStringLiteral("成功") : QStringLiteral("失败"))
                                    .arg(mbImg.width())
                                    .arg(mbImg.height())
                                    .arg(created ? QStringLiteral("成功") : QStringLiteral("失败"))
                                    .arg(createdTile.width())
                                    .arg(createdTile.height()));
                  },
                  QStringLiteral("点击读取离线瓦片目录与 MBTiles 示例库，并在临时目录创建/重开 MBTiles 校验结果，"
                                 "详见状态栏；临时文件自动清理，无需退出。"));
}

void MainWindow::addRasterDemos()
{
    using namespace maplite;
    DemoSection* s = addSection(QStringLiteral("栅格与影像"));

    // REQ-RAS-01 影像图层
    addDemoButton(s, QStringLiteral("RAS-01"), QStringLiteral("影像图层（整幅配准与重投影）"),
                  QStringLiteral("addImageLayer 将 EPSG:4326 整幅影像重投影并叠加到地图"),
                  [this]() {
                      QImage img(128, 128, QImage::Format_ARGB32);
                      for (int y = 0; y < 128; ++y) {
                          for (int x = 0; x < 128; ++x) {
                              img.setPixelColor(x, y, QColor(x * 2, y * 2, 180, 170));
                          }
                      }
                      const double lon = mapWidget_->centerLon();
                      const double lat = mapWidget_->centerLat();
                      const Extent ext(lon - 0.05, lat - 0.04, lon + 0.05, lat + 0.04);
                      const QString id = mapWidget_->addImageLayer(
                          img, ext, QStringLiteral("EPSG:4326"), 0.85,
                          QStringLiteral("example-image"));
                      refreshLayerPanel();
                      setStatus(id.isEmpty()
                                    ? QStringLiteral("RAS-01: 影像图层添加失败")
                                    : QStringLiteral(
                                          "RAS-01: 已添加 EPSG:4326 整幅影像图层（自动重投影）"));
                  },
                  QStringLiteral("点击以当前中心为基准添加一幅 EPSG:4326 渐变测试影像并自动重投影叠加；"
                                 "可在右侧调整透明度，退出演示移除该影像图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-image")); });

    // REQ-RAS-02 数据模型 / 数据瓦片 / 像元查询
    addDemoButton(s, QStringLiteral("RAS-02"), QStringLiteral("数据瓦片与像元查询"),
                  QStringLiteral("DataTile 合成高程栅格，sample 查询像元并转影像图层"),
                  [this]() {
                      using namespace maplite;
                      const double lon = mapWidget_->centerLon();
                      const double lat = mapWidget_->centerLat();
                      style::DataTile tile;
                      tile.width = 64;
                      tile.height = 64;
                      tile.bands = 1;
                      tile.extent = Extent(lon - 0.4, lat - 0.3, lon + 0.4, lat + 0.3);
                      tile.projection = QStringLiteral("EPSG:4326");
                      tile.values.resize(tile.width * tile.height);
                      for (int y = 0; y < tile.height; ++y) {
                          for (int x = 0; x < tile.width; ++x) {
                              const double fx = (x - 32) / 12.0;
                              const double fy = (y - 32) / 12.0;
                              const double v =
                                  1800.0 * std::exp(-(fx * fx + fy * fy))
                                  + 300.0 * std::exp(-((x - 18) * (x - 18)
                                                       + (y - 40) * (y - 40)) / 60.0);
                              tile.setAt(0, x, y, static_cast<float>(v));
                          }
                      }
                      float sampled = 0.0f;
                      const Coordinate query(lon + 0.1, lat + 0.05);
                      const bool ok = tile.sample(query, 0, &sampled);
                      const QImage img = tile.toImage();
                      mapWidget_->addImageLayer(img, tile.extent, QStringLiteral("EPSG:4326"),
                                                0.85, QStringLiteral("example-datatile"));
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                                    "RAS-02: DataTile 64×64，像元查询(%1, %2)=%3 m（%4）；已转影像图层")
                                    .arg(query.x, 0, 'f', 4)
                                    .arg(query.y, 0, 'f', 4)
                                    .arg(sampled, 0, 'f', 1)
                                    .arg(ok ? QStringLiteral("有效")
                                            : QStringLiteral("越界")));
                  },
                  QStringLiteral("点击合成 64×64 高斯高程 DataTile，查询中心偏移像元值并转为影像图层叠加，"
                                 "结果见状态栏；退出演示移除该影像图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-datatile")); });

    // REQ-RAS-03 栅格样式
    addDemoButton(s, QStringLiteral("RAS-03"), QStringLiteral("栅格样式（色带/拉伸/亮度对比度）"),
                  QStringLiteral("RasterStyle 色带映射 + 最小最大拉伸 + 亮度/对比度/Gamma"),
                  [this]() {
                      using namespace maplite;
                      QImage gray(96, 96, QImage::Format_ARGB32);
                      QVector<float> values;
                      values.reserve(96 * 96);
                      for (int y = 0; y < 96; ++y) {
                          for (int x = 0; x < 96; ++x) {
                              const double fx = (x - 48) / 22.0;
                              const double fy = (y - 48) / 22.0;
                              const double n =
                                  0.5 * std::sin(fx * 2.2) * std::cos(fy * 1.8)
                                  + 0.5 * std::exp(-(fx * fx + fy * fy) * 2.0);
                              const int v = std::clamp(
                                  static_cast<int>((n + 0.6) * 210.0), 0, 255);
                              gray.setPixelColor(x, y, QColor(v, v, v));
                              values.append(static_cast<float>(v));
                          }
                      }
                      const auto stats = style::RasterStyle::computeStats(values, 2.0);
                      style::RasterStyle rs;
                      rs.setStretchMode(style::RasterStyle::StretchMode::MinMax);
                      rs.setMinMax(stats.percentileLow, stats.percentileHigh);
                      rs.setColorRamp({{0.0, QColor(20, 60, 140)},
                                       {128.0, QColor(58, 180, 110)},
                                       {255.0, QColor(245, 220, 110)}});
                      rs.setBrightness(0.1);
                      rs.setContrast(0.25);
                      rs.setGamma(1.15);
                      const QImage colored = rs.apply(gray);
                      const double lon = mapWidget_->centerLon();
                      const double lat = mapWidget_->centerLat();
                      const Extent ext(lon - 0.2, lat - 0.15, lon + 0.2, lat + 0.15);
                      mapWidget_->addImageLayer(colored, ext, QStringLiteral("EPSG:4326"), 0.9,
                                                QStringLiteral("example-rasterstyle"));
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                                    "RAS-03: 色带映射 + 亮度0.10/对比度0.25/Gamma1.15；min=%1 max=%2 mean=%3")
                                    .arg(stats.min, 0, 'f', 1)
                                    .arg(stats.max, 0, 'f', 1)
                                    .arg(stats.mean, 0, 'f', 1));
                  },
                  QStringLiteral("点击生成灰度测试栅格，应用色带映射、MinMax 拉伸、亮度/对比度/Gamma 后叠加为影像层，"
                                 "统计值见状态栏；退出演示移除该影像图层。"),
                  [this]() { removeExampleLayer(QStringLiteral("example-rasterstyle")); });

    // REQ-RAS-04 时序影像
    addDemoButton(s, QStringLiteral("RAS-04"), QStringLiteral("STAC/Sentinel Hub/时序影像"),
                  QStringLiteral("StacClient::searchUrl + SentinelHubClient 请求体 + datedUrl/mosaic"),
                  [this]() {
                      using namespace maplite;
                      const QString search = source::StacClient::searchUrl(
                          QStringLiteral("https://stac.example/v1/"), Extent(100, 20, 110, 30),
                          QStringLiteral("2026-01-01T00:00:00Z"),
                          QStringLiteral("2026-01-31T23:59:59Z"),
                          {QStringLiteral("sentinel-2-l2a")}, 5);
                      const QByteArray body = source::SentinelHubClient::buildProcessBody(
                          Extent(100, 20, 110, 30), 512, 512,
                          QStringLiteral("//VERSION=3\nreturn [0];"),
                          QStringLiteral("2026-01-01"), QStringLiteral("2026-01-31"));
                      const QString dated = source::TimeSeriesImagery::datedUrl(
                          QStringLiteral("https://tiles.example/{z}/{x}/{y}.png?date={date}"),
                          TileCoord{2, 1, 1}, QDate(2026, 1, 15));
                      QImage a(2, 2, QImage::Format_ARGB32);
                      QImage b(2, 2, QImage::Format_ARGB32);
                      a.fill(QColor(100, 0, 0));
                      b.fill(QColor(200, 0, 0));
                      const QImage avg = source::TimeSeriesImagery::mosaic(
                          {{QDateTime(QDate(2026, 1, 1), QTime(0, 0)), a},
                           {QDateTime(QDate(2026, 2, 1), QTime(0, 0)), b}},
                          source::TimeSeriesImagery::MosaicMode::Average);
                      setStatus(QStringLiteral(
                                    "RAS-04: STAC URL(%1)；Sentinel 请求体 %2 字节；按日期瓦片 %3；均值合成 R=%4")
                                    .arg(search.left(36))
                                    .arg(body.size())
                                    .arg(dated)
                                    .arg(avg.pixelColor(0, 0).red()));
                  },
                  QStringLiteral("点击构造 STAC 搜索 URL、Sentinel Hub 处理请求体、按日期瓦片 URL 并做时序均值合成，"
                                 "结果见状态栏；纯接口演示无需退出。"));

    // REQ-RAS-05 GeoZarr
    addDemoButton(s, QStringLiteral("RAS-05"), QStringLiteral("GeoZarr 数组读取"),
                  QStringLiteral("ZarrArray::open + valueAt/slice/toDataTile 读取本地 Zarr v2 数据"),
                  [this]() {
                      using namespace maplite;
                      QTemporaryDir dir;
                      QDir().mkpath(dir.path());
                      QFile za(dir.path() + QStringLiteral("/.zarray"));
                      if (za.open(QIODevice::WriteOnly)) {
                          za.write(R"({"zarr_format":2,"shape":[2,2],"chunks":[2,2],"dtype":"<f4","compressor":null,"fill_value":0,"order":"C"})");
                          za.close();
                      }
                      QFile chunk(dir.path() + QStringLiteral("/0.0"));
                      if (chunk.open(QIODevice::WriteOnly)) {
                          QByteArray raw(16, '\0');
                          for (int i = 0; i < 4; ++i) {
                              const float f = static_cast<float>(i + 1);
                              std::memcpy(raw.data() + i * 4, &f, 4);
                          }
                          chunk.write(raw);
                          chunk.close();
                      }
                      const auto arr = source::ZarrArray::open(dir.path());
                      double v = 0.0;
                      const bool valueOk = arr.valueAt({1, 1}, &v);
                      QVector<int> sliceShape;
                      const QVector<double> row = arr.slice(0, 1, &sliceShape);
                      const style::DataTile dt = arr.toDataTile();
                      setStatus(QStringLiteral(
                                    "RAS-05: Zarr 2×2 读取%1，value(1,1)=%2，slice 行 %3 个，DataTile %4×%5")
                                    .arg(arr.isValid() && valueOk ? QStringLiteral("成功")
                                                                   : QStringLiteral("失败"))
                                    .arg(v)
                                    .arg(row.size())
                                    .arg(dt.width)
                                    .arg(dt.height));
                  },
                  QStringLiteral("点击在临时目录写入 2×2 Zarr v2 数组，并验证 valueAt / slice / toDataTile 读取，"
                                 "结果见状态栏；临时文件自动清理，无需退出。"));

    // REQ-RAS-06 栅格运算
    addDemoButton(s, QStringLiteral("RAS-06"), QStringLiteral("栅格运算/分形/等高线"),
                  QStringLiteral("RasterOps 分形/滤波/区域生长/等高线并转为矢量要素"),
                  [this]() {
                      using namespace maplite;
                      const auto frac = style::RasterOps::fractal(32, 32, 7, 0.55, 4);
                      const auto blur = style::RasterOps::filter(frac, QStringLiteral("boxblur"), 1.0);
                      const auto lines = style::RasterOps::contours(frac, 0.12);
                      style::DataTile maskTile;
                      maskTile.width = 4;
                      maskTile.height = 4;
                      maskTile.bands = 1;
                      maskTile.extent = Extent(0, 0, 4, 4);
                      maskTile.values.resize(16);
                      for (int i = 0; i < 16; ++i) {
                          maskTile.values[i] = (i == 5 || i == 6 || i == 9 || i == 10) ? 10.0f : 0.0f;
                      }
                      const auto mask = style::RasterOps::regionGrow(maskTile, 1, 1, 0.5);
                      int grown = 0;
                      for (quint8 m : mask) {
                          grown += m ? 1 : 0;
                      }
                      const Coordinate c = mapWidget_->map()->view()->center();
                      const double half = mapWidget_->map()->view()->resolution() * 150.0;
                      QVector<std::shared_ptr<Feature>> feats;
                      int idx = 0;
                      for (const auto& seg : lines) {
                          if (seg.size() < 2) {
                              continue;
                          }
                          QVector<Coordinate> coords;
                          for (const auto& p : seg) {
                              coords.append(Coordinate(c.x + (p.x - 16.0) / 16.0 * half,
                                                       c.y + (p.y - 16.0) / 16.0 * half));
                          }
                          auto f = std::make_shared<Feature>(
                              QStringLiteral("contour-%1").arg(++idx),
                              std::make_shared<geom::LineString>(coords));
                          f->properties().insert(QStringLiteral("example"),
                                                 QStringLiteral("RAS-06"));
                          feats.append(f);
                      }
                      removeDemoFeatures(QStringLiteral("RAS-06"));
                      mapWidget_->demoVectorSource()->addFeatures(feats);
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                                    "RAS-06: 分形栅格 + 模糊滤波%1 + 区域生长 %2 像元 + 等高线 %3 条")
                                    .arg(blur.isValid() ? QStringLiteral("有效")
                                                        : QStringLiteral("无效"))
                                    .arg(grown)
                                    .arg(feats.size()));
                      mapWidget_->update();
                  },
                  QStringLiteral("点击计算分形栅格、boxblur 滤波与区域生长，提取等高线并转为矢量要素叠加到地图，"
                                 "结果见状态栏；退出演示移除新增的等高线要素。"),
                  [this]() { removeDemoFeatures(QStringLiteral("RAS-06")); });

    // REQ-RAS-07 山体阴影 / 海平面
    addDemoButton(s, QStringLiteral("RAS-07"), QStringLiteral("山体阴影与海平面模拟"),
                  QStringLiteral("RasterStyle::hillshade + flood 生成影像图层叠加"),
                  [this]() {
                      using namespace maplite;
                      style::DataTile dem;
                      dem.width = 64;
                      dem.height = 64;
                      dem.bands = 1;
                      dem.extent = Extent(-180, -90, 180, 90);
                      dem.values.resize(64 * 64);
                      for (int y = 0; y < 64; ++y) {
                          for (int x = 0; x < 64; ++x) {
                              const double fx = (x - 32) / 14.0;
                              const double fy = (y - 32) / 14.0;
                              dem.setAt(0, x, y,
                                        static_cast<float>(
                                            1200.0 * std::exp(-(fx * fx + fy * fy))));
                          }
                      }
                      const QImage hill =
                          style::RasterStyle::hillshade(dem, 315.0, 45.0, 1.0);
                      const QImage flood = style::RasterStyle::flood(
                          dem, 300.0, QColor(30, 120, 220, 230), true);
                      const double lon = mapWidget_->centerLon();
                      const double lat = mapWidget_->centerLat();
                      const Extent ext(lon - 0.6, lat - 0.4, lon + 0.6, lat + 0.4);
                      mapWidget_->addImageLayer(hill, ext, QStringLiteral("EPSG:4326"), 0.8,
                                                QStringLiteral("example-hillshade"));
                      mapWidget_->addImageLayer(flood, ext, QStringLiteral("EPSG:4326"), 0.6,
                                                QStringLiteral("example-flood"));
                      refreshLayerPanel();
                      setStatus(QStringLiteral(
                          "RAS-07: 已添加山体阴影与海平面淹没模拟影像图层"));
                  },
                  QStringLiteral("点击生成 64×64 高斯山体，分别应用 hillshade 山体阴影与 300m 水位淹没模拟并叠加为影像层；"
                                 "可在右侧调整透明度，退出演示移除这两个影像图层。"),
                  [this]() {
                      removeExampleLayer(QStringLiteral("example-hillshade"));
                      removeExampleLayer(QStringLiteral("example-flood"));
                  });
}
