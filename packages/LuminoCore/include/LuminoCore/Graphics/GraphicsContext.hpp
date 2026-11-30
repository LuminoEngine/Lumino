#pragma once
#include "../Common.hpp"
#include "../Object.hpp"
#include "rhi/Rhi.hpp"
#include "PipelineCache.hpp"
#include "Renderer.hpp"
#if !defined(__EMSCRIPTEN__)
#include "DebugPrint.hpp"
#endif
#include "../Platform/Window.hpp"

namespace ln {
class GraphicsModule;
class Texture;

/** GraphicsContext を作成するための記述子です。 */
struct GraphicsContextDesc {
    //rhi::TextureFormat colorFormat = rhi::TextureFormat::BGRA8UnormSrgb;
    bool vsync = false;
};

/** GraphicsContext::beginFrame() が返す、フレームごとの描画ターゲットです。 */
struct FramebufferInfo {
    Ref<Texture> colorTexture;
    Ref<Texture> depthTexture;
};

/**
 * RHI デバイス、スワップチェーン、深度バッファの管理をまとめたグラフィックスコンテキストです。
 *
 * PlatformWindow が作成し、PlatformWindow::graphicsContext() でアクセスします。
 * 作成経路は createForWindow() と createFromCanvas() です。
 * 作成後のレンダリングコードは作成経路にかかわらず同一です。
 * TODO: 外部への組み込み用に createExternal() を用意したい
 */
class GraphicsContext : public Object {
public:

    ~GraphicsContext() override;

    /** 既存のウィンドウ用のグラフィックスコンテキストを作成します。 */
    static Result<Ref<GraphicsContext>> createForWindow(
        GraphicsModule* module,
        platform::PlatformWindow* window,
        const GraphicsContextDesc& desc);

    /** HTML canvas からグラフィックスコンテキストを作成します。(Web のみ) */
    static Result<Ref<GraphicsContext>> createForCanvas(
        GraphicsModule* module,
        const std::string& canvasSelector,
        uint32_t width,
        uint32_t height,
        const GraphicsContextDesc& desc);

    // 将来の作成経路
    // static Result<Ref<GraphicsContext>> createExternal(const ExternalContextDesc& desc);

    /**
     * 次のバックバッファを取得し、フレームのターゲットを準備します。
     * width/height で現在の描画先サイズを指定します。
     * 前フレームと異なる場合、SwapChain と深度バッファをリサイズします。
     */
    Result<const FramebufferInfo*> beginFrame(uint32_t width, uint32_t height);
    const FramebufferInfo* currentFramebuffer() const;

    /**
     * デバイスロストの自動復旧のため、GPU リソースを解放します。
     * GraphicsModule::pumpRecovery から呼ばれます。
     * 複数回呼んでも安全です。
     */
    void teardownForDeviceRecovery();

    /**
     * デバイスロストの自動復旧のため、新しいデバイス上で GPU リソースを再構築します。
     * GraphicsModule::pumpRecovery から呼ばれます。
     */
    Result<void> rebuildAfterDeviceRecovery();

    /** 現在のフレームをプレゼントします。 */
    void endFrame();

    /**
     * 現在のフレームのバックバッファをキャプチャするよう要求します。
     * endFrame() の前に呼び出してください。
     *
     * 実際の読み戻しは present() 直前 (endFrame() 内) に行います。
     * present() の後はスワップチェーンイメージを使用できないためです。(VUID UNASSIGNED-non-acquired-swapchain-image-used)
     * 要求したフレームだけ読み戻します。
     */
    void requestCaptureBackbuffer();

    /**
     * endFrame() で読み戻されたバックバッファの内容を確定させます。
     * endFrame() の後に呼び出してください。
     * captureBuffer() で取得できるピクセルデータは、次のキャプチャまで有効です。
     * 事前に requestCaptureBackbuffer() を呼んでいない場合はエラーを返します。
     */
    Result<void> captureBackbuffer();

    /** 最後の captureBackbuffer() でキャプチャしたピクセルデータを取得します。 */
    const std::vector<uint8_t>& captureBuffer() const { return m_captureBuffer; }

    void waitIdle();

    /** RHI デバイスを所有する GraphicsModule を取得します。 */
    GraphicsModule* module() const { return m_module; }

    /** RHI デバイスを取得します。(CoreInstance が所有) */
    rhi::Device* device() const;

    /** パイプラインキャッシュを取得します。 */
    PipelineCache* pipelineCache() const { return m_pipelineCache.get(); }

    /** スワップチェーンのカラーフォーマットを取得します。 */
    rhi::TextureFormat colorFormat() const { return m_colorFormat; }

    /** デプスフォーマットを取得します。 */
    rhi::TextureFormat depthFormat() const { return m_depthFormat; }

    /** 現在のフレームバッファの幅 (ピクセル) を取得します。 */
    uint32_t width() const { return m_width; }

    /** 現在のフレームバッファの高さ (ピクセル) を取得します。 */
    uint32_t height() const { return m_height; }

    /** インフライトフレーム数を取得します。 */
    uint32_t maxFramesInFlight() const;

    rhi::CommandBuffer* currentCommandBuffer() const;

    /** このコンテキストが所有する Renderer を取得します。 */
    Renderer* renderer() const { return m_renderer.get(); }

#if !defined(__EMSCRIPTEN__)
    /** このコンテキストが所有するデバッグ表示ヘルパーを取得します。 */
    DebugPrint* debugPrint() { return m_debugPrint.get(); }
#endif

    /**
     * 現在のフレームのオーバーレイ描画用にデバッグ文字列をキューへ追加します。
     * DebugPrint を利用できない場合は無視されます。
     */
    void debugPrintText(const char* str);

    /** DebugPrint サブシステムを初期化 (または再初期化) します。 */
    Result<void> initDebugPrint();

    /** 直前に完了したフレームのフレーム時間 (ミリ秒) を取得します。 */
    float lastFrameTimeMs() const { return m_lastFrameTimeMs; }

    /** 秒間フレーム数を取得します。(直前に完了したフレームから算出) */
    float fps() const { return m_fps; }

    /**
     * endFrame() を完了したフレームの累計数を取得します。
     * beginFrame() が null を返したフレームは数えません。
     */
    uint32_t frameCount() const { return m_frameCount; }

    // フレームスコープの一時状態 (beginFrame から endFrame の間で有効)
    rhi::CommandBuffer*        m_currentCmd         = nullptr;
    rhi::RenderPass*           m_currentPass        = nullptr;

private:

    GraphicsContext();

    // present() 直前に現在のバックバッファを m_captureBuffer へ読み戻す
    Result<void> captureBackbufferInternal();

    GraphicsModule* m_module;
    platform::PlatformWindow* m_window = nullptr; // 非所有
    Ref<rhi::SwapChain> m_swapChain;
    std::vector<FramebufferInfo> m_framebuffers; // SwapChain Image ごとに 1 つ

#if !defined(__EMSCRIPTEN__)
    Ref<DebugPrint> m_debugPrint;
#endif

    // フレーム時間の計測
    using Clock = std::chrono::high_resolution_clock;
    Clock::time_point m_frameBeginTime = {};
    bool              m_firstFrame     = true;
    float             m_lastFrameTimeMs = 0.0f;
    float             m_fps             = 0.0f;
    uint32_t          m_frameCount      = 0;
    bool                 m_captureRequested = false; // 今フレームのキャプチャ要求
    bool                 m_captureValid     = false; // m_captureBuffer に有効な内容があるか
    std::vector<uint8_t> m_captureBuffer;
    rhi::TextureFormat m_colorFormat = rhi::TextureFormat::Undefined; // SwapChain 作成時に確定する
    rhi::TextureFormat m_depthFormat = rhi::TextureFormat::Depth24Stencil8;
    uint32_t m_width = 0;
    uint32_t m_height = 0;
    std::unique_ptr<PipelineCache> m_pipelineCache;
    Ref<Renderer> m_renderer;

    // デバイスロスト復旧時に SwapChain を作り直すための生成情報
    std::string m_canvasSelector; // Web のみ
    bool m_vsync = false;
};

} // namespace ln
