#pragma once

#include "maplite/core/Coordinate.h"
#include "maplite/feature/Feature.h"

#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QString>
#include <QTimer>
#include <QVector>
#include <functional>

namespace maplite {
namespace source {
class VectorSource;
}

/**
 * 要素动画控制器（REQ-DATA-03）：
 * - 沿路径移动点/要素（线性插值，支持缓动）；
 * - 通过 updateCallback 修改属性/样式相关字段，实现标记脉冲或自定义动画；
 * - 帧索引支持逐帧图标动画（frameProperty + frameCount）；
 * - 循环/暂停/继续/停止，确定性 stepAnimation 供测试。
 */
class FeatureAnimator : public QObject {
    Q_OBJECT
public:
    explicit FeatureAnimator(source::VectorSource* source, const QString& featureId,
                             QObject* parent = nullptr);

    void setSource(source::VectorSource* source);
    source::VectorSource* source() const { return source_.data(); }
    QString featureId() const { return featureId_; }
    void setFeatureId(const QString& id);

    void setPath(const QVector<Coordinate>& path);
    QVector<Coordinate> path() const { return path_; }
    void setDurationMs(int durationMs);
    int durationMs() const { return durationMs_; }
    void setLoop(bool loop) { loop_ = loop; }
    bool loop() const { return loop_; }
    void setEasing(std::function<double(double)> easing) { easing_ = std::move(easing); }
    void setFrameCount(int frames) { frameCount_ = std::max(1, frames); }
    int frameCount() const { return frameCount_; }
    void setFrameProperty(const QString& name) { frameProperty_ = name; }
    QString frameProperty() const { return frameProperty_; }
    void setUpdateCallback(std::function<void(Feature&, double progress, int frame)> fn) {
        updateCallback_ = std::move(fn);
    }

    void start();
    void pause();
    void resume();
    void stop();
    void reset();
    bool isRunning() const { return running_; }
    bool isPaused() const { return paused_; }
    double progress() const { return progress_; }
    int currentFrame() const;
    /** 确定性推进（相对本次播放的毫秒数）。 */
    void stepAnimation(qint64 elapsedMs);

signals:
    void started();
    void updated(double progress);
    void finished();
    void stateChanged();

private:
    void applyProgress(double linearProgress);
    void restartClock();

    QPointer<source::VectorSource> source_;
    QString featureId_;
    QVector<Coordinate> path_;
    int durationMs_ = 1000;
    bool loop_ = false;
    std::function<double(double)> easing_;
    int frameCount_ = 1;
    QString frameProperty_ = QStringLiteral("frame");
    std::function<void(Feature&, double, int)> updateCallback_;

    bool running_ = false;
    bool paused_ = false;
    double progress_ = 0.0;
    qint64 pausedElapsed_ = 0;
    QElapsedTimer clock_;
    QTimer timer_;
};

/** 国产化无关：创建标记脉冲更新回调示例（缩放属性/透明度等由使用方样式读取）。 */
} // namespace maplite
