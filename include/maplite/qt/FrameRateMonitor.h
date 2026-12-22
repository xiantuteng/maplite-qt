#pragma once

#include <QVector>

namespace maplite {
namespace qt {

/**
 * 帧率统计器：按帧间隔计算瞬时帧率，经时间常数平滑得到当前帧率，
 * 并保存固定长度的历史帧率序列供曲线绘制。
 *
 * 纯数值逻辑，不依赖 OpenGL / QWidget，便于单元测试。
 */
class FrameRateMonitor {
public:
    static constexpr int kDefaultHistorySize = 120;
    static constexpr double kDefaultIdleGapSeconds = 0.5;

    explicit FrameRateMonitor(int historySize = kDefaultHistorySize);

    /** 清空历史与所有计时状态。 */
    void reset();

    /**
     * 记录一帧的单调时间戳（秒）。
     * 首次调用仅建立基准；与上一帧间隔超过空闲阈值时视为新的活跃周期，
     * 跳过该空闲间隔而不污染帧率统计。返回本次是否产生新的采样。
     */
    bool recordFrame(double timestampSeconds);

    bool hasSample() const { return hasSample_; }
    /** 平滑后的当前帧率（FPS）；尚无采样时为 0。 */
    double currentFps() const { return currentFps_; }
    /** 当前帧耗时（毫秒）；尚无采样时为 0。 */
    double frameTimeMs() const { return currentFps_ > 0.0 ? 1000.0 / currentFps_ : 0.0; }
    /** 固定长度历史曲线（按时间先后排列，旧样本自动淘汰）。 */
    const QVector<float>& history() const { return history_; }
    int historyCapacity() const { return historyCapacity_; }

    /** 指数平滑时间常数（秒），<=0 表示不平滑。 */
    void setSmoothingTimeConstant(double seconds);
    double smoothingTimeConstant() const { return smoothingTau_; }
    /** 超过该间隔（秒）的帧间隔视为空闲暂停，不计入帧率。 */
    void setIdleGapSeconds(double seconds);
    double idleGapSeconds() const { return idleGapSeconds_; }

private:
    QVector<float> history_;
    int historyCapacity_ = kDefaultHistorySize;
    double lastTimestamp_ = -1.0;
    double currentFps_ = 0.0;
    double smoothingTau_ = 0.25;
    double idleGapSeconds_ = kDefaultIdleGapSeconds;
    bool hasSample_ = false;
};

} // namespace qt
} // namespace maplite
