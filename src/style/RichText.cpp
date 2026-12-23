#include "maplite/style/RichText.h"

#include <QFontMetricsF>
#include <QPainter>
#include <QPainterPath>
#include <QRegularExpression>
#include <algorithm>
#include <cmath>

namespace maplite {
namespace style {
namespace {

struct StyleState {
    bool bold = false;
    bool italic = false;
    bool underline = false;
    bool hasColor = false;
    QColor color;
    float scale = 1.0f;
};

StyleState parseStyleAttr(const QString& style)
{
    StyleState st;
    const QStringList decls = style.split(QLatin1Char(';'), Qt::SkipEmptyParts);
    for (const QString& d : decls) {
        const int colon = d.indexOf(QLatin1Char(':'));
        if (colon <= 0) continue;
        const QString key = d.left(colon).trimmed().toLower();
        const QString val = d.mid(colon + 1).trimmed();
        if (key == QLatin1String("color")) {
            const QColor c(val);
            if (c.isValid()) { st.color = c; st.hasColor = true; }
        } else if (key == QLatin1String("font-size")) {
            QString v = val;
            if (v.endsWith(QStringLiteral("px"))) v.chop(2);
            bool ok = false;
            const double px = v.toDouble(&ok);
            if (ok && px > 0) st.scale = static_cast<float>(px / 12.0);
        } else if (key == QLatin1String("font-weight") && val == QLatin1String("bold")) {
            st.bold = true;
        } else if (key == QLatin1String("font-style") && val == QLatin1String("italic")) {
            st.italic = true;
        } else if (key == QLatin1String("text-decoration") && val.contains(QStringLiteral("underline"))) {
            st.underline = true;
        }
    }
    return st;
}

QFont spanFont(const TextStyle& base, const RichTextSpan& span)
{
    QFont f(base.fontFamily);
    f.setPixelSize(std::max(1, static_cast<int>(std::lround(
        static_cast<double>(base.fontSize) * span.scale))));
    f.setBold(base.bold || span.bold);
    f.setItalic(base.italic || span.italic);
    return f;
}

} // namespace

QVector<RichTextSpan> RichText::parse(const QString& markup, const TextStyle& base)
{
    Q_UNUSED(base);
    QVector<RichTextSpan> out;
    QVector<StyleState> stack;
    stack.append(StyleState{});
    QString buffer;
    auto flush = [&]() {
        if (buffer.isEmpty()) return;
        const StyleState st = stack.last();
        RichTextSpan span;
        span.text = buffer;
        span.bold = st.bold;
        span.italic = st.italic;
        span.underline = st.underline;
        span.hasColor = st.hasColor;
        span.color = st.color;
        span.scale = st.scale;
        out.append(span);
        buffer.clear();
    };
    int i = 0;
    while (i < markup.size()) {
        if (markup.at(i) != QLatin1Char('<')) {
            buffer.append(markup.at(i++));
            continue;
        }
        const int close = markup.indexOf(QLatin1Char('>'), i);
        if (close < 0) {
            buffer.append(markup.mid(i));
            break;
        }
        const QString tagContent = markup.mid(i + 1, close - i - 1).trimmed();
        flush();
        i = close + 1;
        if (tagContent.compare(QStringLiteral("br"), Qt::CaseInsensitive) == 0
            || tagContent.compare(QStringLiteral("br/"), Qt::CaseInsensitive) == 0) {
            RichTextSpan br;
            br.lineBreak = true;
            out.append(br);
            continue;
        }
        if (tagContent.startsWith(QLatin1Char('/'))) {
            if (stack.size() > 1) stack.removeLast();
            continue;
        }
        const bool selfClosing = tagContent.endsWith(QLatin1Char('/'));
        QString tag = tagContent;
        if (selfClosing) tag.chop(1);
        const int sp = tag.indexOf(QLatin1Char(' '));
        const QString name = (sp > 0 ? tag.left(sp) : tag).toLower();
        StyleState next = stack.last();
        if (name == QLatin1String("b") || name == QLatin1String("strong")) next.bold = true;
        else if (name == QLatin1String("i") || name == QLatin1String("em")) next.italic = true;
        else if (name == QLatin1String("u")) next.underline = true;
        else if (name == QLatin1String("span") || name == QLatin1String("font")) {
            const QRegularExpression styleRe(QStringLiteral("style\\s*=\\s*\"([^\"]*)\""));
            const auto m = styleRe.match(tag);
            if (m.hasMatch()) {
                const StyleState parsed = parseStyleAttr(m.captured(1));
                if (parsed.hasColor) { next.color = parsed.color; next.hasColor = true; }
                if (std::abs(parsed.scale - 1.0f) > 1e-6f) next.scale = parsed.scale;
                next.bold = next.bold || parsed.bold;
                next.italic = next.italic || parsed.italic;
                next.underline = next.underline || parsed.underline;
            }
            const QRegularExpression colorAttr(QStringLiteral("color\\s*=\\s*\"([^\"]*)\""));
            const auto cm = colorAttr.match(tag);
            if (cm.hasMatch()) {
                const QColor c(cm.captured(1));
                if (c.isValid()) { next.color = c; next.hasColor = true; }
            }
        }
        if (selfClosing) continue;
        stack.append(next);
    }
    flush();
    if (out.isEmpty()) {
        RichTextSpan span;
        span.text = markup;
        out.append(span);
    }
    return out;
}

QString RichText::stripTags(const QString& markup)
{
    QString out;
    for (int i = 0; i < markup.size(); ++i) {
        if (markup.at(i) == QLatin1Char('<')) {
            const int close = markup.indexOf(QLatin1Char('>'), i);
            if (close < 0) break;
            const QString tag = markup.mid(i + 1, close - i - 1).trimmed().toLower();
            if (tag.startsWith(QStringLiteral("br"))) out.append(QLatin1Char('\n'));
            i = close;
        } else {
            out.append(markup.at(i));
        }
    }
    return out;
}

QSizeF RichText::measure(const QVector<RichTextSpan>& spans, const TextStyle& base)
{
    double x = 0.0, y = 0.0, maxW = 0.0;
    double lineH = base.fontSize * 1.2;
    for (const RichTextSpan& span : spans) {
        const QFont f = spanFont(base, span);
        const QFontMetricsF fm(f);
        if (span.lineBreak) {
            maxW = std::max(maxW, x);
            x = 0.0;
            y += std::max(lineH, fm.height());
            continue;
        }
        x += fm.horizontalAdvance(span.text);
        lineH = std::max(lineH, fm.height());
    }
    maxW = std::max(maxW, x);
    return QSizeF(maxW, y + lineH);
}

void RichText::paint(QPainter& painter, const QVector<RichTextSpan>& spans, const TextStyle& base,
                     const QPointF& topLeft, double maxWidth)
{
    Q_UNUSED(maxWidth);
    double x = topLeft.x();
    double baseline = topLeft.y() + base.fontSize;
    double lineH = base.fontSize * 1.2;
    const QColor defaultColor = base.fill ? base.fill->color : base.color;
    for (const RichTextSpan& span : spans) {
        const QFont f = spanFont(base, span);
        const QFontMetricsF fm(f);
        if (span.lineBreak) {
            x = topLeft.x();
            baseline += std::max(lineH, fm.height());
            continue;
        }
        lineH = std::max(lineH, fm.height());
        const QColor color = span.hasColor ? span.color : defaultColor;
        const QPainterPath path = [&]() {
            QPainterPath p;
            p.addText(QPointF(x, baseline), f, span.text);
            return p;
        }();
        if (base.stroke && base.stroke->color.alpha() > 0 && base.stroke->width > 0.0f) {
            painter.strokePath(path, QPen(base.stroke->color,
                                          static_cast<qreal>(base.stroke->width),
                                          Qt::SolidLine, Qt::RoundCap, Qt::RoundJoin));
        }
        painter.fillPath(path, color);
        if (span.underline) {
            const double w = fm.horizontalAdvance(span.text);
            painter.setPen(QPen(color, 1.0));
            painter.drawLine(QPointF(x, baseline + 2.0), QPointF(x + w, baseline + 2.0));
        }
        x += fm.horizontalAdvance(span.text);
    }
}

QImage RichText::renderToImage(const QVector<RichTextSpan>& spans, const TextStyle& base,
                               int width)
{
    const QSizeF sz = measure(spans, base);
    const int w = std::max(1, width > 0 ? width : static_cast<int>(std::ceil(sz.width())) + 8);
    const int h = std::max(1, static_cast<int>(std::ceil(sz.height())) + 8);
    QImage img(w, h, QImage::Format_ARGB32_Premultiplied);
    img.fill(Qt::transparent);
    QPainter p(&img);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setRenderHint(QPainter::TextAntialiasing, true);
    paint(p, spans, base, QPointF(4, 4));
    p.end();
    return img;
}

} // namespace style
} // namespace maplite
