#include "pch.hpp"
#include <cstdio>
#include <cstring>
#include <unordered_map>
#include <LuminoBase.hpp>
#include <LuminoCore/CoreInstance.hpp>
#include <LuminoCore/Object.hpp>
#include <LuminoCore/Runtime/ObjectRegistry.hpp>
#include <LuminoCore/Platform/Window.hpp>
#include <LuminoCore/Graphics/GraphicsModule.hpp>
#include <LuminoCore/Graphics/GraphicsContext.hpp>
#include <LuminoCore/Graphics/Texture2D.hpp>
#include <LuminoCore/Graphics/rhi/Rhi.hpp>
#include <LuminoC/lumino.h>

#include <LuminoCore/Graphics/TextureLoader.hpp>
#include <LuminoCore/Graphics/Material.hpp>
#include <LuminoCore/Graphics/Shader.hpp>
#include <stb_image.h>
#include <LuminoCore/Graphics/Mesh.hpp>
#include <LuminoCore/Graphics/Renderer.hpp>
#include <LuminoCore/Graphics/Camera.hpp>
#include <LuminoCore/Graphics/Transform.hpp>
#include <LuminoCore/Graphics/Batch.hpp>
#include <LuminoCore/Graphics/Particle.hpp>

//------------------------------------------------------------------------------
// 内部ヘルパ
//------------------------------------------------------------------------------

// ランタイム未初期化なら LN_RUNTIME_UNINITIALIZED を返す
// 通過後は ln::CoreInstance::instance() が非 null
#define LN_REQUIRE_RUNTIME() do { if (!ln::CoreInstance::instance()) return LN_RUNTIME_UNINITIALIZED; } while (0)

namespace {

#ifdef __EMSCRIPTEN__
//-----------------------------------------------------------------------------
// Wasm: ログを stdout に流し、Emscripten 経由でブラウザの console.log へ転送する
//
// 出力書式 "[Lumino][X] file:line message" は luminojs 側がパースしている (Logger.ts の NATIVE_LOG_PREFIX)
// 書式を変更するときは両方を同時に変更すること
//-----------------------------------------------------------------------------
void luminoLogToStdout(LNLogLevel level, const char* file, int line,
                       const char* /*func*/, const char* message) {
    const char* levelStr = "?";
    switch (level) {
        case LN_LOG_LEVEL_TRACE:   levelStr = "T"; break;
        case LN_LOG_LEVEL_DEBUG:   levelStr = "D"; break;
        case LN_LOG_LEVEL_VERBOSE: levelStr = "V"; break;
        case LN_LOG_LEVEL_INFO:    levelStr = "I"; break;
        case LN_LOG_LEVEL_WARNING: levelStr = "W"; break;
        case LN_LOG_LEVEL_ERROR:   levelStr = "E"; break;
        case LN_LOG_LEVEL_FATAL:   levelStr = "F"; break;
        default: break;
    }
    std::printf("[Lumino][%s] %s:%d %s\n", levelStr, file ? file : "?", line, message ? message : "");
}

bool s_loggerInstalled = false;

// LNLogger_SetLevel で先に設定された値を上書きしないよう、ログレベルはここでは変更しない
void ensureLoggerInstalled() {
    if (s_loggerInstalled) return;
    ln::Logger::setCallback(&luminoLogToStdout);
    s_loggerInstalled = true;
}
#endif // __EMSCRIPTEN__

//-----------------------------------------------------------------------------
// ハンドル管理のための値型ラッパー
//-----------------------------------------------------------------------------

/** 値型の Camera をハンドルで管理するためのラッパーです。 */
class CameraObject : public ln::Object {
public:
    ln::Camera camera;
};

/** LNTransform を ln::Transform に変換します。(null なら単位変換) */
ln::Transform toLnTransform(const LNTransform* transform) {
    ln::Transform xform;
    if (transform) {
        xform.position = {transform->posX, transform->posY, transform->posZ};
        xform.rotation = ln::Quaternion{transform->rotX, transform->rotY, transform->rotZ, transform->rotW};
        xform.scale    = {transform->scaleX, transform->scaleY, transform->scaleZ};
    }
    return xform;
}

/** LNMatrix を ln::Matrix4x4 に変換します。(null なら単位行列) */
ln::Matrix4x4 toLnMatrix(const LNMatrix* matrix) {
    if (!matrix) return ln::Matrix4x4::identity();
    ln::Matrix4x4 m;
    std::memcpy(m.m, matrix->m, sizeof(float) * 16);
    return m;
}

//-----------------------------------------------------------------------------
// 共通: Object ハンドルのヘルパ
//-----------------------------------------------------------------------------

/**
 * Object を登録して LNHandle を返します。(登録済みなら既存の LNHandle を返す)
 *
 * Object の所有権をクライアントに渡すときに使います。
 * クライアントは LNObject_Release でオブジェクトを解放する必要があります。
 */
LNHandle wrapObjectFromCreate(ln::Object* object) {
    auto* instance = ln::CoreInstance::instance();
    if (!instance) return LN_NULL_HANDLE;
    LNHandle handle = instance->objectRegistry()->registerObject(object);
    object->addRef();
    // 作成時点のデバイス世代を記録する
    // デバイスロスト復旧後、世代が一致しないオブジェクトは stale として描画からスキップされる
    if (auto* module = instance->graphicsModule()) {
        object->setDeviceGeneration(module->deviceGeneration());
    }
    return handle;
}

/**
 * Object を登録して LNHandle を返します。(登録済みなら既存の LNHandle を返す)
 *
 * Object の所有権をクライアントに渡さないときに使います。(GraphicsContext が所有する Renderer など)
 */
LNHandle wrapObjectFromGet(ln::Object* object) {
    auto* instance = ln::CoreInstance::instance();
    if (!instance) return LN_NULL_HANDLE;
    if (auto* module = instance->graphicsModule()) {
        object->setDeviceGeneration(module->deviceGeneration());
    }
    // registerObject は常に新しいスロットを確保するため、毎フレーム呼ばれる箇所で使うとスロットが枯渇する
    return instance->objectRegistry()->wrapOrRegisterObject(object);
}

template<typename T, typename H>
T* resolveObject(H handle) {
    auto* instance = ln::CoreInstance::instance();
    if (!instance) return nullptr;
    return instance->objectRegistry()->resolve<T>(handle);
}

//-----------------------------------------------------------------------------
// 共通: デバイスロストのヘルパ
//-----------------------------------------------------------------------------

/**
 * デバイスロスト中 (自動復旧中を含む) かどうかを判定します。
 *
 * GPU 依存の C API はこれが true の間 LN_ERROR_DEVICE_LOST を返し、RHI には触れません。
 * ランタイム未初期化の場合は false を返します。
 */
bool isDeviceLostNow() {
    auto* instance = ln::CoreInstance::instance();
    if (!instance) return false;
    auto* module = instance->graphicsModule();
    return module && module->deviceState() != ln::GraphicsModule::DeviceState::Running;
}

/** ln::Error のエラーコードを LNResult に変換します。 */
LNResult toLNResult(const ln::Error& error) {
    switch (error.code) {
        case ln::ErrorCode::DeviceLost:      return LN_ERROR_DEVICE_LOST;
        case ln::ErrorCode::InvalidArgument: return LN_ERROR_INVALID_ARGUMENT;
        case ln::ErrorCode::NotSupported:    return LN_ERROR_NOT_SUPPORTED;
        case ln::ErrorCode::NotInitialized:  return LN_RUNTIME_UNINITIALIZED;
        default:                             return LN_ERROR_UNKNOWN;
    }
}

/**
 * デバイスロスト復旧をまたいだ stale リソースかどうかを判定します。
 *
 * stale リソースは旧デバイスの GPU リソースを参照しているため、描画に使用してはなりません。
 * LNObject_Release による解放は常に安全です。
 */
bool isStaleResource(const ln::Object* obj) {
    auto* instance = ln::CoreInstance::instance();
    if (!instance || !obj) return false;
    auto* module = instance->graphicsModule();
    return module && obj->deviceGeneration() != module->deviceGeneration();
}

/** stale リソースの使用をスキップしたことを警告します。(プロセス内で一度だけ) */
void warnStaleResourceSkipped(const char* what) {
    static bool warned = false;
    if (!warned) {
        warned = true;
        LN_LOG_WARNING(
            "Stale resource (created before device recovery) passed to %s. "
            "The operation was skipped. Release and recreate resources after device lost.",
            what ? what : "?");
    }
}

//-----------------------------------------------------------------------------
// 共通: RHI のヘルパ
//-----------------------------------------------------------------------------

/** LNLoadOp を rhi::LoadOp に変換します。 */
ln::rhi::LoadOp toRhiLoadOp(LNLoadOp op) {
    switch (op) {
        case LN_LOAD_OP_LOAD:      return ln::rhi::LoadOp::Load;
        case LN_LOAD_OP_DONT_CARE: return ln::rhi::LoadOp::DontCare;
        case LN_LOAD_OP_CLEAR:
        default:                   return ln::rhi::LoadOp::Clear;
    }
}

ln::SortMode toLnSortMode(LNSortMode mode) {
    switch (mode) {
        case LN_SORT_MODE_FRONT_TO_BACK: return ln::SortMode::FrontToBack;
        case LN_SORT_MODE_BACK_TO_FRONT: return ln::SortMode::BackToFront;
        case LN_SORT_MODE_STABLE:
        default:                         return ln::SortMode::Stable;
    }
}

} // namespace

//------------------------------------------------------------------------------
// テスト
//------------------------------------------------------------------------------

int32_t LNHelloTest(int32_t value) {
    std::printf("Lumino HelloTest: %d\n", value);
    return value;
}

//------------------------------------------------------------------------------
// LNBuildInfo
//------------------------------------------------------------------------------

const char* LNBuildInfo_GetBuildTimestamp() {
    static const char kTimestamp[] = __DATE__ " " __TIME__;
    return kTimestamp;
}

//------------------------------------------------------------------------------
// LNLogger
//------------------------------------------------------------------------------

LNResult LNLogger_SetLevel(LNLogLevel level) {
    if (level < LN_LOG_LEVEL_TRACE || level > LN_LOG_LEVEL_DISABLE) {
        return LN_ERROR_INVALID_ARGUMENT;
    }
#ifdef __EMSCRIPTEN__
    // 初期化前に呼ばれても console へ出力されるよう、ここでもコールバックを登録する
    ensureLoggerInstalled();
#endif
    ln::Logger::setLevel(level);
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNInstance
//------------------------------------------------------------------------------

LNResult LNInstance_Initialize(const LNInstanceInitializeSettings* settings) {
#ifdef __EMSCRIPTEN__
    ensureLoggerInstalled();
#endif
    LN_LOG_TRACE("LNInstance_Initialize: called");

    ln::CoreInstance::Settings s = {};
    if (settings) {
        s.enableValidation = settings->enableValidation;
        if (settings->canvasSelector) {
            s.canvasSelector = settings->canvasSelector;
        }
        switch (settings->preferredBackend) {
            case LN_GRAPHICS_BACKEND_VULKAN:
                s.preferredBackend = ln::rhi::Backend::Vulkan;
                break;
            case LN_GRAPHICS_BACKEND_WEBGPU:
                s.preferredBackend = ln::rhi::Backend::WebGPU;
                break;
            case LN_GRAPHICS_BACKEND_WEBGL2:
                s.preferredBackend = ln::rhi::Backend::WebGL2;
                break;
            case LN_GRAPHICS_BACKEND_DEFAULT:
            default:
#ifdef __EMSCRIPTEN__
                s.preferredBackend = ln::rhi::Backend::WebGPU;
#else
                s.preferredBackend = ln::rhi::Backend::Vulkan;
#endif
                break;
        }
    }

    auto result = ln::CoreInstance::initialize(s);
    if (!result) {
        LN_LOG_ERROR("LNInstance_Initialize: FAILED");
        return LN_ERROR_UNKNOWN;
    }

    LN_LOG_TRACE("LNInstance_Initialize: success");
    return LN_OK;
}

void LNInstance_Terminate() {
#ifdef __EMSCRIPTEN__
    ensureLoggerInstalled();
#endif
    LN_LOG_TRACE("LNInstance_Terminate: called");
    ln::CoreInstance::terminate();
    LN_LOG_TRACE("LNInstance_Terminate: success");
}

//------------------------------------------------------------------------------
// LNObject
//------------------------------------------------------------------------------

LNResult LNObject_Release(LNHandle handle) {
    LN_REQUIRE_RUNTIME();
    if (handle == LN_NULL_HANDLE) return LN_ERROR_INVALID_HANDLE;

    if (!ln::CoreInstance::instance()->objectRegistry()->release(handle)) {
        return LN_ERROR_INVALID_HANDLE;
    }
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNTexture2D
//------------------------------------------------------------------------------

LNResult LNTexture2D_Create(
    uint32_t width,
    uint32_t height,
    uint32_t format,
    LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();

    auto texture = ln::Ref<ln::Texture>::adopt(new ln::Texture(
        width,
        height,
        static_cast<ln::rhi::TextureFormat>(format)));

    *outHandle = wrapObjectFromCreate(texture.get());
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNWindow
//------------------------------------------------------------------------------

LNResult LNWindow_Create(
    const char* title,
    uint32_t width,
    uint32_t height,
    LNHandle* outHandle) {
#ifdef __EMSCRIPTEN__
    // Wasm ビルドでは GLFW ベースの Window は作成できない
    (void)title;
    (void)width;
    (void)height;
    if (outHandle) {
        *outHandle = LN_NULL_HANDLE;
    }
    return LN_ERROR_UNKNOWN;
#else
    if (!outHandle) {
        return LN_ERROR_INVALID_ARGUMENT;
    }
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    ln::platform::WindowDesc winDesc;
    winDesc.title = title ? title : "Lumino";
    winDesc.width = width;
    winDesc.height = height;

    ln::GraphicsContextDesc gfxDesc;
    auto windowResult = ln::platform::PlatformWindow::create(ln::CoreInstance::instance()->graphicsModule(),
        winDesc,
        gfxDesc);
    if (!windowResult) {
        return LN_ERROR_UNKNOWN;
    }

    *outHandle = wrapObjectFromCreate(windowResult->get());
    return LN_OK;
#endif
}

LNResult LNWindow_CreateFromCanvas(
    const char* canvasSelector,
    uint32_t width,
    uint32_t height,
    LNHandle* outHandle) {
#ifdef __EMSCRIPTEN__
    if (!canvasSelector || !outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    ln::platform::WindowDesc winDesc;
    winDesc.canvasSelector = canvasSelector;
    winDesc.width = width;
    winDesc.height = height;

    ln::GraphicsContextDesc gfxDesc;
    auto windowResult = ln::platform::PlatformWindow::create(
        ln::CoreInstance::instance()->graphicsModule(), winDesc, gfxDesc);
    if (!windowResult) {
        return LN_ERROR_UNKNOWN;
    }

    *outHandle = wrapObjectFromCreate(windowResult->get());
    return LN_OK;
#else
    // Desktop では canvas ベースの Window は作成できない
    (void)canvasSelector;
    (void)width;
    (void)height;
    if (outHandle) {
        *outHandle = LN_NULL_HANDLE;
    }
    return LN_ERROR_UNKNOWN;
#endif
}

LNResult LNWindow_ProcessEvents(LNHandle handle, LNBool* outQuit) {
    if (!outQuit) return LN_ERROR_INVALID_ARGUMENT;
    *outQuit = LN_FALSE;

    LN_REQUIRE_RUNTIME();

    auto* obj = resolveObject<ln::platform::PlatformWindow>(handle);
    if (!obj) {
        return LN_ERROR_INVALID_HANDLE;
    }

    *outQuit = obj->processEvents() ? LN_FALSE : LN_TRUE;
    return LN_OK;
}

LNResult LNWindow_GetGraphicsContext(LNHandle window, LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();

    auto* obj = resolveObject<ln::platform::PlatformWindow>(window);
    if (!obj) {
        return LN_ERROR_INVALID_HANDLE;
    }

    ln::GraphicsContext* ctx = obj->graphicsContext();
    if (!ctx) {
        return LN_ERROR_UNKNOWN;
    }

    *outHandle = wrapObjectFromGet(ctx);
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNGraphicsContext
//------------------------------------------------------------------------------

LNResult LNGraphicsContext_BeginFrame(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    LNHandle* outRenderer,
    LNHandle* outColorBuffer,
    LNHandle* outDepthBuffer) {
    if (!outRenderer || !outColorBuffer || !outDepthBuffer) return LN_ERROR_INVALID_ARGUMENT;
    *outRenderer = LN_NULL_HANDLE;
    *outColorBuffer = LN_NULL_HANDLE;
    *outDepthBuffer = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();

    // デバイスロスト中は自動復旧を 1 ステップ進める
    // 復旧が完了していなければ RHI に触れずに LN_ERROR_DEVICE_LOST を返す
    if (isDeviceLostNow()) {
        auto* module = ln::CoreInstance::instance()->graphicsModule();
        module->pumpRecovery();
        if (module->deviceState() != ln::GraphicsModule::DeviceState::Running) {
            return LN_ERROR_DEVICE_LOST;
        }
        // 復旧完了。このままフレームを開始する
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto frameResult = ctx->beginFrame(width, height);
    if (!frameResult) {
        // acquire 中にロストを検知した場合も LN_ERROR_DEVICE_LOST を返す
        if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;
        return toLNResult(frameResult.error());
    }

    ctx->m_currentCmd = ctx->currentCommandBuffer();
    if (!ctx->m_currentCmd) {
        return LN_ERROR_UNKNOWN;
    }

    auto* renderer = ctx->renderer();
    renderer->beginFrame();
    *outRenderer = wrapObjectFromGet(renderer);

    const ln::FramebufferInfo* fb = ctx->currentFramebuffer();
    *outColorBuffer = wrapObjectFromGet(fb->colorTexture.get());
    *outDepthBuffer = wrapObjectFromGet(fb->depthTexture.get());
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNRenderPassDesc
//------------------------------------------------------------------------------

void LNRenderPassDesc_Init(LNRenderPassDesc* desc) {
    if (!desc) return;
    std::memset(desc, 0, sizeof(*desc));
    desc->depthStencil.clearDepth = 1.0f;
    // LN_LOAD_OP_CLEAR == 0 なので loadOp はゼロ初期化でよい
}

//------------------------------------------------------------------------------
// LNGraphicsContext (続き)
//------------------------------------------------------------------------------

LNResult LNGraphicsContext_RequestCaptureBackbuffer(LNHandle graphicsContext) {
#ifdef __EMSCRIPTEN__
    // Web (WASM) ビルドでは非対応。
    (void)graphicsContext;
    return LN_ERROR_NOT_SUPPORTED;
#else
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    ctx->requestCaptureBackbuffer();
    return LN_OK;
#endif // __EMSCRIPTEN__
}

LNResult LNGraphicsContext_CaptureBackbuffer(
    LNHandle graphicsContext,
    const uint8_t** outData,
    int32_t* outWidth,
    int32_t* outHeight) {
    if (!outData || !outWidth || !outHeight) return LN_ERROR_INVALID_ARGUMENT;

#ifdef __EMSCRIPTEN__
    // Web (WASM) ビルドでは非対応。
    (void)graphicsContext;
    *outData = nullptr;
    *outWidth = 0;
    *outHeight = 0;
    return LN_ERROR_NOT_SUPPORTED;
#else
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto result = ctx->captureBackbuffer();
    if (!result) {
        return LN_ERROR_UNKNOWN;
    }

    const auto& pixels = ctx->captureBuffer();
    *outData = pixels.data();
    *outWidth = static_cast<int32_t>(ctx->width());
    *outHeight = static_cast<int32_t>(ctx->height());
    return LN_OK;
#endif // __EMSCRIPTEN__
}

LNResult LNGraphicsContext_WaitIdle(LNHandle graphicsContext) {
#ifdef __EMSCRIPTEN__
    // Web (WASM) ビルドでは非対応。
    (void)graphicsContext;
    return LN_ERROR_NOT_SUPPORTED;
#else
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }
    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }
    ctx->waitIdle();
    return LN_OK;
#endif // __EMSCRIPTEN__
}

LNResult LNGraphicsContext_EndFrame(LNHandle graphicsContext) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;
    if (graphicsContext == LN_NULL_HANDLE) return LN_ERROR_INVALID_HANDLE;

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) return LN_ERROR_INVALID_HANDLE;

    if (!ctx->m_currentCmd) return LN_ERROR_INVALID_HANDLE;

    // DebugPrint オーバーレイ描画
#if !defined(__EMSCRIPTEN__)
    auto* dp = ctx->debugPrint();
    if (dp) {
        (void)dp->render(ctx); // オーバーレイのエラーは無視する
    }
#endif

    // GPU コマンド送信
    ctx->renderer()->endFrame();
    ctx->m_currentCmd = nullptr;

    // Present と FPS 統計の更新
    ctx->endFrame();
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNDebug
//------------------------------------------------------------------------------

// 蓄積済みのカウンタを読むだけで GPU API を呼ばないので、wasm32 でも使える
// デバイスロスト中もロスト直前の値を読めるよう、LN_ERROR_DEVICE_LOST は返さない
LNResult LNDebug_GetGraphicsProfiler(LNHandle graphicsContext, LNGraphicsProfiler* outProfiler) {
    if (!outProfiler) return LN_ERROR_INVALID_ARGUMENT;

    LN_REQUIRE_RUNTIME();

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) return LN_ERROR_INVALID_HANDLE;

    // デバイスロスト復旧中は Renderer が作り直されるまで null になり得る
    auto* renderer = ctx->renderer();
    outProfiler->drawCallCount   = renderer ? static_cast<int32_t>(renderer->drawCallCount()) : 0;
    outProfiler->fps             = ctx->fps();
    outProfiler->lastFrameTimeMs = ctx->lastFrameTimeMs();
    // シェーダパス数はプロセス全体の生存数 (GraphicsContext には依存しない)
    outProfiler->shaderPassCount = ln::ShaderPass::liveCount();
    outProfiler->materialCacheCount =
        renderer ? static_cast<int32_t>(renderer->materialCacheSize()) : 0;
    outProfiler->frameCount = ctx->frameCount();
    return LN_OK;
}

//------------------------------------------------------------------------------
// ABI レイアウト同期の表明 (wasm32)
//
// 下記の構造体サイズは luminojs/src/types.ts の SIZEOF_* 定数と一致していなければならない
// lumino.h の構造体を変更した場合は、TS 側の SIZEOF_* とシリアライズ処理も更新すること
// ずれるとヒープ外読み書き (未定義動作) になる
//
// 実行時にも LNDebug_GetStructSize と Runtime.initialize() で照合される
// 構造体サイズはポインタ幅に依存するため、wasm32 でのみ表明する
//------------------------------------------------------------------------------
#ifdef __EMSCRIPTEN__
static_assert(sizeof(LNInstanceInitializeSettings) == 12,
    "LNInstanceInitializeSettings layout changed. Update SIZEOF_INSTANCE_INIT_SETTINGS in types.ts");
static_assert(sizeof(LNColorAttachmentDesc) == 24,
    "LNColorAttachmentDesc layout changed. Update SIZEOF_COLOR_ATTACHMENT_DESC in types.ts");
static_assert(sizeof(LNDepthStencilAttachmentDesc) == 20,
    "LNDepthStencilAttachmentDesc layout changed. Update SIZEOF_DEPTH_STENCIL_ATTACHMENT_DESC in types.ts");
static_assert(sizeof(LNRenderPassDesc) == 128,
    "LNRenderPassDesc layout changed. Update SIZEOF_RENDER_PASS_DESC in types.ts and _serializeDesc in Renderer.ts");
static_assert(sizeof(LNVertex) == 64,
    "LNVertex layout changed. Update SIZEOF_VERTEX in types.ts");
static_assert(sizeof(LNSubMesh) == 12,
    "LNSubMesh layout changed. Update SIZEOF_SUBMESH in types.ts");
static_assert(sizeof(LNTransform) == 40,
    "LNTransform layout changed. Update SIZEOF_TRANSFORM in types.ts");
static_assert(sizeof(LNMatrix) == 64,
    "LNMatrix layout changed. Update SIZEOF_MATRIX in types.ts");
static_assert(sizeof(LNGraphicsProfiler) == 24,
    "LNGraphicsProfiler layout changed. Update the reader on the binding side");
static_assert(sizeof(LNParticleWorldSettings) == 12,
    "LNParticleWorldSettings layout changed. Update SIZEOF_PARTICLE_WORLD_SETTINGS in types.ts");
static_assert(sizeof(LNParticleInstanceState) == 12,
    "LNParticleInstanceState layout changed. Update the reader in ParticleWorld.ts");
static_assert(sizeof(LNParticleWorldSharedState) == 12,
    "LNParticleWorldSharedState layout changed. Update the reader in ParticleWorld.ts");
#endif // __EMSCRIPTEN__

// LNDebug_GetStructSize はランタイムに依存しないため、wasm32 でも使える
LNResult LNDebug_GetStructSize(const char* structName, uint32_t* outSize) {
    if (!structName || !outSize) return LN_ERROR_INVALID_ARGUMENT;

    // 構造体名 -> sizeof の対応表
    // lumino.h に公開構造体を追加したら、ここと types.ts の SIZEOF_* の双方に追加すること
    struct StructSizeEntry {
        const char* name;
        uint32_t    size;
    };
    static const StructSizeEntry table[] = {
        { "LNInstanceInitializeSettings", static_cast<uint32_t>(sizeof(LNInstanceInitializeSettings)) },
        { "LNColorAttachmentDesc",        static_cast<uint32_t>(sizeof(LNColorAttachmentDesc)) },
        { "LNDepthStencilAttachmentDesc", static_cast<uint32_t>(sizeof(LNDepthStencilAttachmentDesc)) },
        { "LNRenderPassDesc",             static_cast<uint32_t>(sizeof(LNRenderPassDesc)) },
        { "LNVertex",                     static_cast<uint32_t>(sizeof(LNVertex)) },
        { "LNSubMesh",                    static_cast<uint32_t>(sizeof(LNSubMesh)) },
        { "LNTransform",                  static_cast<uint32_t>(sizeof(LNTransform)) },
        { "LNMatrix",                     static_cast<uint32_t>(sizeof(LNMatrix)) },
        { "LNGraphicsProfiler",           static_cast<uint32_t>(sizeof(LNGraphicsProfiler)) },
        { "LNParticleWorldSettings",      static_cast<uint32_t>(sizeof(LNParticleWorldSettings)) },
        { "LNParticleInstanceState",      static_cast<uint32_t>(sizeof(LNParticleInstanceState)) },
        { "LNParticleWorldSharedState",   static_cast<uint32_t>(sizeof(LNParticleWorldSharedState)) },
    };

    for (const auto& entry : table) {
        if (std::strcmp(structName, entry.name) == 0) {
            *outSize = entry.size;
            return LN_OK;
        }
    }
    // 未知の構造体名
    return LN_ERROR_INVALID_ARGUMENT;
}

LNResult LNDebug_SimulateDeviceLost(LNBool deep) {
    LN_REQUIRE_RUNTIME();

    auto* device = ln::CoreInstance::instance()->rhiDevice();
    if (!device) return LN_ERROR_UNKNOWN;

    device->debugSimulateDeviceLost(deep != LN_FALSE);
    return LN_OK;
}

#ifndef __EMSCRIPTEN__
LNResult LNDebug_Print(LNHandle graphicsContext, const char* str) {
    if (!str) return LN_ERROR_INVALID_ARGUMENT;

    LN_REQUIRE_RUNTIME();

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) return LN_ERROR_INVALID_HANDLE;

    ctx->debugPrintText(str);
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNTexture2D (ファイル読み込み)
//------------------------------------------------------------------------------

LNResult LNTexture2D_LoadFromFile(
    LNHandle graphicsContext,
    const char* filePath,
    LNHandle* outHandle) {
    if (!outHandle || !filePath) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto texResult = ln::TextureLoader::loadFromFile(ctx->device(), filePath);
    if (!texResult) {
        return LN_ERROR_UNKNOWN;
    }

    auto rhiTexture = std::move(*texResult);
    // TODO: rhi::Texture にアクセサがあれば実際の幅/高さを取り出す
    auto texture = ln::Ref<ln::Texture>::adopt(
        new ln::Texture(std::move(rhiTexture), 0, 0));
    *outHandle = wrapObjectFromCreate(texture.get());
    return LN_OK;
}
#endif // !__EMSCRIPTEN__

LNResult LNTexture2D_LoadFromMemory(
    LNHandle graphicsContext,
    const void* data,
    uint32_t size,
    LNHandle* outHandle) {
    if (!outHandle || !data || size == 0) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto texResult = ln::TextureLoader::loadFromMemory(
        ctx->device(), static_cast<const uint8_t*>(data), static_cast<size_t>(size));
    if (!texResult) {
        return LN_ERROR_UNKNOWN;
    }

    auto rhiTexture = std::move(*texResult);
    auto texture = ln::Ref<ln::Texture>::adopt(
        new ln::Texture(std::move(rhiTexture), 0, 0));
    *outHandle = wrapObjectFromCreate(texture.get());
    return LN_OK;
}

LNResult LNTexture2D_CreateFromPixels(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    uint32_t format,
    const void* pixelData,
    uint32_t dataSizeBytes,
    LNHandle* outHandle) {
    if (!outHandle || !pixelData || dataSizeBytes == 0) return LN_ERROR_INVALID_ARGUMENT;
    if (width == 0 || height == 0) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    ln::rhi::TextureDesc texDesc;
    texDesc.width = width;
    texDesc.height = height;
    texDesc.format = static_cast<ln::rhi::TextureFormat>(format);
    texDesc.usage = ln::rhi::TextureUsage::Sampled | ln::rhi::TextureUsage::CopyDst;
    texDesc.initialData = pixelData;

    auto texResult = ctx->device()->createTexture(texDesc);
    if (!texResult) {
        return LN_ERROR_UNKNOWN;
    }

    auto rhiTexture = std::move(*texResult);
    auto texture = ln::Ref<ln::Texture>::adopt(
        new ln::Texture(std::move(rhiTexture),
            static_cast<int>(width), static_cast<int>(height)));
    *outHandle = wrapObjectFromCreate(texture.get());
    return LN_OK;
}

LNResult LNTexture2D_WritePixels(
    LNHandle graphicsContext,
    LNHandle texture,
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint32_t height,
    const void* pixelData,
    uint32_t dataSizeBytes) {
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) return LN_ERROR_INVALID_HANDLE;
    auto* tex = resolveObject<ln::Texture>(texture);
    if (!tex) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(tex)) {
        warnStaleResourceSkipped("texture");
        return LN_OK;
    }

    auto result = tex->writePixels(ctx->device(), x, y, width, height, pixelData, dataSizeBytes);
    if (!result) {
        return toLNResult(result.error());
    }
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNImage
//------------------------------------------------------------------------------

LNResult LNImage_DecodeFromMemory(
    const void* data,
    uint32_t size,
    uint32_t* outWidth,
    uint32_t* outHeight,
    const void** outPixels,
    uint32_t* outPixelsSize) {
    if (!data || size == 0) return LN_ERROR_INVALID_ARGUMENT;
    if (!outWidth || !outHeight || !outPixels || !outPixelsSize) {
        return LN_ERROR_INVALID_ARGUMENT;
    }

    int w = 0, h = 0, channels = 0;
    // RGBA8 に変換してデコード
    uint8_t* pixels = stbi_load_from_memory(
        static_cast<const stbi_uc*>(data),
        static_cast<int>(size),
        &w, &h, &channels, 4);
    if (!pixels) {
        return LN_ERROR_UNKNOWN;
    }

    *outWidth = static_cast<uint32_t>(w);
    *outHeight = static_cast<uint32_t>(h);
    *outPixels = pixels;
    *outPixelsSize = static_cast<uint32_t>(w) * static_cast<uint32_t>(h) * 4;
    return LN_OK;
}

LNResult LNImage_FreePixels(const void* pixels) {
    if (!pixels) return LN_ERROR_INVALID_ARGUMENT;
    stbi_image_free(const_cast<void*>(pixels));
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNShader
//------------------------------------------------------------------------------

LNResult LNShader_CreateFromCompiledShader(LNHandle graphicsContext, const void* data, uint32_t size, LNHandle* outHandle) {
    if (!data || !outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto result = ln::Shader::createFromCompiledShader(ctx, data, static_cast<size_t>(size));
    if (!result) {
        return toLNResult(result.error());
    }
    *outHandle = wrapObjectFromCreate(result->get());
    return LN_OK;
}

LNResult LNShader_CreateFromShaderSourceFile(LNHandle graphicsContext, const char* shaderFilePath, const char* searchPathOrNull, LNHandle* outHandle) {
    if (!shaderFilePath || !outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto result = ln::Shader::createFromShaderSourceFile(
        ctx,
        shaderFilePath,
        searchPathOrNull ? searchPathOrNull : "");
    if (!result) {
        return toLNResult(result.error());
    }
    *outHandle = wrapObjectFromCreate(result->get());
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNMaterial
//------------------------------------------------------------------------------

LNResult LNMaterial_CreateFromBuiltinShader(LNHandle graphicsContext, LNBuiltinShader shader, LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    ln::Result<ln::Ref<ln::Material>> matResult;
    switch (shader) {
    case LN_BUILTIN_SHADER_UNLIT:
        matResult = ln::MaterialFactory::createUnlit(ctx);
        break;
    case LN_BUILTIN_SHADER_BASIC_LIT:
        matResult = ln::MaterialFactory::createBasicLit(ctx);
        break;
    case LN_BUILTIN_SHADER_STENCIL_MASK:
        matResult = ln::MaterialFactory::createStencilMask(ctx);
        break;
    default:
        return LN_ERROR_INVALID_ARGUMENT;
    }
    if (!matResult) {
        return LN_ERROR_UNKNOWN;
    }
    *outHandle = wrapObjectFromCreate(matResult->get());
    return LN_OK;
}

LNResult LNMaterial_CreateFromShader(LNHandle shader, LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* module = ln::CoreInstance::instance()->graphicsModule();
    if (!module) {
        return LN_RUNTIME_UNINITIALIZED;
    }

    auto* sh = resolveObject<ln::Shader>(shader);
    if (!sh) {
        return LN_ERROR_INVALID_HANDLE;
    }
    // stale な Shader は旧デバイスのシェーダモジュールを参照しているため、Material を作らせない
    if (isStaleResource(sh)) {
        warnStaleResourceSkipped("shader");
        return LN_ERROR_DEVICE_LOST;
    }

    auto matResult = ln::MaterialFactory::createFromShader(module, sh);
    if (!matResult) {
        return toLNResult(matResult.error());
    }
    *outHandle = wrapObjectFromCreate(matResult->get());
    return LN_OK;
}

LNResult LNMaterial_CreateFromCompiledShader(LNHandle graphicsContext, const void* data, uint32_t size, LNHandle* outHandle) {
    if (!data || !outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto matResult = ln::MaterialFactory::createFromCompiledShader(ctx, data, static_cast<size_t>(size));
    if (!matResult) {
        return LN_ERROR_UNKNOWN;
    }
    *outHandle = wrapObjectFromCreate(matResult->get());
    return LN_OK;
}

LNResult LNMaterial_CreateFromShaderSourceFile(LNHandle graphicsContext, const char* shaderFilePath, const char* searchPathOrNull, LNHandle* outHandle) {
    if (!shaderFilePath || !outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto matResult = ln::MaterialFactory::createFromShaderSourceFile(
        ctx,
        shaderFilePath,
        searchPathOrNull ? searchPathOrNull : "");
    if (!matResult) {
        return LN_ERROR_UNKNOWN;
    }
    *outHandle = wrapObjectFromCreate(matResult->get());
    return LN_OK;
}

LNResult LNMaterial_SetColor(LNHandle material, float r, float g, float b, float a) {
    LN_REQUIRE_RUNTIME();

    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    mat->setColor(ln::Color{r, g, b, a});
    return LN_OK;
}

LNResult LNMaterial_SetMainTexture(LNHandle material, LNHandle texture) {
    LN_REQUIRE_RUNTIME();

    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    auto* tex = resolveObject<ln::Texture>(texture);
    if (!tex) {
        return LN_ERROR_INVALID_HANDLE;
    }
    if (isStaleResource(tex)) {
        warnStaleResourceSkipped("texture");
        return LN_OK;
    }

    mat->setTexture(tex->rhiTexture());
    return LN_OK;
}

extern LUMINO_API LNResult LNMaterial_SetFloat4(LNHandle material, const char* name, const float* values) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }
    mat->setFloat4(name, values);
    return LN_OK;
}

extern LUMINO_API LNResult LNMaterial_SetMatrix(LNHandle material, const char* name, const float* values) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (!name || !values) return LN_ERROR_INVALID_ARGUMENT;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }
    mat->setMatrix(name, values);
    return LN_OK;
}

extern LUMINO_API LNResult LNMaterial_SetFloat(LNHandle material, const char* name, float value) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }
    mat->setFloat(name, value);
    return LN_OK;
}

// C-API の列挙値は rhi の列挙値をそのまま公開しているため、ずれないよう固定する
static_assert(static_cast<int>(ln::rhi::FilterMode::Nearest) == LN_TEXTURE_FILTER_MODE_NEAREST, "");
static_assert(static_cast<int>(ln::rhi::FilterMode::Linear) == LN_TEXTURE_FILTER_MODE_LINEAR, "");
static_assert(static_cast<int>(ln::rhi::AddressMode::Repeat) == LN_TEXTURE_ADDRESS_MODE_REPEAT, "");
static_assert(static_cast<int>(ln::rhi::AddressMode::MirroredRepeat) == LN_TEXTURE_ADDRESS_MODE_MIRRORED_REPEAT, "");
static_assert(static_cast<int>(ln::rhi::AddressMode::ClampToEdge) == LN_TEXTURE_ADDRESS_MODE_CLAMP_TO_EDGE, "");

// LNTextureFilterMode / LNTextureAddressMode を ln::SamplerState へ変換する
static ln::SamplerState toSamplerState(LNTextureFilterMode filterMode, LNTextureAddressMode addressMode) {
    ln::SamplerState state;
    state.filter = static_cast<ln::rhi::FilterMode>(filterMode);
    state.address = static_cast<ln::rhi::AddressMode>(addressMode);
    return state;
}

LNResult LNMaterial_SetSamplerState(
    LNHandle material, LNTextureFilterMode filterMode, LNTextureAddressMode addressMode) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    mat->setSamplerState(toSamplerState(filterMode, addressMode));
    return LN_OK;
}

LNResult LNMaterial_SetNamedSamplerState(
    LNHandle material, const char* name,
    LNTextureFilterMode filterMode, LNTextureAddressMode addressMode) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }
    if (!name) {
        return LN_ERROR_INVALID_ARGUMENT;
    }

    mat->setNamedSamplerState(name, toSamplerState(filterMode, addressMode));
    return LN_OK;
}

LNResult LNMaterial_SetBlendMode(LNHandle material, LNBlendMode blendMode) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    mat->setBlendMode(static_cast<ln::BlendMode>(blendMode));
    return LN_OK;
}

LNResult LNMaterial_SetCullMode(LNHandle material, LNCullMode cullMode) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    mat->setCullMode(static_cast<ln::rhi::CullMode>(cullMode));
    return LN_OK;
}

LNResult LNMaterial_SetDepthTestEnabled(LNHandle material, LNBool enabled) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    mat->setDepthTestEnabled(enabled != LN_FALSE);
    return LN_OK;
}

LNResult LNMaterial_SetDepthWriteEnabled(LNHandle material, LNBool enabled) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    mat->setDepthWriteEnabled(enabled != LN_FALSE);
    return LN_OK;
}

LNResult LNMaterial_SetDepthCompareFunction(LNHandle material, LNCompareFunction func) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (func < LN_COMPARE_FUNCTION_NEVER || func > LN_COMPARE_FUNCTION_ALWAYS) return LN_ERROR_INVALID_ARGUMENT;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    mat->setDepthCompareFunction(static_cast<ln::rhi::CompareFunction>(func));
    return LN_OK;
}

LNResult LNMaterial_SetNamedTexture(LNHandle material, const char* name, LNHandle texture) {
    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }
    if (!name) {
        return LN_ERROR_INVALID_ARGUMENT;
    }

    auto* tex = resolveObject<ln::Texture>(texture);
    if (!tex) {
        return LN_ERROR_INVALID_HANDLE;
    }
    if (isStaleResource(tex)) {
        warnStaleResourceSkipped("texture");
        return LN_OK;
    }

    mat->setNamedTexture(name, tex->rhiTexture());
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNMesh
//------------------------------------------------------------------------------

LNResult LNMesh_Create(
    LNHandle graphicsContext,
    const LNVertex* vertices,
    uint32_t vertexCount,
    const uint32_t* indices,
    uint32_t indexCount,
    const LNSubMesh* submeshes,
    uint32_t submeshCount,
    LNHandle* outHandle) {
    return LNMesh_CreateWithTopology(
        graphicsContext, vertices, vertexCount, indices, indexCount,
        submeshes, submeshCount, LN_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST, outHandle);
}

LNResult LNMesh_CreateWithTopology(
    LNHandle graphicsContext,
    const LNVertex* vertices,
    uint32_t vertexCount,
    const uint32_t* indices,
    uint32_t indexCount,
    const LNSubMesh* submeshes,
    uint32_t submeshCount,
    LNPrimitiveTopology topology,
    LNHandle* outHandle) {
    if (!outHandle || !vertices || !indices || !submeshes) return LN_ERROR_INVALID_ARGUMENT;
    if (topology < LN_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST || topology > LN_PRIMITIVE_TOPOLOGY_POINT_LIST) {
        return LN_ERROR_INVALID_ARGUMENT;
    }
    if (vertexCount == 0 || indexCount == 0 || submeshCount == 0) {
        return LN_ERROR_INVALID_ARGUMENT;
    }
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    // 頂点変換
    std::vector<ln::Vertex> verts(vertexCount);
    for (uint32_t i = 0; i < vertexCount; i++) {
        const auto& sv = vertices[i];
        auto& dv = verts[i];
        dv.position = {sv.posX, sv.posY, sv.posZ};
        dv.normal   = {sv.normX, sv.normY, sv.normZ};
        dv.uv       = {sv.u, sv.v};
        dv.color    = {sv.colorR, sv.colorG, sv.colorB, sv.colorA};
        dv.tangent  = {sv.tanX, sv.tanY, sv.tanZ, sv.tanW};
    }

    // インデックス変換
    std::vector<uint32_t> idx(indices, indices + indexCount);

    // サブメッシュ変換
    std::vector<ln::SubMesh> subs(submeshCount);
    for (uint32_t i = 0; i < submeshCount; i++) {
        subs[i].indexOffset   = submeshes[i].indexOffset;
        subs[i].indexCount    = submeshes[i].indexCount;
        subs[i].materialIndex = submeshes[i].materialIndex;
    }

    auto meshResult = ln::Mesh::create(
        ctx->device(), verts, idx, subs, static_cast<ln::rhi::PrimitiveTopology>(topology));
    if (!meshResult) {
        return LN_ERROR_UNKNOWN;
    }
    *outHandle = wrapObjectFromCreate(meshResult->get());
    return LN_OK;
}

LNResult LNMesh_CreateDynamic(
    LNHandle graphicsContext,
    uint32_t maxVertexCount,
    uint32_t maxIndexCount,
    LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    if (maxVertexCount == 0 || maxIndexCount == 0) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto meshResult = ln::Mesh::createDynamic(ctx->device(), maxVertexCount, maxIndexCount);
    if (!meshResult) {
        return LN_ERROR_UNKNOWN;
    }
    *outHandle = wrapObjectFromCreate(meshResult->get());
    return LN_OK;
}

LNResult LNMesh_UpdateVertices(
    LNHandle meshHandle,
    uint32_t firstVertex,
    const LNVertex* vertices,
    uint32_t count) {
    if (!vertices || count == 0) return LN_ERROR_INVALID_ARGUMENT;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* mesh = resolveObject<ln::Mesh>(meshHandle);
    if (!mesh) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mesh)) {
        warnStaleResourceSkipped("mesh");
        return LN_OK;
    }

    // 頂点変換
    std::vector<ln::Vertex> verts(count);
    for (uint32_t i = 0; i < count; i++) {
        const auto& sv = vertices[i];
        auto& dv = verts[i];
        dv.position = {sv.posX, sv.posY, sv.posZ};
        dv.normal   = {sv.normX, sv.normY, sv.normZ};
        dv.uv       = {sv.u, sv.v};
        dv.color    = {sv.colorR, sv.colorG, sv.colorB, sv.colorA};
        dv.tangent  = {sv.tanX, sv.tanY, sv.tanZ, sv.tanW};
    }

    auto result = mesh->updateVertices(firstVertex, verts.data(), count);
    if (!result) {
        return LN_ERROR_UNKNOWN;
    }
    return LN_OK;
}

LNResult LNMesh_UpdateIndices(
    LNHandle meshHandle,
    uint32_t firstIndex,
    const uint32_t* indices,
    uint32_t count) {
    if (!indices || count == 0) return LN_ERROR_INVALID_ARGUMENT;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* mesh = resolveObject<ln::Mesh>(meshHandle);
    if (!mesh) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mesh)) {
        warnStaleResourceSkipped("mesh");
        return LN_OK;
    }

    auto result = mesh->updateIndices(firstIndex, indices, count);
    if (!result) {
        return LN_ERROR_UNKNOWN;
    }
    return LN_OK;
}

LNResult LNMesh_SetSubMeshes(
    LNHandle meshHandle,
    const LNSubMesh* submeshes,
    uint32_t submeshCount) {
    if (!submeshes || submeshCount == 0) return LN_ERROR_INVALID_ARGUMENT;

    LN_REQUIRE_RUNTIME();

    auto* mesh = resolveObject<ln::Mesh>(meshHandle);
    if (!mesh) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mesh)) {
        warnStaleResourceSkipped("mesh");
        return LN_OK;
    }

    std::vector<ln::SubMesh> subs(submeshCount);
    for (uint32_t i = 0; i < submeshCount; i++) {
        subs[i].indexOffset   = submeshes[i].indexOffset;
        subs[i].indexCount    = submeshes[i].indexCount;
        subs[i].materialIndex = submeshes[i].materialIndex;
    }
    mesh->setSubmeshes(subs.data(), submeshCount);
    return LN_OK;
}

LNResult LNMesh_SetMaterial(LNHandle meshHandle, uint32_t materialIndex, LNHandle materialHandle) {
    LN_REQUIRE_RUNTIME();

    auto* mesh = resolveObject<ln::Mesh>(meshHandle);
    if (!mesh) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mesh)) {
        warnStaleResourceSkipped("mesh");
        return LN_OK;
    }

    auto* mat = resolveObject<ln::Material>(materialHandle);
    if (!mat) {
        return LN_ERROR_INVALID_HANDLE;
    }
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    auto& materials = mesh->materials();
    if (materialIndex >= materials.size()) {
        return LN_ERROR_INVALID_ARGUMENT;
    }

    // materials() は Ref<Material> を保持するため addRef する
    mat->addRef();
    materials[materialIndex] = ln::Ref<ln::Material>::adopt(mat);

    return LN_OK;
}

//------------------------------------------------------------------------------
// LNCamera
//------------------------------------------------------------------------------

LNResult LNCamera_Create(LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();

    auto camObj = ln::Ref<CameraObject>::adopt(new CameraObject());
    *outHandle = wrapObjectFromCreate(camObj.get());
    return LN_OK;
}

LNResult LNCamera_SetPerspective(
    LNHandle camera, float fovY, float aspect, float nearClip, float farClip) {
    LN_REQUIRE_RUNTIME();

    auto* camObj = resolveObject<CameraObject>(camera);
    if (!camObj) return LN_ERROR_INVALID_HANDLE;

    camObj->camera.setPerspective(fovY, aspect, nearClip, farClip);
    return LN_OK;
}

LNResult LNCamera_SetOrthographic(
    LNHandle camera, float width, float height, float nearClip, float farClip) {
    LN_REQUIRE_RUNTIME();

    auto* camObj = resolveObject<CameraObject>(camera);
    if (!camObj) return LN_ERROR_INVALID_HANDLE;

    camObj->camera.setOrthographic(width, height, nearClip, farClip);
    return LN_OK;
}

LNResult LNCamera_SetOrthographic2D(
    LNHandle camera, float width, float height, float nearClip, float farClip,
    float pivotX, float pivotY) {
    LN_REQUIRE_RUNTIME();

    auto* camObj = resolveObject<CameraObject>(camera);
    if (!camObj) return LN_ERROR_INVALID_HANDLE;

    camObj->camera.setOrthographic2D(width, height, nearClip, farClip, pivotX, pivotY);
    return LN_OK;
}

LNResult LNCamera_SetLookAt(
    LNHandle camera,
    float eyeX, float eyeY, float eyeZ,
    float targetX, float targetY, float targetZ,
    float upX, float upY, float upZ) {
    LN_REQUIRE_RUNTIME();

    auto* camObj = resolveObject<CameraObject>(camera);
    if (!camObj) return LN_ERROR_INVALID_HANDLE;

    camObj->camera.setLookAt(
        ln::Vector3{eyeX, eyeY, eyeZ},
        ln::Vector3{targetX, targetY, targetZ},
        ln::Vector3{upX, upY, upZ});
    return LN_OK;
}

LNResult LNCamera_SetMatrices(
    LNHandle camera, const float* viewMatrix, const float* projMatrix, LNBool is2D) {
    LN_REQUIRE_RUNTIME();

    auto* camObj = resolveObject<CameraObject>(camera);
    if (!camObj) return LN_ERROR_INVALID_HANDLE;

    if (!viewMatrix || !projMatrix) return LN_ERROR_INVALID_ARGUMENT;

    ln::Matrix4x4 view, proj;
    std::memcpy(view.m, viewMatrix, sizeof(float) * 16);
    std::memcpy(proj.m, projMatrix, sizeof(float) * 16);
    camObj->camera.setViewMatrix(view);
    camObj->camera.setProjectionMatrix(proj);
    camObj->camera.setIs2D(is2D != LN_FALSE);
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNRenderer
//------------------------------------------------------------------------------

LNResult LNRenderer_BeginRenderPass(
    LNHandle renderer, LNHandle graphicsContext,
    const LNRenderPassDesc* desc, LNHandle cameraOrNull) {
    if (!desc) return LN_ERROR_INVALID_ARGUMENT;
    // RHI 側も同じ上限の固定長配列に積むため、超過はここで弾く
    if (desc->colorAttachmentCount > LN_MAX_COLOR_ATTACHMENTS) return LN_ERROR_INVALID_ARGUMENT;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) return LN_ERROR_INVALID_HANDLE;

    const ln::FramebufferInfo* fb = ctx->currentFramebuffer();

    // カラーアタッチメント
    ln::rhi::RenderPassDesc rpDesc;
    ln::Texture* firstRTTexture = nullptr;
    if (desc->colorAttachmentCount == 0) {
        // count が 0 の場合はバックバッファを使う
        ln::rhi::ColorAttachment colorAttach;
        colorAttach.view = fb->colorTexture->rhiTextureView();
        colorAttach.loadOp = toRhiLoadOp(desc->colorAttachments[0].loadOp);
        colorAttach.storeOp = ln::rhi::StoreOp::Store;
        colorAttach.clearColor = {
            desc->colorAttachments[0].clearColor[0],
            desc->colorAttachments[0].clearColor[1],
            desc->colorAttachments[0].clearColor[2],
            desc->colorAttachments[0].clearColor[3]};
        rpDesc.colorAttachments.push_back(colorAttach);
    } else {
        for (uint32_t i = 0; i < desc->colorAttachmentCount; ++i) {
            ln::rhi::ColorAttachment colorAttach;
            if (desc->colorAttachments[i].renderTarget != LN_NULL_HANDLE) {
                auto* tex = resolveObject<ln::Texture>(desc->colorAttachments[i].renderTarget);
                if (!tex) return LN_ERROR_INVALID_HANDLE;
                // stale なレンダーターゲットではパス全体が成立しないためエラーにする
                if (isStaleResource(tex)) {
                    warnStaleResourceSkipped("render target attachment");
                    return LN_ERROR_INVALID_HANDLE;
                }
                colorAttach.view = tex->rhiTextureView();
                if (i == 0) {
                    firstRTTexture = tex;
                }
            } else {
                colorAttach.view = fb->colorTexture->rhiTextureView();
            }
            colorAttach.loadOp = toRhiLoadOp(desc->colorAttachments[i].loadOp);
            colorAttach.storeOp = ln::rhi::StoreOp::Store;
            colorAttach.clearColor = {
                desc->colorAttachments[i].clearColor[0],
                desc->colorAttachments[i].clearColor[1],
                desc->colorAttachments[i].clearColor[2],
                desc->colorAttachments[i].clearColor[3]};
            rpDesc.colorAttachments.push_back(colorAttach);
        }
    }

    // デプスステンシルアタッチメント
    ln::rhi::DepthStencilAttachment depthAttach;
    if (desc->depthStencil.depthBuffer != LN_NULL_HANDLE) {
        auto* tex = resolveObject<ln::Texture>(desc->depthStencil.depthBuffer);
        if (!tex) return LN_ERROR_INVALID_HANDLE;
        if (isStaleResource(tex)) {
            warnStaleResourceSkipped("depth-stencil attachment");
            return LN_ERROR_INVALID_HANDLE;
        }
        depthAttach.view = tex->rhiTextureView();
    } else {
        depthAttach.view = fb->depthTexture->rhiTextureView();
    }
    depthAttach.depthLoadOp = toRhiLoadOp(desc->depthStencil.depthLoadOp);
    depthAttach.depthStoreOp = ln::rhi::StoreOp::Store;
    depthAttach.clearDepth = desc->depthStencil.clearDepth;
    depthAttach.stencilLoadOp = toRhiLoadOp(desc->depthStencil.stencilLoadOp);
    depthAttach.stencilStoreOp = ln::rhi::StoreOp::Store;
    depthAttach.clearStencil = desc->depthStencil.clearStencil;

    rpDesc.depthStencilAttachment = &depthAttach;

    std::string shaderPassName =
        (desc->shaderPassName && desc->shaderPassName[0] != '\0')
            ? std::string(desc->shaderPassName)
            : std::string();

    if (cameraOrNull != LN_NULL_HANDLE) {
        auto* camObj = resolveObject<CameraObject>(cameraOrNull);
        if (!camObj) return LN_ERROR_INVALID_HANDLE;
        ren->beginRenderPass(rpDesc, camObj->camera, shaderPassName, toLnSortMode(desc->sortMode));
    } else {
        // カメラ無しパスは深度ソートできないため sortMode は無視する
        ren->beginRenderPass(rpDesc, shaderPassName);
        // C API の利用者は View セットを自分でバインドできない
        // WebGPU は全セットのバインドを要求するため、単位行列のビューをバインドする
        ren->bindIdentityView();
    }
    return LN_OK;
}

LNResult LNRenderer_EndRenderPass(LNHandle renderer) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* r = resolveObject<ln::Renderer>(renderer);
    if (!r) return LN_ERROR_INVALID_HANDLE;
    r->endRenderPass();
    return LN_OK;
}

LNResult LNRenderer_DrawMesh(
    LNHandle renderer, LNHandle meshHandle, const LNTransform* transform,
    int32_t zIndex) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto* mesh = resolveObject<ln::Mesh>(meshHandle);
    if (!mesh) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mesh)) {
        warnStaleResourceSkipped("mesh");
        return LN_OK;
    }

    ren->drawMesh(mesh, toLnTransform(transform), zIndex);
    return LN_OK;
}

LNResult LNRenderer_DrawMeshImmediate(
    LNHandle renderer, LNHandle meshHandle, const LNTransform* transform) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto* mesh = resolveObject<ln::Mesh>(meshHandle);
    if (!mesh) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mesh)) {
        warnStaleResourceSkipped("mesh");
        return LN_OK;
    }

    auto result = ren->drawMeshImmediate(mesh, toLnTransform(transform));
    if (!result) {
        return LN_ERROR_UNKNOWN;
    }

    return LN_OK;
}

LNResult LNRenderer_DrawMeshImmediateWithMaterial(
    LNHandle renderer, LNHandle meshHandle, const LNTransform* transform, LNHandle materialHandle) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto* mesh = resolveObject<ln::Mesh>(meshHandle);
    if (!mesh) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mesh)) {
        warnStaleResourceSkipped("mesh");
        return LN_OK;
    }

    auto* mat = resolveObject<ln::Material>(materialHandle);
    if (!mat) {
        return LN_ERROR_INVALID_HANDLE;
    }
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    auto result = ren->drawMeshImmediate(mesh, toLnTransform(transform), mat);
    if (!result) {
        return LN_ERROR_UNKNOWN;
    }

    return LN_OK;
}

LNResult LNRenderer_DrawScreenRect(LNHandle renderer, LNHandle materialHandle) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto* mat = resolveObject<ln::Material>(materialHandle);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    auto result = ren->drawScreenRect(mat);
    if (!result) {
        return LN_ERROR_UNKNOWN;
    }

    return LN_OK;
}

LNResult LNRenderer_DrawSprite(
    LNHandle renderer, LNHandle material, int32_t zIndex,
    const LNMatrix* transform,
    float offsetX, float offsetY,
    float sizeW, float sizeH,
    float pivotX, float pivotY,
    float uvX, float uvY, float uvW, float uvH,
    float colorR, float colorG, float colorB, float colorA) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    ren->drawSprite(
        mat, zIndex,
        toLnMatrix(transform),
        ln::Vector2{offsetX, offsetY},
        ln::Vector2{sizeW, sizeH},
        ln::Vector2{pivotX, pivotY},
        ln::Vector2{uvX, uvY},
        ln::Vector2{uvW, uvH},
        ln::Color{colorR, colorG, colorB, colorA});
    return LN_OK;
}

LNResult LNRenderer_PushStencilMask(
    LNHandle renderer, LNHandle meshHandle,
    const LNTransform* transform, LNHandle materialHandle) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto* mesh = resolveObject<ln::Mesh>(meshHandle);
    if (!mesh) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mesh)) {
        warnStaleResourceSkipped("mesh");
        return LN_OK;
    }

    auto* mat = resolveObject<ln::Material>(materialHandle);
    if (!mat) {
        return LN_ERROR_INVALID_HANDLE;
    }
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    ln::Transform xform;
    if (transform) {
        xform.position = {transform->posX, transform->posY, transform->posZ};
        xform.rotation = ln::Quaternion{transform->rotX, transform->rotY, transform->rotZ, transform->rotW};
        xform.scale    = {transform->scaleX, transform->scaleY, transform->scaleZ};
    }

    auto result = ren->pushStencilMask(mesh, xform, mat);
    if (!result) {
        return LN_ERROR_UNKNOWN;
    }

    return LN_OK;
}

LNResult LNRenderer_PopStencilMask(LNHandle renderer) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto result = ren->popStencilMask();
    if (!result) return LN_ERROR_UNKNOWN;

    return LN_OK;
}

LNResult LNRenderer_SetScissorRect(
    LNHandle renderer, int32_t x, int32_t y, int32_t width, int32_t height) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto result = ren->setScissorRect(x, y, width, height);
    if (!result) return LN_ERROR_UNKNOWN;

    return LN_OK;
}

//------------------------------------------------------------------------------
// パーティクル
//
// 定義とワールドは GPU リソースを持たないので、デバイスロストの影響を受けない
// ハンドルの取り違えでクラッシュしないよう、dynamic_cast で型を確かめる
//------------------------------------------------------------------------------

namespace {

template <typename T>
T* resolveTyped(LNHandle handle) {
    auto* instance = ln::CoreInstance::instance();
    if (!instance) return nullptr;
    return dynamic_cast<T*>(instance->objectRegistry()->resolve(handle));
}

} // namespace

LNResult LNRenderer_DrawParticles(
    LNHandle renderer, LNHandle material, LNHandle world,
    uint32_t instance, uint32_t rendererIndex, int32_t zIndex,
    const LNMatrix* transform) {
    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) return LN_ERROR_DEVICE_LOST;

    auto* ren = resolveObject<ln::Renderer>(renderer);
    if (!ren) return LN_ERROR_INVALID_HANDLE;

    auto* mat = resolveObject<ln::Material>(material);
    if (!mat) return LN_ERROR_INVALID_HANDLE;
    if (isStaleResource(mat)) {
        warnStaleResourceSkipped("material");
        return LN_OK;
    }

    auto* pw = resolveTyped<ln::ParticleWorld>(world);
    if (!pw) {
        return LN_ERROR_INVALID_HANDLE;
    }

    ren->drawParticles(mat, zIndex, pw, instance, rendererIndex, toLnMatrix(transform));
    return LN_OK;
}

LNResult LNParticleEffectDesc_CreateFromBinary(const void* data, uint32_t size, LNHandle* outHandle) {
    LN_REQUIRE_RUNTIME();
    if (!data || !outHandle) return LN_ERROR_INVALID_ARGUMENT;

    auto result = ln::ParticleEffectDesc::createFromBinary(data, size);
    if (!result) {
        LN_LOG_ERROR("LNParticleEffectDesc_CreateFromBinary: %s", result.error().message.c_str());
        return toLNResult(result.error());
    }
    *outHandle = wrapObjectFromCreate(result->get());
    return LN_OK;
}

LNResult LNParticleEffectDesc_SetTextureSize(LNHandle desc, uint32_t rendererIndex, float width, float height) {
    LN_REQUIRE_RUNTIME();
    auto* d = resolveTyped<ln::ParticleEffectDesc>(desc);
    if (!d) return LN_ERROR_INVALID_HANDLE;
    if (rendererIndex >= d->renderers.size() || !(width > 0.0f) || !(height > 0.0f)) {
        return LN_ERROR_INVALID_ARGUMENT;
    }
    d->renderers[rendererIndex].textureSize = {width, height};
    return LN_OK;
}

LNResult LNParticleWorld_Create(const LNParticleWorldSettings* settings, LNHandle* outHandle) {
    LN_REQUIRE_RUNTIME();
    if (!settings || !outHandle) return LN_ERROR_INVALID_ARGUMENT;

    auto result = ln::ParticleWorld::create(*settings);
    if (!result) return toLNResult(result.error());
    *outHandle = wrapObjectFromCreate(result->get());
    return LN_OK;
}

LNResult LNParticleWorld_Submit(LNHandle world, const void* commands, uint32_t size) {
    LN_REQUIRE_RUNTIME();
    auto* pw = resolveTyped<ln::ParticleWorld>(world);
    if (!pw) return LN_ERROR_INVALID_HANDLE;

    auto result = pw->submit(commands, size);
    if (!result) {
        LN_LOG_ERROR("LNParticleWorld_Submit: %s", result.error().message.c_str());
        return toLNResult(result.error());
    }
    return LN_OK;
}

LNResult LNParticleWorld_Update(LNHandle world, float elapsedSeconds) {
    LN_REQUIRE_RUNTIME();
    auto* pw = resolveTyped<ln::ParticleWorld>(world);
    if (!pw) return LN_ERROR_INVALID_HANDLE;

    pw->update(elapsedSeconds);
    return LN_OK;
}

LNResult LNParticleWorld_GetSharedState(LNHandle world, const LNParticleWorldSharedState** outState) {
    LN_REQUIRE_RUNTIME();
    if (!outState) return LN_ERROR_INVALID_ARGUMENT;
    auto* pw = resolveTyped<ln::ParticleWorld>(world);
    if (!pw) return LN_ERROR_INVALID_HANDLE;

    *outState = &pw->sharedState();
    return LN_OK;
}

LNResult LNParticleWorld_GetStateHash(LNHandle world, uint32_t instance, uint32_t* outHash) {
    LN_REQUIRE_RUNTIME();
    if (!outHash) return LN_ERROR_INVALID_ARGUMENT;
    auto* pw = resolveTyped<ln::ParticleWorld>(world);
    if (!pw) return LN_ERROR_INVALID_HANDLE;

    *outHash = pw->stateHash(instance);
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNTexture2D_CreateRenderTarget
//------------------------------------------------------------------------------

LNResult LNTexture2D_CreateRenderTarget(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    if (width == 0 || height == 0) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto rtResult = ln::Texture::createRenderTarget(ctx->device(), width, height, ctx->colorFormat());
    if (!rtResult) {
        return LN_ERROR_UNKNOWN;
    }

    *outHandle = wrapObjectFromCreate(rtResult->get());
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNTexture2D_CreateRenderTargetEx
//------------------------------------------------------------------------------

LNResult LNTexture2D_CreateRenderTargetEx(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    uint32_t format,
    LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    if (width == 0 || height == 0) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto rtResult = ln::Texture::createRenderTarget(
        ctx->device(), width, height, static_cast<ln::rhi::TextureFormat>(format));
    if (!rtResult) {
        return LN_ERROR_UNKNOWN;
    }

    *outHandle = wrapObjectFromCreate(rtResult->get());
    return LN_OK;
}

//------------------------------------------------------------------------------
// LNTexture2D_CreateDepthStencil
//------------------------------------------------------------------------------

LNResult LNTexture2D_CreateDepthStencil(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    LNHandle* outHandle) {
    if (!outHandle) return LN_ERROR_INVALID_ARGUMENT;
    if (width == 0 || height == 0) return LN_ERROR_INVALID_ARGUMENT;
    *outHandle = LN_NULL_HANDLE;

    LN_REQUIRE_RUNTIME();
    if (isDeviceLostNow()) {
        return LN_ERROR_DEVICE_LOST;
    }

    auto* ctx = resolveObject<ln::GraphicsContext>(graphicsContext);
    if (!ctx) {
        return LN_ERROR_INVALID_HANDLE;
    }

    auto dsResult = ln::Texture::createDepthStencil(ctx->device(), width, height);
    if (!dsResult) {
        return LN_ERROR_UNKNOWN;
    }

    *outHandle = wrapObjectFromCreate(dsResult->get());
    return LN_OK;
}
