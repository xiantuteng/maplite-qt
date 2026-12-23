#include "maplite/style/LabelDeclutter.h"

#include <algorithm>

namespace maplite {
namespace style {

LabelDeclutterer::LabelDeclutterer(double paddingPx)
    : padding_(std::max(0.0, paddingPx))
{
}

void LabelDeclutterer::reset()
{
    accepted_.clear();
    rejected_ = 0;
}

void LabelDeclutterer::setPadding(double px)
{
    padding_ = std::max(0.0, px);
}

bool LabelDeclutterer::collides(const QRectF& rect) const
{
    const QRectF expanded = rect.adjusted(-padding_, -padding_, padding_, padding_);
    for (const Entry& e : accepted_) {
        if (e.rect.intersects(expanded)) {
            return true;
        }
    }
    return false;
}

bool LabelDeclutterer::tryAdd(const QRectF& rect, double priority, const QString& id)
{
    if (rect.isEmpty() || collides(rect)) {
        ++rejected_;
        return false;
    }
    accepted_.append(Entry{rect, priority, id});
    return true;
}

QVector<QString> LabelDeclutterer::layout(const QVector<Entry>& entries)
{
    reset();
    QVector<int> order(entries.size());
    for (int i = 0; i < order.size(); ++i) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) {
        return entries.at(a).priority > entries.at(b).priority;
    });
    QVector<QString> ids;
    for (int idx : order) {
        const Entry& e = entries.at(idx);
        if (tryAdd(e.rect, e.priority, e.id)) {
            ids.append(e.id);
        }
    }
    return ids;
}

bool LabelDeclutterer::boundingRect(const QString& id, QRectF* out) const
{
    for (const Entry& e : accepted_) {
        if (e.id == id) {
            if (out) *out = e.rect;
            return true;
        }
    }
    return false;
}

} // namespace style
} // namespace maplite
