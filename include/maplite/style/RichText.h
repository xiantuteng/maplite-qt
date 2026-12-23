#pragma once

#include "maplite/feature/Style.h"

#include <QColor>
#include <QImage>
#include <QPointF>
#include <QSizeF>
#include <QString>
#include <QVector>

class QPainter;

namespace maplite {
namespace style {

/** 富文本片段（REQ-STYLE-06）：支持粗体/斜体/颜色/字号比例/下划线。 */
struct RichTextSpan {
    QString text;
    bool bold = false;
    bool italic = false;
    bool underline = false;
    QColor color;
    bool hasColor = false;
    float scale = 1.0f;
    bool lineBreak = false;
};

/** 轻量富文本注记：解析简单 HTML 子集（<b>/<strong>/<i>/<em>/<u>/<span style="color;font-size">/<br/>）。 */
class RichText {
public:
    static QVector<RichTextSpan> parse(const QString& markup, const TextStyle& base);
    static QString stripTags(const QString& markup);
    static QSizeF measure(const QVector<RichTextSpan>& spans, const TextStyle& base);
    /** 在指定左上角位置绘制（按行/片段布局，使用 base 字体与对齐）。 */
    static void paint(QPainter& painter, const QVector<RichTextSpan>& spans,
                      const TextStyle& base, const QPointF& topLeft, double maxWidth = 0.0);
    static QImage renderToImage(const QVector<RichTextSpan>& spans, const TextStyle& base,
                                int width = 240);
};

} // namespace style
} // namespace maplite
