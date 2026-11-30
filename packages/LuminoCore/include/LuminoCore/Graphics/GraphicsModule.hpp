#pragma once
#include "../Common.hpp"
#include "rhi/Rhi.hpp"
#include "ShaderPass.hpp"

namespace ln {

class GraphicsContext;

enum class BuiltinShader {
    Unlit = 0,
    BasicLit = 1,
    StencilMask = 2,
};

class GraphicsModule : public RefObject {
public:
    struct Settings {
        rhi::Backend preferredBackend = rhi::Backend::Vulkan;
        bool enableValidation = false;
        /** 描画先 canvas の CSS セレクタ (Web の WebGL2 のみ) @see rhi::DeviceDesc::canvasSelector */
        std::string canvasSelector;
    };

    /**
     * デバイスの状態
     * Running 以外の間、GPU 依存の C API は LN_ERROR_DEVICE_LOST を返し、RHI には触れない。
     */
    enum class DeviceState {
        Running,
        Lost,
        Recovering,
    };

    static Result<Ref<GraphicsModule>> create(const Settings& settings);

    ~GraphicsModule() override;
    void dispose();

    /** RHI デバイスを取得します。 */
    rhi::Device* device() const { return m_device.get(); }

    /** 現在のデバイス状態を取得します。 */
    DeviceState deviceState() const {
        if (m_recovering) return DeviceState::Recovering;
        if (m_device && m_device->isDeviceLost()) return DeviceState::Lost;
        return DeviceState::Running;
    }

    /**
     * 現在のデバイス世代を取得します。(自動復旧が完了するたびに 1 増える)
     * GPU リソースを保持するオブジェクトはこの値を作成時に記録し、不一致になったものは stale とみなされます。
     */
    uint32_t deviceGeneration() const { return m_deviceGeneration; }

    /**
     * デバイスロストの自動復旧を 1 ステップ進めます。
     * deviceState() が Running 以外の間、LNGraphicsContext_BeginFrame から毎フレーム呼び出されます。
     * 各ステップは非ブロッキングです。
     * 復旧が完了すると deviceState() は Running に戻ります。
     */
    void pumpRecovery();

    /** GraphicsContext を復旧時の再構築対象として登録します。(GraphicsContext の生成時に呼ばれる) */
    void registerContext(GraphicsContext* ctx);

    /** GraphicsContext の登録を解除します。(GraphicsContext の破棄時に呼ばれる) */
    void unregisterContext(GraphicsContext* ctx);

    /** 組み込みシェーダの全パスを取得します。 */
    const std::vector<Ref<ShaderPass>>& builtinShaderPasses(BuiltinShader id) const {
        return m_builtinShaders[static_cast<int>(id)];
    }

    /** 組み込みシェーダの既定の ShaderPass を取得します。(最初に登録されたパスで、通常は "Forward") */
    const Ref<ShaderPass>& builtinShader(BuiltinShader id) const {
        return m_builtinShaders[static_cast<int>(id)].front();
    }

    /** 共有の白テクスチャを取得します。 */
    const Ref<rhi::Texture>& whiteTexture() const { return m_whiteTexture; }

private:
    GraphicsModule();
    VoidResult init(const Settings& settings);
    VoidResult initBuiltinShader(BuiltinShader id, const unsigned char* data, size_t size);

    /** ビルトインシェーダと whiteTexture を現在のデバイス上に構築します。(初期化時と復旧時に呼ばれる) */
    VoidResult initDeviceResources();

    /** 全 GraphicsContext と内部リソースの GPU 資源を解放し、ロストしたデバイスを retired リストへ移します。(復旧の最初のステップ) */
    void teardownDeviceResources();

    Settings m_settings;
    Ref<rhi::Device> m_device;
    // 組み込みシェーダごとの ShaderPass のリスト (例: {Forward, GBuffer, ...})
    std::array<std::vector<Ref<ShaderPass>>, 3> m_builtinShaders;
    Ref<rhi::Texture> m_whiteTexture;

    // デバイスロスト自動復旧

    /** 復旧処理中 (Teardown 完了から Rebuilding 完了まで) かどうか */
    bool m_recovering = false;

    /** 復旧完了ごとに増えるデバイス世代 */
    uint32_t m_deviceGeneration = 0;

    /** 復旧失敗後のリトライ待ちフレーム数 (0 になるまで pumpRecovery は何もしない) */
    int m_recoveryCooldown = 0;

    /** 復旧時に再構築する GraphicsContext のリスト (非所有) */
    std::vector<GraphicsContext*> m_contexts;

    /**
     * ロストした旧デバイス
     * stale リソースの解放が旧デバイスの API を呼ぶため、LNInstance_Terminate まで保持する。
     */
    std::vector<Ref<rhi::Device>> m_retiredDevices;
};

} // namespace ln
