#include "maplite/qt/FrameRateMonitor.h"

#include <algorithm>
#include <cmath>

namespace maplite {
namespace qt {

FrameRateMonitor::FrameRateMonitor(int historySize)
{
    historyCapacity_ = std::max(2, historySize);
}

void FrameRateMonitor::reset()
{
    history_.clear();
    lastTimestamp_ = -1.0;
    currentFps_ = 0.0;
    hasSample_ = false;
}

bool FrameRateMonitor::recordFrame(double timestampSeconds)
{
    if (!std::isfinite(timestampSeconds) || timestampSeconds < 0.0) {
        return false;
    }
    if (lastTimestamp_ < 0.0) {
        lastTimestamp_ = timestampSeconds;
        return false;
    }
    const double dt = timestampSeconds - lastTimestamp_;
    if (!(dt > 0.0)) {
        return false;
    }
    lastTimestamp_ = timestampSeconds;
    if (dt > idleGapSeconds_) {
        // 空闲后恢复渲染：丢弃空闲间隔，下一次采样从瞬时帧率重新开始平滑。
        hasSample_ = false;
        currentFps_ = 0.0;
        return false;
    }
    const double instantFps = std::min(1.0 / dt, 1000.0);
    if (!hasSample_) {
        currentFps_ = instantFps;
        hasSample_ = true;
    } else {
        const double alpha =
            smoothingTau_ > 0.0 ? 1.0 - std::exp(-dt / smoothingTau_) : 1.0;
        currentFps_ += alpha * (instantFps - currentFps_);
    }
    history_.append(static_cast<float>(currentFps_));
    if (history_.size() > historyCapacity_) {
        history_.remove(0, history_.size() - historyCapacity_);
    }
    return true;
}

void FrameRateMonitor::setSmoothingTimeConstant(double seconds)
{
    smoothingTau_ = std::max(0.0, seconds);
}

void FrameRateMonitor::setIdleGapSeconds(double seconds)
{
    idleGapSeconds_ = std::max(0.0, seconds);
}

} // namespace qt
} // namespace maplite
