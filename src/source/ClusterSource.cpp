#include "maplite/source/ClusterSource.h"
#include "maplite/core/View.h"

#include <QStringList>
#include <QUuid>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace source {
namespace {

Coordinate featurePoint(const Feature& f)
{
    if (!f.geometry()) {
        return Coordinate();
    }
    if (f.geometry()->type() == GeometryType::Point) {
        return static_cast<const geom::Point*>(f.geometry().get())->coordinate();
    }
    return f.geometry()->extent().center();
}

} // namespace

ClusterSource::ClusterSource(QObject* parent)
    : VectorSource(parent)
{
}

void ClusterSource::setSource(VectorSource* source)
{
    if (source_ == source) {
        return;
    }
    if (source_) {
        disconnect(source_, nullptr, this, nullptr);
    }
    source_ = source;
    if (source_) {
        connect(source_, &VectorSource::changed, this, [this]() { rebuild(); });
        connect(source_, &QObject::destroyed, this, [this]() {
            source_.clear();
            rebuild();
        });
    }
    rebuild();
}

void ClusterSource::setDistancePx(double px)
{
    distancePx_ = std::max(0.0, px);
    rebuild();
}

void ClusterSource::setMinDistancePx(double px)
{
    minDistancePx_ = std::max(0.0, px);
    rebuild();
}

void ClusterSource::updateForResolution(double resolution)
{
    lastResolution_ = resolution > 0.0 ? resolution : lastResolution_;
    rebuild();
}

void ClusterSource::attachToView(View* view)
{
    if (view_ == view) {
        return;
    }
    if (view_) {
        disconnect(view_, nullptr, this, nullptr);
    }
    view_ = view;
    if (view_) {
        connect(view_, &View::viewChanged, this, [this]() {
            if (view_) {
                updateForResolution(view_->resolution());
            }
        });
        updateForResolution(view_->resolution());
    }
}

View* ClusterSource::attachedView() const
{
    return view_.data();
}

bool ClusterSource::isClusterFeature(const Feature& feature)
{
    return feature.property(QStringLiteral("features"), 1).toInt() > 1
        && feature.properties().contains(QStringLiteral("featureIds"));
}

QVector<std::shared_ptr<Feature>> ClusterSource::memberFeatures(const QString& clusterId) const
{
    QVector<std::shared_ptr<Feature>> out;
    if (!source_) {
        return out;
    }
    QStringList ids;
    for (const auto& f : features()) {
        if (f && f->id() == clusterId) {
            ids = f->property(QStringLiteral("featureIds")).toStringList();
            break;
        }
    }
    if (ids.isEmpty()) {
        if (auto f = source_->featureById(clusterId)) {
            out.append(f);
        }
        return out;
    }
    for (const auto& f : source_->features()) {
        if (f && ids.contains(f->id())) {
            out.append(f);
        }
    }
    return out;
}

void ClusterSource::rebuild()
{
    VectorSource::clear();
    if (!source_) {
        emit clustersChanged();
        return;
    }

    const double res = lastResolution_ > 0.0 ? lastResolution_ : 1.0;
    const double clusterDist = distancePx_ * res;
    const double minDist = minDistancePx_ * res;

    QVector<std::shared_ptr<Feature>> points;
    QVector<std::shared_ptr<Feature>> others;
    for (const auto& f : source_->features()) {
        if (!f || !f->geometry()) {
            continue;
        }
        if (f->geometry()->type() == GeometryType::Point) {
            points.push_back(f);
        } else {
            others.push_back(f);
        }
    }

    QVector<bool> used(points.size(), false);
    QVector<std::shared_ptr<Feature>> clustered;

    for (int i = 0; i < points.size(); ++i) {
        if (used[i]) {
            continue;
        }
        QVector<int> members;
        members.push_back(i);
        used[i] = true;
        const Coordinate origin = featurePoint(*points[i]);
        for (int j = i + 1; j < points.size(); ++j) {
            if (used[j]) {
                continue;
            }
            if (origin.distance2D(featurePoint(*points[j])) <= clusterDist) {
                members.push_back(j);
                used[j] = true;
            }
        }

        if (members.size() == 1) {
            clustered.push_back(points[i]);
            continue;
        }

        double sx = 0.0;
        double sy = 0.0;
        QStringList ids;
        for (int idx : members) {
            const Coordinate c = featurePoint(*points[idx]);
            sx += c.x;
            sy += c.y;
            ids.push_back(points[idx]->id());
        }
        const Coordinate centroid(sx / members.size(), sy / members.size());
        auto cf = std::make_shared<Feature>(
            QStringLiteral("cluster-%1").arg(ids.join(QLatin1Char('-'))),
            std::make_shared<geom::Point>(centroid));
        cf->properties().insert(QStringLiteral("features"), members.size());
        cf->properties().insert(QStringLiteral("featureIds"), ids);
        clustered.push_back(cf);
    }

    if (minDist > 0.0 && clustered.size() > 1) {
        QVector<bool> merged(clustered.size(), false);
        QVector<std::shared_ptr<Feature>> compacted;
        for (int i = 0; i < clustered.size(); ++i) {
            if (merged[i] || !clustered[i] || !clustered[i]->geometry()) {
                continue;
            }
            QVector<int> group;
            group.push_back(i);
            merged[i] = true;
            const Coordinate ci = featurePoint(*clustered[i]);
            for (int j = i + 1; j < clustered.size(); ++j) {
                if (merged[j] || !clustered[j] || !clustered[j]->geometry()) {
                    continue;
                }
                if (ci.distance2D(featurePoint(*clustered[j])) < minDist) {
                    group.push_back(j);
                    merged[j] = true;
                }
            }
            if (group.size() == 1) {
                compacted.push_back(clustered[i]);
                continue;
            }
            double sx = 0.0;
            double sy = 0.0;
            int count = 0;
            QStringList ids;
            for (int idx : group) {
                const auto& f = clustered[idx];
                const Coordinate c = featurePoint(*f);
                const int n = std::max(1, f->property(QStringLiteral("features"), 1).toInt());
                // 二次聚合质心按成员数量加权，避免大小簇被同等对待。
                sx += c.x * n;
                sy += c.y * n;
                count += n;
                const QStringList memberIds = f->property(QStringLiteral("featureIds")).toStringList();
                if (memberIds.isEmpty()) {
                    ids.push_back(f->id());
                } else {
                    ids.append(memberIds);
                }
            }
            auto cf = std::make_shared<Feature>(
                QStringLiteral("cluster-%1").arg(ids.join(QLatin1Char('-'))),
                std::make_shared<geom::Point>(sx / count, sy / count));
            cf->properties().insert(QStringLiteral("features"), count);
            cf->properties().insert(QStringLiteral("featureIds"), ids);
            compacted.push_back(cf);
        }
        clustered = compacted;
    }

    QVector<std::shared_ptr<Feature>> out = clustered;
    out += others;
    if (!out.isEmpty()) {
        VectorSource::addFeatures(out);
    }
    emit clustersChanged();
}

} // namespace source
} // namespace maplite
