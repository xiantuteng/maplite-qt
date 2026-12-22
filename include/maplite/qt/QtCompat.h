#pragma once

#include <QApplication>
#include <QImage>
#include <QMouseEvent>
#include <QOpenGLContext>
#include <QOpenGLFunctions_3_3_Core>
#include <QPointF>
#include <QVariant>
#include <QWheelEvent>

#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
#include <QOpenGLVersionFunctionsFactory>
#endif

namespace maplite::qt {

inline QOpenGLFunctions_3_3_Core* getGL33Functions(QOpenGLContext* ctx) {
    if (!ctx) {
        return nullptr;
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return QOpenGLVersionFunctionsFactory::get<QOpenGLFunctions_3_3_Core>(ctx);
#else
    return ctx->versionFunctions<QOpenGLFunctions_3_3_Core>();
#endif
}

inline QPointF mousePos(const QMouseEvent* event) {
    if (!event) {
        return QPointF{};
    }
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return event->position();
#else
    return event->localPos();
#endif
}

inline QPointF wheelPos(const QWheelEvent* event) {
    if (!event) {
        return QPointF{};
    }
    return event->position();
}

inline QImage flipVertical(const QImage& image) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 9, 0)
    return image.flipped(Qt::Vertical);
#else
    return image.mirrored(false, true);
#endif
}

inline void configureHighDpi() {
#if QT_VERSION < QT_VERSION_CHECK(6, 0, 0)
    QApplication::setAttribute(Qt::AA_EnableHighDpiScaling);
    QApplication::setAttribute(Qt::AA_UseHighDpiPixmaps);
#endif
}

inline int variantTypeId(const QVariant& v) {
#if QT_VERSION >= QT_VERSION_CHECK(6, 0, 0)
    return v.metaType().id();
#else
    return static_cast<int>(v.type());
#endif
}

void registerMetaTypes();

} // namespace maplite::qt
