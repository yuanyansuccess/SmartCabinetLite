/**
 * @file IdleTimeoutGuard.h
 * @brief 空闲时长判定：记录最近一次用户操作，判断是否达到自动退出阈值
 * @author 袁燕
 */
#pragma once
#include <QElapsedTimer>

namespace common {

/**
 * @brief 空闲时长判定器（不依赖界面与配置，便于单元测试）
 */
class IdleTimeoutGuard {
public:
    /**
     * @brief 构造判定器并设置阈值
     * @param timeoutMs 触发阈值（毫秒），小于等于 0 表示禁用计时
     */
    explicit IdleTimeoutGuard(int timeoutMs = 0) { setTimeoutMs(timeoutMs); }

    /**
     * @brief 设置触发阈值并重新开始计时
     * @param timeoutMs 触发阈值（毫秒），小于等于 0 表示禁用计时
     */
    void setTimeoutMs(int timeoutMs) {
        m_timeoutMs = timeoutMs > 0 ? timeoutMs : 0;
        m_notified = false;
        m_elapsed.restart();
    }

    /**
     * @brief 记录一次用户操作：重置空闲计时与提醒标记
     */
    void notifyActivity() {
        m_elapsed.restart();
        m_notified = false;
    }

    /**
     * @brief 判断是否达到自动退出阈值
     * @return true=已超时且计时启用；false=未超时或计时禁用
     */
    bool expired() const {
        return m_timeoutMs > 0 && m_elapsed.isValid() && m_elapsed.elapsed() >= m_timeoutMs;
    }

    /**
     * @brief 读取超时提醒是否已发出
     * @return true=本轮已提醒，调用方不应重复弹窗
     */
    bool notified() const { return m_notified; }

    /**
     * @brief 标记本轮超时提醒已发出
     */
    void markNotified() { m_notified = true; }

private:
    QElapsedTimer m_elapsed;
    int m_timeoutMs = 0;
    bool m_notified = false;
};

} // namespace common
