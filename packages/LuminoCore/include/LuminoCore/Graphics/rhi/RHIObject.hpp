#pragma once

#include "../../Common.hpp"

namespace ln::rhi {

/**
 * すべての RHI リソースオブジェクトの基底クラスです。
 * 参照カウントがゼロになったとき、登録済みの破棄コールバックを呼び出します。
 * PipelineCache などのキャッシュが古いエントリを削除するために使います。
 */
class RHIObject : public RefObject {
public:
    using DestroyCallback = std::function<void(RHIObject*)>;

    void addDestroyCallback(DestroyCallback cb) {
        m_destroyCallbacks.push_back(std::move(cb));
    }

protected:
    void finalize() override {
        for (auto& cb : m_destroyCallbacks) {
            cb(this);
        }
        m_destroyCallbacks.clear();
        RefObject::finalize();
    }

private:
    std::vector<DestroyCallback> m_destroyCallbacks;
};

} // namespace ln::rhi
