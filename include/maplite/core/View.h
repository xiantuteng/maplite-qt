#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/core/Extent.h"
#include "maplite/core/Projection.h"
#include "maplite/core/Types.h"

#include <QObject>

namespace maplite {

class View : public QObject {
    Q_OBJECT
    Q_PROPERTY(double zoom READ zoom WRITE setZoom NOTIFY zoomChanged)
    Q_PROPERTY(double rotation READ rotation WRITE setRotation NOTIFY rotationChanged)
    Q_PROPERTY(double pitch READ pitch WRITE setPitch NOTIFY pitchChanged)
    Q_PROPERTY(maplite::ViewMode mode READ mode WRITE setMode NOTIFY modeChanged)
public:
    explicit View(QObject* parent = nullptr);

    Coordinate center() const { return center_; }
    void setCenter(const Coordinate& center);

    double zoom() const { return zoom_; }
    void setZoom(double zoom);

    double resolution() const;
    void setResolution(double resolution);

    double rotation() const { return rotation_; }
    void setRotation(double rotationRad);

    double pitch() const { return pitch_; }
    void setPitch(double pitchDeg);

    ViewMode mode() const { return mode_; }
    void setMode(ViewMode mode);

    QString projectionCode() const { return projectionCode_; }
    void setProjection(const QString& code);

    void fitExtent(const Extent& extent, int widthPx, int heightPx, double paddingPx = 0.0);

    /** Visible map extent for a viewport of the given pixel size. */
    Extent calculateExtent(int widthPx, int heightPx) const;

    double minZoom() const { return minZoom_; }
    void setMinZoom(double zoom);
    double maxZoom() const { return maxZoom_; }
    void setMaxZoom(double zoom);

    Extent constrainExtent() const { return constrainExtent_; }
    bool hasConstrainExtent() const { return constrainExtent_.isValid(); }
    void setConstrainExtent(const Extent& extent);
    void clearConstrainExtent();

    bool constrainResolution() const { return constrainResolution_; }
    void setConstrainResolution(bool constrain);

    static constexpr double kMinZoom = 0.0;
    static constexpr double kMaxZoom = 22.0;
    static constexpr double kMaxPitch3D = 75.0;

signals:
    void viewChanged();
    void centerChanged();
    void zoomChanged(double zoom);
    void rotationChanged(double rotation);
    void pitchChanged(double pitch);
    void modeChanged(maplite::ViewMode mode);
    void projectionChanged(const QString& code);

private:
    void emitViewChanged();
    double clampZoom(double z) const;
    double clampPitch(double p) const;
    Coordinate applyCenterConstraints(const Coordinate& center) const;
    double applyResolutionConstraint(double zoom) const;

    Coordinate center_{0.0, 0.0};
    double zoom_ = 2.0;
    double rotation_ = 0.0;
    double pitch_ = 0.0;
    ViewMode mode_ = ViewMode::Mode2D;
    QString projectionCode_ = QStringLiteral("EPSG:3857");
    double minZoom_ = kMinZoom;
    double maxZoom_ = kMaxZoom;
    Extent constrainExtent_ = Extent::empty();
    bool constrainResolution_ = false;
};

} // namespace maplite
