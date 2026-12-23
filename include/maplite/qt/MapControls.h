#pragma once

#include "maplite/control/Control.h"
#include "maplite/core/Extent.h"

#include <QColor>
#include <QImage>
#include <QStringList>
#include <QVariant>
#include <QVector>
#include <QWidget>

class QLabel;
class QMouseEvent;
class QPaintEvent;
class QSlider;
class QToolButton;

namespace maplite {

class View;

namespace qt {

/**
 * 比例尺控件：使用 ScaleLineControl 计算，作为 QWidget 控件嵌入控件宿主。
 */
class ScaleLineWidget : public QWidget {
    Q_OBJECT
public:
    explicit ScaleLineWidget(QWidget* parent = nullptr);

    void setView(const View* view);
    const View* view() const { return view_; }
    void refresh();
    ScaleLineResult result() const { return result_; }
    void setUnits(ScaleLineUnits units);
    ScaleLineUnits units() const { return calc_.units(); }
    QSize sizeHint() const override;

protected:
    void paintEvent(QPaintEvent* event) override;

private:
    const View* view_ = nullptr;
    ScaleLineControl calc_;
    ScaleLineResult result_;
};

/**
 * 缩放滑块控件：水平/垂直、可选加减按钮、与 View zoom 范围联动。
 */
class ZoomSliderWidget : public QWidget {
    Q_OBJECT
public:
    explicit ZoomSliderWidget(Qt::Orientation orientation = Qt::Horizontal,
                              bool showButtons = true,
                              QWidget* parent = nullptr);

    void setZoomRange(double minZoom, double maxZoom);
    double minZoom() const { return minZoom_; }
    double maxZoom() const { return maxZoom_; }
    void setZoom(double zoom);
    double zoom() const { return zoom_; }
    void setButtonsVisible(bool visible);
    QSlider* slider() const { return slider_; }
    QToolButton* zoomInButton() const { return zoomIn_; }
    QToolButton* zoomOutButton() const { return zoomOut_; }
    QSize sizeHint() const override;

signals:
    void zoomRequested(double zoom);

private slots:
    void onSliderValueChanged(int value);
    void onZoomInClicked();
    void onZoomOutClicked();

private:
    int zoomToSliderValue(double zoom) const;
    double sliderValueToZoom(int value) const;
    void updateButtonTexts();

    Qt::Orientation orientation_ = Qt::Horizontal;
    double minZoom_ = 0.0;
    double maxZoom_ = 22.0;
    double zoom_ = 0.0;
    bool updating_ = false;
    QSlider* slider_ = nullptr;
    QToolButton* zoomIn_ = nullptr;
    QToolButton* zoomOut_ = nullptr;
};


/** 旋转/指北针控件（REQ-UI-02）：显示当前旋转角，点击复位。 */
class RotateControlWidget : public QWidget {
    Q_OBJECT
public:
    explicit RotateControlWidget(QWidget* parent = nullptr);
    void updateFromView(const View& view);
    double rotationDeg() const { return rotationDeg_; }
    double pitchDeg() const { return pitchDeg_; }
signals:
    void resetRequested();
protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
private:
    double rotationDeg_ = 0.0;
    double pitchDeg_ = 0.0;
};

/** 鼠标坐标显示控件（REQ-UI-02）。 */
class MousePositionWidget : public QWidget {
    Q_OBJECT
public:
    explicit MousePositionWidget(QWidget* parent = nullptr);
    void setCoordinate(double lon, double lat, double elev = 0.0);
    QString text() const;
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent* event) override;
private:
    double lon_ = 0.0;
    double lat_ = 0.0;
    double elev_ = 0.0;
};

/** 版权标注控件（REQ-UI-02）：聚合来源 attribution，可折叠/固定。 */
class AttributionWidget : public QWidget {
    Q_OBJECT
public:
    explicit AttributionWidget(QWidget* parent = nullptr);
    void addAttribution(const QString& text);
    void removeAttribution(const QString& text);
    void clearAttributions();
    QStringList attributions() const;
    void setAutoCollapse(bool enabled);
    bool autoCollapse() const { return autoCollapse_; }
    bool isExpanded() const { return expanded_; }
    void setExpanded(bool expanded);
    void toggleExpanded();
signals:
    void expandedChanged(bool expanded);
private:
    QStringList items_;
    bool autoCollapse_ = true;
    bool expanded_ = false;
    QToolButton* toggle_ = nullptr;
    QLabel* label_ = nullptr;
    void refresh();
};

/** 图例控件（REQ-UI-02）：显示 WMS 图例图片或自定义图例项。 */
class LegendWidget : public QWidget {
    Q_OBJECT
public:
    struct Entry { QColor color; QString label; };
    explicit LegendWidget(QWidget* parent = nullptr);
    void setImage(const QImage& image);
    QImage image() const { return image_; }
    void setEntries(const QVector<Entry>& entries);
    QVector<Entry> entries() const { return entries_; }
    void setTitle(const QString& title);
    QString title() const { return title_; }
    void setCollapsed(bool collapsed);
    bool isCollapsed() const { return collapsed_; }
    QSize sizeHint() const override;
protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
private:
    QImage image_;
    QVector<Entry> entries_;
    QString title_;
    bool collapsed_ = false;
};

/** 鹰眼图控件（REQ-UI-02）：显示主图当前范围与点击跳转。 */
class OverviewMapWidget : public QWidget {
    Q_OBJECT
public:
    explicit OverviewMapWidget(QWidget* parent = nullptr);
    void setWorldExtent(const Extent& extent);
    Extent worldExtent() const { return worldExtent_; }
    void setViewExtent(const Extent& extent);
    Extent viewExtent() const { return viewExtent_; }
    void setCustomLayer(const QString& text);
    QString customLayer() const { return customLayerText_; }
    QPointF extentToWidget(const Extent& extent) const;
    QSize sizeHint() const override;
signals:
    void viewCenterRequested(double x, double y);
    void viewExtentRequested(double minX, double minY, double maxX, double maxY);
protected:
    void paintEvent(QPaintEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;
private:
    Extent worldExtent_ = Extent::world3857();
    Extent viewExtent_;
    QString customLayerText_;
};

} // namespace qt
} // namespace maplite
