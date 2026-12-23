#include "maplite/qt/MapControls.h"

#include "maplite/core/View.h"
#include "maplite/qt/QtCompat.h"

#include "maplite/core/Extent.h"

#include <QBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPixmap>
#include <QPainter>
#include <QPen>
#include <QSlider>
#include <QToolButton>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace qt {

// ---------------------------------------------------------------------------
// ScaleLineWidget
// ---------------------------------------------------------------------------

ScaleLineWidget::ScaleLineWidget(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setAutoFillBackground(false);
    setAttribute(Qt::WA_TransparentForMouseEvents, true);
    setAccessibleName(QStringLiteral("比例尺"));
    setToolTip(QStringLiteral("比例尺"));
    setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
}

void ScaleLineWidget::setView(const View* view)
{
    view_ = view;
    refresh();
}

void ScaleLineWidget::setUnits(ScaleLineUnits units)
{
    calc_.setUnits(units);
    refresh();
}

void ScaleLineWidget::refresh()
{
    ScaleLineResult next;
    if (view_) {
        next = calc_.compute(*view_);
    }
    const bool changed = std::abs(next.widthPx - result_.widthPx) > 1e-6
        || next.label != result_.label || next.suffix != result_.suffix;
    result_ = next;
    if (changed) {
        updateGeometry();
    }
    update();
}

QSize ScaleLineWidget::sizeHint() const
{
    const int w = std::max(80, static_cast<int>(std::ceil(result_.widthPx)) + 24);
    return QSize(w, 30);
}

void ScaleLineWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    if (!(result_.widthPx > 1.0)) {
        return;
    }
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    const double x = 4.0;
    const double y = height() - 8.0;
    p.setPen(QPen(QColor(20, 20, 20, 220), 2.0));
    p.drawLine(QPointF(x, y), QPointF(x + result_.widthPx, y));
    p.drawLine(QPointF(x, y - 5.0), QPointF(x, y + 3.0));
    p.drawLine(QPointF(x + result_.widthPx, y - 5.0),
               QPointF(x + result_.widthPx, y + 3.0));
    p.drawText(QPointF(x, y - 8.0), result_.label);
}

// ---------------------------------------------------------------------------
// ZoomSliderWidget
// ---------------------------------------------------------------------------

ZoomSliderWidget::ZoomSliderWidget(Qt::Orientation orientation, bool showButtons,
                                   QWidget* parent)
    : QWidget(parent)
    , orientation_(orientation)
{
    setObjectName(QStringLiteral("zoomSlider"));
    setAttribute(Qt::WA_TranslucentBackground, true);
    setToolTip(QStringLiteral("缩放"));
    setAccessibleName(QStringLiteral("缩放滑块"));

    slider_ = new QSlider(orientation_, this);
    slider_->setRange(0, 1000);
    slider_->setSingleStep(25);
    slider_->setPageStep(100);
    slider_->setAccessibleName(QStringLiteral("地图缩放级别"));
    slider_->setToolTip(QStringLiteral("拖动调整缩放级别"));

    zoomIn_ = new QToolButton(this);
    zoomOut_ = new QToolButton(this);
    zoomIn_->setAutoRaise(true);
    zoomOut_->setAutoRaise(true);
    zoomIn_->setToolTip(QStringLiteral("放大"));
    zoomOut_->setToolTip(QStringLiteral("缩小"));
    zoomIn_->setAccessibleName(QStringLiteral("放大"));
    zoomOut_->setAccessibleName(QStringLiteral("缩小"));
    updateButtonTexts();
    setButtonsVisible(showButtons);

    if (orientation == Qt::Horizontal) {
        auto* layout = new QHBoxLayout(this);
        layout->setContentsMargins(2, 2, 2, 2);
        layout->setSpacing(2);
        layout->addWidget(zoomOut_);
        layout->addWidget(slider_);
        layout->addWidget(zoomIn_);
    } else {
        auto* layout = new QVBoxLayout(this);
        layout->setContentsMargins(2, 2, 2, 2);
        layout->setSpacing(2);
        layout->addWidget(zoomIn_);
        layout->addWidget(slider_);
        layout->addWidget(zoomOut_);
    }

    connect(slider_, &QSlider::valueChanged, this, &ZoomSliderWidget::onSliderValueChanged);
    connect(zoomIn_, &QToolButton::clicked, this, &ZoomSliderWidget::onZoomInClicked);
    connect(zoomOut_, &QToolButton::clicked, this, &ZoomSliderWidget::onZoomOutClicked);

    if (orientation_ == Qt::Horizontal) {
        slider_->setFixedWidth(140);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    } else {
        slider_->setFixedHeight(140);
        setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
    }
}

void ZoomSliderWidget::updateButtonTexts()
{
    if (orientation_ == Qt::Vertical) {
        zoomIn_->setText(QStringLiteral("+"));
        zoomOut_->setText(QStringLiteral("-"));
    } else {
        zoomIn_->setText(QStringLiteral("+"));
        zoomOut_->setText(QStringLiteral("-"));
    }
}

void ZoomSliderWidget::setZoomRange(double minZoom, double maxZoom)
{
    if (!std::isfinite(minZoom) || !std::isfinite(maxZoom)) {
        return;
    }
    if (minZoom > maxZoom) {
        std::swap(minZoom, maxZoom);
    }
    minZoom_ = minZoom;
    maxZoom_ = maxZoom;
    const bool wasUpdating = updating_;
    updating_ = true;
    slider_->setValue(zoomToSliderValue(zoom_));
    updating_ = wasUpdating;
}

void ZoomSliderWidget::setZoom(double zoom)
{
    if (!std::isfinite(zoom)) {
        return;
    }
    const double clamped = std::clamp(zoom, minZoom_, maxZoom_);
    if (std::abs(clamped - zoom_) < 1e-12) {
        return;
    }
    zoom_ = clamped;
    const bool wasUpdating = updating_;
    updating_ = true;
    slider_->setValue(zoomToSliderValue(zoom_));
    updating_ = wasUpdating;
}

int ZoomSliderWidget::zoomToSliderValue(double zoom) const
{
    const double span = std::max(1e-9, maxZoom_ - minZoom_);
    const double t = std::clamp((zoom - minZoom_) / span, 0.0, 1.0);
    return static_cast<int>(std::lround(t * 1000.0));
}

double ZoomSliderWidget::sliderValueToZoom(int value) const
{
    const double t = std::clamp(static_cast<double>(value) / 1000.0, 0.0, 1.0);
    return minZoom_ + t * (maxZoom_ - minZoom_);
}

void ZoomSliderWidget::onSliderValueChanged(int value)
{
    if (updating_) {
        return;
    }
    const double next = sliderValueToZoom(value);
    if (std::abs(next - zoom_) < 1e-9) {
        return;
    }
    zoom_ = next;
    emit zoomRequested(zoom_);
}

void ZoomSliderWidget::onZoomInClicked()
{
    const double step = std::max(0.25, (maxZoom_ - minZoom_) / 25.0);
    const double next = std::clamp(zoom_ + step, minZoom_, maxZoom_);
    if (next > zoom_ + 1e-9) {
        setZoom(next);
        emit zoomRequested(zoom_);
    }
}

void ZoomSliderWidget::onZoomOutClicked()
{
    const double step = std::max(0.25, (maxZoom_ - minZoom_) / 25.0);
    const double next = std::clamp(zoom_ - step, minZoom_, maxZoom_);
    if (next < zoom_ - 1e-9) {
        setZoom(next);
        emit zoomRequested(zoom_);
    }
}

void ZoomSliderWidget::setButtonsVisible(bool visible)
{
    zoomIn_->setVisible(visible);
    zoomOut_->setVisible(visible);
    updateGeometry();
}

QSize ZoomSliderWidget::sizeHint() const
{
    if (orientation_ == Qt::Vertical) {
        return QSize(36, 190);
    }
    return QSize(200, 34);
}


// ---------------------------------------------------------------------------
// RotateControlWidget (REQ-UI-02)
// ---------------------------------------------------------------------------

RotateControlWidget::RotateControlWidget(QWidget* parent)
    : QWidget(parent)
{
    setFixedSize(44, 44);
    setToolTip(QStringLiteral("旋转/复位（点击复位旋转与俯仰）"));
    setAccessibleName(QStringLiteral("复位旋转"));
    setCursor(Qt::PointingHandCursor);
}

void RotateControlWidget::updateFromView(const View& view)
{
    const double deg = view.rotation() * 180.0 / 3.14159265358979323846;
    if (std::abs(deg - rotationDeg_) < 1e-6 && std::abs(view.pitch() - pitchDeg_) < 1e-6) {
        return;
    }
    rotationDeg_ = deg;
    pitchDeg_ = view.pitch();
    setToolTip(QStringLiteral("旋转 %1° / 俯仰 %2°（点击复位）")
                   .arg(rotationDeg_, 0, 'f', 1).arg(pitchDeg_, 0, 'f', 1));
    update();
}

void RotateControlWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setPen(QPen(QColor(255, 255, 255, 220), 1.0));
    p.setBrush(QColor(28, 40, 58, 200));
    p.drawEllipse(rect().adjusted(2, 2, -2, -2));
    p.save();
    p.translate(width() * 0.5, height() * 0.5);
    p.rotate(-rotationDeg_);
    QPolygonF needle;
    needle << QPointF(0, -13) << QPointF(4, 4) << QPointF(0, 0) << QPointF(-4, 4);
    p.setPen(Qt::NoPen);
    p.setBrush(rotationDeg_ == 0.0 && pitchDeg_ == 0.0 ? QColor(239, 83, 80)
                                                       : QColor(255, 193, 7));
    p.drawPolygon(needle);
    p.restore();
}

void RotateControlWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        emit resetRequested();
    }
    QWidget::mouseReleaseEvent(event);
}

// ---------------------------------------------------------------------------
// MousePositionWidget
// ---------------------------------------------------------------------------

MousePositionWidget::MousePositionWidget(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setToolTip(QStringLiteral("鼠标经纬度坐标"));
    setAccessibleName(QStringLiteral("鼠标坐标"));
    setMinimumWidth(190);
}

void MousePositionWidget::setCoordinate(double lon, double lat, double elev)
{
    if (!std::isfinite(lon) || !std::isfinite(lat)) {
        return;
    }
    lon_ = lon;
    lat_ = lat;
    elev_ = elev;
    update();
}

QString MousePositionWidget::text() const
{
    return QStringLiteral("Lon %1  Lat %2  Elev %3 m")
        .arg(lon_, 0, 'f', 5).arg(lat_, 0, 'f', 5).arg(elev_, 0, 'f', 1);
}

QSize MousePositionWidget::sizeHint() const
{
    return QSize(210, 24);
}

void MousePositionWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setPen(QColor(245, 248, 252));
    QFont f = font();
    f.setPointSizeF(9.5);
    p.setFont(f);
    const QRectF bg(0, 0, width(), height());
    p.fillRect(bg, QColor(20, 30, 46, 180));
    p.drawText(bg.adjusted(6, 0, -6, 0), Qt::AlignVCenter | Qt::AlignLeft, text());
}

// ---------------------------------------------------------------------------
// AttributionWidget
// ---------------------------------------------------------------------------

AttributionWidget::AttributionWidget(QWidget* parent)
    : QWidget(parent)
{
    auto* layout = new QHBoxLayout(this);
    layout->setContentsMargins(4, 2, 4, 2);
    layout->setSpacing(4);
    toggle_ = new QToolButton(this);
    toggle_->setAutoRaise(true);
    toggle_->setText(QStringLiteral("ⓘ"));
    toggle_->setToolTip(QStringLiteral("版权信息"));
    toggle_->setAccessibleName(QStringLiteral("版权信息展开/折叠"));
    label_ = new QLabel(this);
    label_->setTextFormat(Qt::PlainText);
    label_->setStyleSheet(QStringLiteral("color:#eef3fa; background:rgba(20,30,46,180); padding:2px 6px;"));
    layout->addWidget(label_);
    layout->addWidget(toggle_);
    connect(toggle_, &QToolButton::clicked, this, [this]() { toggleExpanded(); });
    refresh();
}

void AttributionWidget::addAttribution(const QString& text)
{
    const QString t = text.trimmed();
    if (t.isEmpty() || items_.contains(t)) {
        return;
    }
    items_.append(t);
    refresh();
}

void AttributionWidget::removeAttribution(const QString& text)
{
    if (items_.removeAll(text) > 0) {
        refresh();
    }
}

void AttributionWidget::clearAttributions()
{
    items_.clear();
    refresh();
}

QStringList AttributionWidget::attributions() const
{
    return items_;
}

void AttributionWidget::setAutoCollapse(bool enabled)
{
    autoCollapse_ = enabled;
    if (!autoCollapse_) {
        setExpanded(true);
    }
    refresh();
}

void AttributionWidget::setExpanded(bool expanded)
{
    if (expanded_ == expanded && !autoCollapse_) {
        return;
    }
    expanded_ = expanded;
    emit expandedChanged(expanded_);
    refresh();
}

void AttributionWidget::toggleExpanded()
{
    expanded_ = !expanded_;
    emit expandedChanged(expanded_);
    refresh();
}

void AttributionWidget::refresh()
{
    const bool showText = !autoCollapse_ || expanded_;
    if (items_.isEmpty()) {
        label_->clear();
        label_->setVisible(false);
        toggle_->setVisible(false);
    } else {
        toggle_->setVisible(autoCollapse_);
        label_->setVisible(showText);
        if (showText) {
            label_->setText(items_.join(QStringLiteral(" | ")));
        }
    }
    if (layout()) {
        layout()->activate();
    }
    setVisible(!items_.isEmpty());
    updateGeometry();
}

// ---------------------------------------------------------------------------
// LegendWidget
// ---------------------------------------------------------------------------

LegendWidget::LegendWidget(QWidget* parent)
    : QWidget(parent)
{
    setAttribute(Qt::WA_TranslucentBackground, true);
    setToolTip(QStringLiteral("图例（点击折叠/展开）"));
    setAccessibleName(QStringLiteral("图例"));
}

void LegendWidget::setImage(const QImage& image)
{
    image_ = image;
    updateGeometry();
    update();
}

void LegendWidget::setEntries(const QVector<Entry>& entries)
{
    entries_ = entries;
    updateGeometry();
    update();
}

void LegendWidget::setTitle(const QString& title)
{
    title_ = title;
    updateGeometry();
    update();
}

void LegendWidget::setCollapsed(bool collapsed)
{
    collapsed_ = collapsed;
    updateGeometry();
    update();
}

QSize LegendWidget::sizeHint() const
{
    if (collapsed_) {
        return QSize(120, 26);
    }
    int w = 120;
    int h = title_.isEmpty() ? 8 : 28;
    if (!image_.isNull()) {
        w = std::max(w, image_.width() + 16);
        h += image_.height() + 8;
    }
    for (const Entry& e : entries_) {
        h += 22;
        w = std::max(w, 40 + static_cast<int>(e.label.size()) * 8);
    }
    return QSize(w + 16, h + 8);
}

void LegendWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), QColor(20, 30, 46, 190));
    p.setPen(QColor(240, 245, 250));
    p.drawRect(rect().adjusted(0, 0, -1, -1));
    int y = 6;
    p.drawText(QRect(8, y, width() - 16, 20), Qt::AlignVCenter | Qt::AlignLeft,
               title_.isEmpty() ? QStringLiteral("图例") : title_);
    y += 24;
    if (collapsed_) {
        return;
    }
    if (!image_.isNull()) {
        p.drawImage(8, y, image_);
        y += image_.height() + 6;
    }
    for (const Entry& e : entries_) {
        p.fillRect(QRect(10, y + 4, 12, 12), e.color);
        p.drawText(QRect(28, y, width() - 36, 20), Qt::AlignVCenter | Qt::AlignLeft, e.label);
        y += 22;
    }
}

void LegendWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton) {
        collapsed_ = !collapsed_;
        updateGeometry();
        update();
    }
    QWidget::mouseReleaseEvent(event);
}

// ---------------------------------------------------------------------------
// OverviewMapWidget
// ---------------------------------------------------------------------------

OverviewMapWidget::OverviewMapWidget(QWidget* parent)
    : QWidget(parent)
{
    setFixedSize(180, 120);
    setToolTip(QStringLiteral("鹰眼图：显示当前视图范围，点击跳转"));
    setAccessibleName(QStringLiteral("鹰眼图"));
}

void OverviewMapWidget::setWorldExtent(const Extent& extent)
{
    if (extent.isValid()) {
        worldExtent_ = extent;
        update();
    }
}

void OverviewMapWidget::setViewExtent(const Extent& extent)
{
    if (extent.isValid()) {
        viewExtent_ = extent;
        update();
    }
}

void OverviewMapWidget::setCustomLayer(const QString& text)
{
    customLayerText_ = text;
    update();
}

QPointF OverviewMapWidget::extentToWidget(const Extent& extent) const
{
    if (!worldExtent_.isValid() || !extent.isValid() || !(worldExtent_.width() > 0.0)
        || !(worldExtent_.height() > 0.0)) {
        return QPointF(0, 0);
    }
    const double x = (extent.center().x - worldExtent_.minX) / worldExtent_.width() * width();
    const double y = (worldExtent_.maxY - extent.center().y) / worldExtent_.height() * height();
    return QPointF(x, y);
}

QSize OverviewMapWidget::sizeHint() const
{
    return QSize(180, 120);
}

void OverviewMapWidget::paintEvent(QPaintEvent* event)
{
    Q_UNUSED(event);
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), QColor(18, 28, 44, 210));
    p.setPen(QPen(QColor(120, 150, 185), 1));
    p.setBrush(QColor(32, 48, 70, 230));
    p.drawRect(rect().adjusted(1, 1, -2, -2));
    if (!customLayerText_.isEmpty()) {
        p.setPen(QColor(180, 200, 220));
        p.drawText(rect().adjusted(6, 4, -6, -4), Qt::AlignTop | Qt::AlignLeft, customLayerText_);
    }
    if (viewExtent_.isValid() && worldExtent_.isValid()) {
        const double x0 = (viewExtent_.minX - worldExtent_.minX) / worldExtent_.width() * width();
        const double x1 = (viewExtent_.maxX - worldExtent_.minX) / worldExtent_.width() * width();
        const double y0 = (worldExtent_.maxY - viewExtent_.maxY) / worldExtent_.height() * height();
        const double y1 = (worldExtent_.maxY - viewExtent_.minY) / worldExtent_.height() * height();
        p.setPen(QPen(QColor(255, 193, 7, 240), 2));
        p.setBrush(QColor(255, 193, 7, 50));
        p.drawRect(QRectF(QPointF(x0, y0), QPointF(x1, y1)).normalized());
    }
}

void OverviewMapWidget::mouseReleaseEvent(QMouseEvent* event)
{
    if (event->button() == Qt::LeftButton && worldExtent_.isValid()) {
        const QPointF local = maplite::qt::mousePos(event);
        const double fx = std::clamp(local.x() / std::max(1, width()), 0.0, 1.0);
        const double fy = std::clamp(local.y() / std::max(1, height()), 0.0, 1.0);
        const double cx = worldExtent_.minX + fx * worldExtent_.width();
        const double cy = worldExtent_.maxY - fy * worldExtent_.height();
        if (viewExtent_.isValid()) {
            const double halfW = viewExtent_.width() * 0.5;
            const double halfH = viewExtent_.height() * 0.5;
            emit viewExtentRequested(cx - halfW, cy - halfH, cx + halfW, cy + halfH);
        }
        emit viewCenterRequested(cx, cy);
    }
    QWidget::mouseReleaseEvent(event);
}

} // namespace qt
} // namespace maplite
