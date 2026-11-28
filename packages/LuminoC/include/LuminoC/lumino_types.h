// clang-format off
#ifndef LUMINO_API_TYPES_H_
#define LUMINO_API_TYPES_H_

#include <stdint.h>

//------------------------------------------------------------------------------
// エクスポート / 可視性マクロ
//------------------------------------------------------------------------------
#if !defined(LUMINO_API)
    #if defined(__EMSCRIPTEN__)
        #include <emscripten.h>
        #define LUMINO_API EMSCRIPTEN_KEEPALIVE
    #elif defined(_WIN32) && defined(LUMINO_BUILD_DLL)
        #define LUMINO_API __declspec(dllexport)
    #elif defined(__GNUC__) && defined(LUMINO_BUILD_DLL)
        #define LUMINO_API __attribute__((visibility("default")))
    #else
        #define LUMINO_API
    #endif
#endif

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

typedef uint32_t LNBool;
#define LN_FALSE 0U
#define LN_TRUE 1U

//------------------------------------------------------------------------------
// 結果 / エラーコード
//------------------------------------------------------------------------------
typedef enum LNResult {
    /** 成功 */
    LN_OK = 0,

    /** 不明なエラー */
    LN_ERROR_UNKNOWN = -1,

    /** ランタイム未初期化 */
    LN_RUNTIME_UNINITIALIZED = -2,

    /** 無効な引数 */
    LN_ERROR_INVALID_ARGUMENT = -3,

    /** 無効なハンドル */
    LN_ERROR_INVALID_HANDLE = -4,

    /** 現在のビルド/プラットフォームでは未対応の機能 (例: WASM ビルドでの一部 GraphicsContext API) */
    LN_ERROR_NOT_SUPPORTED = -5,

    /**
     * GPU デバイスロスト。復旧は Lumino 内部で自動的に行われるため、
     * クライアントはこのフレームの描画をスキップし、次のフレームで
     * LNGraphicsContext_BeginFrame を再試行してください。
     */
    LN_ERROR_DEVICE_LOST = -6,
} LNResult;

//------------------------------------------------------------------------------
// 列挙型
//------------------------------------------------------------------------------

/**
 * ログ出力レベル。値が大きいほど重大です。
 */
typedef enum LNLogLevel {
    /** 関数の入口や分岐のトレース */
    LN_LOG_LEVEL_TRACE   = 0,
    /** デバッグに有用な情報 (VERBOSE がクライアント向けの情報なのに対し、 DEBUG は Lumino 開発者向けの情報) */
    LN_LOG_LEVEL_DEBUG   = 1,
    /** Info に加えた詳細情報 */
    LN_LOG_LEVEL_VERBOSE = 2,
    /** 通常運用で有用な情報 (デフォルト) */
    LN_LOG_LEVEL_INFO    = 3,
    /** 問題になる可能性がある状況 */
    LN_LOG_LEVEL_WARNING = 4,
    /** 処理を続行できない障害 */
    LN_LOG_LEVEL_ERROR   = 5,
    /** プログラム実行が不可能な状況 */
    LN_LOG_LEVEL_FATAL   = 6,
    /** すべてのログを破棄します */
    LN_LOG_LEVEL_DISABLE = 7,
} LNLogLevel;

/**
 * グラフィックスバックエンド。
 *
 * DEFAULT はプラットフォームごとの既定を選びます。指定したバックエンドが使えない環境で、
 * 別のバックエンドへ自動的に切り替えることはしません。初期化がエラーになります。
 *
 * @note バックエンドごとの機能の上限は docs/graphics-conventions.md の
 *       「バックエンドと機能の制約」を参照してください。
 */
typedef enum LNGraphicsBackend {
    LN_GRAPHICS_BACKEND_DEFAULT = 0,
    LN_GRAPHICS_BACKEND_VULKAN = 1,
    LN_GRAPHICS_BACKEND_WEBGPU = 2,
    /**
     * WebGL 2.0 (OpenGL ES 3.0)。
     *
     * Windows on ARM では Chromium が WebGPU をブロックするため、Web では最終的に
     * これを既定にする予定です。現時点では明示的に指定した場合のみ有効になります。
     *
     * デスクトップ (Windows) でも ANGLE 経由の OpenGL ES 3.0 として使用できます。
     * Web の描画経路をデスクトップで再現するためのデバッグ用の構成です。
     */
    LN_GRAPHICS_BACKEND_WEBGL2 = 3,
} LNGraphicsBackend;

/**
 * レンダーパスのアタッチメントのロード操作。
 * ゼロ初期化時のデフォルトは LN_LOAD_OP_CLEAR。
 */
typedef enum LNLoadOp {
    /**
     * 内容をクリアします。
     */
    LN_LOAD_OP_CLEAR     = 0,
    /**
     * 既存の内容を保持します。
     */
    LN_LOAD_OP_LOAD      = 1,
    /**
     * 内容不定 (パフォーマンス最適化)
     * ポストプロセスや G-Buffer のように出力先の全ピクセルを書き換える時に指定できます。
     */
    LN_LOAD_OP_DONT_CARE = 2,

    LN_LOAD_OP__FORCE32 = 0x7FFFFFFF,
} LNLoadOp;

//------------------------------------------------------------------------------
// ハンドル型
//------------------------------------------------------------------------------

/**
 * オブジェクトハンドル。上位16bitが世代番号、下位16bitがインデックス。
 */
typedef uint32_t LNHandle;

/** 無効なハンドル */
#define LN_NULL_HANDLE ((LNHandle)0)

//------------------------------------------------------------------------------
// グラフィックス型
//------------------------------------------------------------------------------

/** ビルトインシェーダの種類 */
typedef enum LNBuiltinShader {
    /**
     * Unlit: テクスチャ * カラー、ライティングなし。
     * float パラメータ "alphaCutoff" を設定すると、アルファがそれ未満のピクセルを捨てます (既定 0 で無効)。
     * アルファ付きテクスチャを BlendMode Normal で描いて深度を書くときに使います。
     */
    LN_BUILTIN_SHADER_UNLIT       = 0,
    /** BasicLit: Blinn-Phong、1方向ライト */
    LN_BUILTIN_SHADER_BASIC_LIT   = 1,
    /** StencilMask: ステンシルバッファへの書き込み専用 */
    LN_BUILTIN_SHADER_STENCIL_MASK = 2,
} LNBuiltinShader;

/**
 * テクスチャフォーマット。
 * 値は内部 rhi::TextureFormat と一致します。
 *
 * 移植性が必要な場合は RGBA8 系と RGBA16_FLOAT を使ってください。
 * WebGL2 (OpenGL ES 3.0) で扱えないフォーマットには個別に注記しています。
 */
typedef enum LNTextureFormat {
    LN_TEXTURE_FORMAT_UNDEFINED = 0,
    /**
     * @deprecated WebGL2 には BGRA8 の内部フォーマットが無く、テクスチャスウィズルも
     * 使えないためエミュレートできません。新規のコードでは RGBA8_UNORM を使ってください。
     * スワップチェーンのフォーマットとして返ることがあるため、列挙自体は残しています。
     */
    LN_TEXTURE_FORMAT_BGRA8_UNORM      = 1,
    /** @deprecated BGRA8_UNORM と同じ理由。RGBA8_UNORM_SRGB を使ってください。 */
    LN_TEXTURE_FORMAT_BGRA8_UNORM_SRGB = 2,
    /** 推奨。どのバックエンドでも使えます。 */
    LN_TEXTURE_FORMAT_RGBA8_UNORM      = 3,
    /** 推奨。どのバックエンドでも使えます。 */
    LN_TEXTURE_FORMAT_RGBA8_UNORM_SRGB = 4,
    LN_TEXTURE_FORMAT_R8_UNORM         = 7,
    LN_TEXTURE_FORMAT_RG8_UNORM        = 8,
    /** HDR のレンダーターゲットにはこれを使ってください。 */
    LN_TEXTURE_FORMAT_RGBA16_FLOAT     = 9,
    /**
     * @note OpenGL ES 3.0 では既定でレンダーターゲットにもフィルタリング対象にもできません
     * (拡張依存)。HDR のレンダーターゲットには RGBA16_FLOAT を使ってください。
     */
    LN_TEXTURE_FORMAT_RGBA32_FLOAT     = 10,
} LNTextureFormat;

//------------------------------------------------------------------------------
// パーティクル型
//------------------------------------------------------------------------------

/**
 * LNParticleWorld_Create に渡す設定。
 */
typedef struct LNParticleWorldSettings {
    /** ワールド全体で同時に確保できる粒の数 (インスタンスごとのエミッタの capacity の合計)。 */
    uint32_t maxParticles;
    /** 同時に存在できるインスタンスの数 (最大 65535)。インスタンスのハンドルの下位 16bit はこの範囲のインデックスです。 */
    uint32_t maxInstances;
    /** 固定ステップの周波数 (Hz)。0 以下なら 60。 */
    float stepHz;
} LNParticleWorldSettings;

/** LNParticleInstanceState::flags のビット。 */
typedef enum LNParticleInstanceFlags {
    /** インスタンスが生きている */
    LN_PARTICLE_INSTANCE_ALIVE = 0x1,
    /** 放出も粒も終わった (生きたまま。片付けるかはクライアントが決める) */
    LN_PARTICLE_INSTANCE_FINISHED = 0x2,
    /** Stop のあと粒が 0 になり、自動で破棄された */
    LN_PARTICLE_INSTANCE_DESTROYED = 0x4,
    /** ワールドの粒のプールが足りず、Spawn が失敗した */
    LN_PARTICLE_INSTANCE_SPAWN_FAILED = 0x8,
} LNParticleInstanceFlags;

/**
 * インスタンスの状態。LNParticleWorldSharedState::instances の要素です。
 * 要素の位置は、インスタンスのハンドルの下位 16bit (インデックス) です。
 */
typedef struct LNParticleInstanceState {
    /** このスロットを最後に使ったインスタンスのハンドル (0 は未使用)。 */
    uint32_t instance;
    /** 生きている粒の数。 */
    uint32_t particleCount;
    /** LNParticleInstanceFlags の組み合わせ。 */
    uint32_t flags;
} LNParticleInstanceState;

/**
 * ワールドの共有状態。WASM の線形メモリ上にあり、クライアントが FFI を介さずに直接読みます。
 * 値は LNParticleWorld_Submit と LNParticleWorld_Update の呼び出しのたびに更新されます。
 * instances の指す先は、ワールドが生きている間は動きません。
 */
typedef struct LNParticleWorldSharedState {
    /** instances の要素数 (LNParticleWorldSettings::maxInstances と同じ)。 */
    uint32_t instanceCount;
    /** ワールド全体の生きている粒の数。 */
    uint32_t particleCount;
    /** インスタンスごとの状態の配列。 */
    const LNParticleInstanceState* instances;
} LNParticleWorldSharedState;

/**
 * LNParticleWorld_Submit に渡すコマンドの種類。
 *
 * コマンドバッファはリトルエンディアンで、[uint16 op][uint16 中身のバイト数][中身] を並べたものです。
 * 中身は 4 バイト単位の uint32 / float の並びで、各コマンドの説明に順に記します。
 * instance はクライアントが採番するハンドルで、下位 16bit がインデックス、上位 16bit が世代 (1 以上) です。
 */
typedef enum LNParticleCommand {
    /** instance, desc (LNHandle), seed。インスタンスを作って再生します。 */
    LN_PARTICLE_COMMAND_SPAWN = 1,
    /** instance。即時に破棄します。 */
    LN_PARTICLE_COMMAND_DESTROY = 2,
    /** instance, emitterMask, on。放出を ON/OFF します。出ている粒は寿命まで残ります。 */
    LN_PARTICLE_COMMAND_SET_EMITTING = 3,
    /** instance, mode (LNParticleStopMode)。粒がなくなったら自動で破棄します。 */
    LN_PARTICLE_COMMAND_STOP = 4,
    /** instance, paused (0/1)。 */
    LN_PARTICLE_COMMAND_SET_PAUSED = 5,
    /** instance, timeScale (float)。 */
    LN_PARTICLE_COMMAND_SET_TIME_SCALE = 6,
    /** instance, scale (float)。実効の上限 = floor(capacity × scale)。1 を超える値は 1 とみなします。 */
    LN_PARTICLE_COMMAND_SET_CAPACITY_SCALE = 7,
    /** instance, scale (float)。spawn.rate に掛けます。 */
    LN_PARTICLE_COMMAND_SET_RATE_SCALE = 8,
    /** instance, r, g, b, a (float)。開始色に掛けます。 */
    LN_PARTICLE_COMMAND_SET_TINT = 9,
    /** instance, slot, x, y, z, w (float)。公開パラメータを設定します。 */
    LN_PARTICLE_COMMAND_SET_PARAM = 10,
    /** instance, posX, posY, posZ, rotX, rotY, rotZ, rotW, scaleX, scaleY, scaleZ (float)。エミッタの位置です。 */
    LN_PARTICLE_COMMAND_SET_TRANSFORM = 11,
    /** x, y, width, height (float)。ワールド全体のカメラ矩形です。(x, y) は左下 (Y-Up)。 */
    LN_PARTICLE_COMMAND_SET_CAMERA_RECT = 12,
    /** instance, seconds (float)。描画せずに指定秒数ぶん先に進めます。 */
    LN_PARTICLE_COMMAND_PREWARM = 13,
    /** instance, emitter, count。放出の設定によらず、次のステップで指定数を放出します。 */
    LN_PARTICLE_COMMAND_EMIT = 14,
} LNParticleCommand;

/** LN_PARTICLE_COMMAND_STOP の mode。 */
typedef enum LNParticleStopMode {
    /** 放出を止め、出ている粒は寿命まで残します。 */
    LN_PARTICLE_STOP_MODE_EMITTING = 0,
    /** 放出を止め、粒をすぐに消します。 */
    LN_PARTICLE_STOP_MODE_CLEAR = 1,
} LNParticleStopMode;

#ifdef __cplusplus
} // extern "C"
#endif // __cplusplus

#endif // LUMINO_API_TYPES_H_
