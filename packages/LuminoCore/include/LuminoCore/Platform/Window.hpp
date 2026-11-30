#pragma once

#include "../Common.hpp"
#include "../Object.hpp"

namespace ln {
class GraphicsModule;
class GraphicsContext;
struct GraphicsContextDesc;
} // namespace ln

namespace ln::platform {

/** ウィンドウ作成の記述子です。 */
struct WindowDesc {
    std::string title = "Lumino";
    uint32_t width = 1280;
    uint32_t height = 720;
    bool resizable = false;
    /**
     * 紐づける HTML canvas の CSS セレクタ (例: "#my_canvas")
     * Web 専用 (デスクトップビルドでは無視される)
     */
    std::string canvasSelector;
};

/** プラットフォーム固有のウィンドウハンドルです。 */
struct NativeWindowHandle {
    void* glfwWindow = nullptr;
    /**
     * canvas の CSS セレクタ (Web 専用)
     * Impl 側で保持している文字列へのポインタで、PlatformWindow の寿命内で有効。
     */
    const char* canvasSelector = nullptr;
};

/** プラットフォームのウィンドウを抽象化します。 */
class PlatformWindow : public ln::Object {
public:
    ~PlatformWindow() override;

    PlatformWindow(const PlatformWindow&) = delete;
    PlatformWindow& operator=(const PlatformWindow&) = delete;

    /** グラフィックスコンテキストを紐づけたウィンドウを作成します。 */
    static Result<Ref<PlatformWindow>> create(GraphicsModule* module, const WindowDesc& desc, const GraphicsContextDesc& gfxDesc);

    /** イベントをポーリングします。(ウィンドウを閉じるべきなら false を返す) */
    bool processEvents();

    /** ネイティブウィンドウハンドルを取得します。 */
    NativeWindowHandle nativeHandle() const;

    /** フレームバッファのサイズ (ピクセル) を取得します。 */
    void framebufferSize(uint32_t& width, uint32_t& height) const;

    /** 紐づいたグラフィックスコンテキストを取得します。(nullptr の場合もある) */
    GraphicsContext* graphicsContext() const;

private:
    PlatformWindow() = default;

    struct Impl;
    Impl* m_impl = nullptr;
};

} // namespace ln::platform
