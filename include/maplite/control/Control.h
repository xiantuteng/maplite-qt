#pragma once

#include "maplite/core/View.h"

#include <QObject>
#include <QString>

namespace maplite {

enum class ControlPosition {
    TopLeft = 0,
    TopRight,
    BottomLeft,
    BottomRight
};

class Control : public QObject {
    Q_OBJECT
    Q_PROPERTY(QString id READ id WRITE setId NOTIFY idChanged)
    Q_PROPERTY(bool visible READ visible WRITE setVisible NOTIFY visibleChanged)
public:
    explicit Control(QObject* parent = nullptr);
    ~Control() override = default;

    QString id() const { return id_; }
    void setId(const QString& id);

    bool visible() const { return visible_; }
    void setVisible(bool visible);

    ControlPosition position() const { return position_; }
    void setPosition(ControlPosition position);

signals:
    void changed();
    void idChanged();
    void visibleChanged(bool visible);

private:
    QString id_;
    bool visible_ = true;
    ControlPosition position_ = ControlPosition::BottomLeft;
};

enum class ScaleLineUnits {
    Metric = 0,
    Imperial
};

struct ScaleLineResult {
    double widthPx = 0.0;
    double count = 0.0;
    QString suffix;
    QString label;
};

/**
 * Scale line calculator (OpenLayers ScaleLine). Produces a 1/2/5 × 10^n
 * legend whose pixel width stays within `maxWidthPx`.
 */
class ScaleLineControl : public Control {
    Q_OBJECT
public:
    explicit ScaleLineControl(QObject* parent = nullptr);

    ScaleLineUnits units() const { return units_; }
    void setUnits(ScaleLineUnits units);

    double maxWidthPx() const { return maxWidthPx_; }
    void setMaxWidthPx(double px);

    ScaleLineResult compute(const View& view) const;
    static ScaleLineResult calculate(double resolution,
                                     const Coordinate& center,
                                     const QString& projectionCode,
                                     ScaleLineUnits units,
                                     double maxWidthPx = 100.0);

private:
    ScaleLineUnits units_ = ScaleLineUnits::Metric;
    double maxWidthPx_ = 100.0;
};

} // namespace maplite
