#pragma once

#include <QRectF>
#include <QString>
#include <QVector>

namespace maplite {
namespace style {

/** 标签避让布局器（REQ-STYLE-03）：按调用顺序/优先级接受不重叠标签。 */
class LabelDeclutterer {
public:
    struct Entry {
        QRectF rect;
        double priority = 0.0;
        QString id;
    };
    explicit LabelDeclutterer(double paddingPx = 0.0);

    void reset();
    void setPadding(double px);
    double padding() const { return padding_; }

    /** 尝试加入标签：若与已接受标签（扩展 padding 后）相交则拒绝，返回 false。 */
    bool tryAdd(const QRectF& rect, double priority = 0.0, const QString& id = QString());
    /** 批量布局：按 priority 从高到低（稳定）尝试加入，返回被接受的条目顺序。 */
    QVector<QString> layout(const QVector<Entry>& entries);
    /** 若给定矩形已被占用（碰撞）返回 true。 */
    bool collides(const QRectF& rect) const;
    const QVector<Entry>& accepted() const { return accepted_; }
    int acceptedCount() const { return accepted_.size(); }
    int rejectedCount() const { return rejected_; }
    bool boundingRect(const QString& id, QRectF* out) const;

private:
    double padding_ = 0.0;
    QVector<Entry> accepted_;
    int rejected_ = 0;
};

} // namespace style
} // namespace maplite
