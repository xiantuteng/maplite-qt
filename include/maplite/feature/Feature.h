#pragma once

#include "maplite/feature/Style.h"
#include "maplite/geom/Geometry.h"

#include <QString>
#include <QVariantMap>
#include <memory>
#include <optional>

namespace maplite {

class Feature {
public:
    Feature() = default;
    Feature(QString id, std::shared_ptr<geom::Geometry> geometry)
        : id_(std::move(id))
        , geometry_(std::move(geometry))
    {
    }

    const QString& id() const { return id_; }
    void setId(QString id) { id_ = std::move(id); }

    std::shared_ptr<geom::Geometry> geometry() const { return geometry_; }
    void setGeometry(std::shared_ptr<geom::Geometry> geometry) { geometry_ = std::move(geometry); }

    const QVariantMap& properties() const { return properties_; }
    QVariantMap& properties() { return properties_; }
    void setProperties(QVariantMap props) { properties_ = std::move(props); }
    QVariant property(const QString& key, const QVariant& defaultValue = QVariant()) const
    {
        return properties_.value(key, defaultValue);
    }

    const std::optional<style::Style>& style() const { return style_; }
    void setStyle(style::Style style) { style_ = std::move(style); }
    void clearStyle() { style_.reset(); }

    /** 单要素多符号样式列表（优先于单一样式 style()）。 */
    const std::optional<style::StyleList>& styles() const { return styles_; }
    void setStyles(style::StyleList styles) { styles_ = std::move(styles); }
    void clearStyles() { styles_.reset(); }

private:
    QString id_;
    std::shared_ptr<geom::Geometry> geometry_;
    QVariantMap properties_;
    std::optional<style::Style> style_;
    std::optional<style::StyleList> styles_;
};

} // namespace maplite
