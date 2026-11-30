#pragma once

/**
 * @file FrameResourceManager.hpp
 * フレーム単位の遅延破棄キューです。
 *
 * 使い方:
 *   1. フレームの in-flight フェンスを待った直後に beginFrame(frameIndex) を呼びます。
 *   2. GPU がそのフレームの処理を終えるまで実行できない破棄処理は queueDelete(frameIndex, fn) で登録します。
 *
 * 破棄は同じフレームインデックスが再び beginFrame() に現れたときに実行されます。
 */

#include <LuminoCore/Common.hpp>

namespace ln::rhi::vulkan {

class FrameResourceManager {
    // ADR: このようなリソース管理は RHI の外と中のどちらで行うべき？
    //   いつ安全に破棄できるかの判断はバックエンド固有
    //   - Vulkan: Fence シグナル後 / フレームインデックスのラップ
    //   - D3D12: Fence 値が特定値を超えた後 (ほぼ同じ)
    //   - Metal: Command Buffer の completion handler
    //   - D3D11: ドライバが内部管理するため対策不要
    //   - WebGPU: ランタイムが管理するため対策不要
    //   RHI の外側で統一的に処理すると、全バックエンドに最も保守的な戦略を強制し、不要なレイテンシが生まれる
public:
    static constexpr uint32_t MAX_FRAMES = 2;

    /**
     * frameIndex にキューされた遅延破棄をすべて実行し、キューをクリアします。
     * 対応する in-flight フェンスを待った後に呼び出してください。
     */
    void beginFrame(uint32_t frameIndex) {
        auto& q = m_deleteQueues[frameIndex % MAX_FRAMES];
        for (auto& fn : q) {
            fn();
        }
        q.clear();
    }

    /**
     * 同じフレームインデックスで次に beginFrame() が呼ばれたときに実行されるよう fn をキューします。
     */
    void queueDelete(uint32_t frameIndex, std::function<void()> fn) {
        m_deleteQueues[frameIndex % MAX_FRAMES].push_back(std::move(fn));
    }

    /**
     * キューされた破棄処理をすべて即座に実行します。(デバイス終了時用)
     */
    void flushAll() {
        for (auto& q : m_deleteQueues) {
            for (auto& fn : q) {
                fn();
            }
            q.clear();
        }
    }

private:
    std::array<std::vector<std::function<void()>>, MAX_FRAMES> m_deleteQueues;
};

} // namespace ln::rhi::vulkan
