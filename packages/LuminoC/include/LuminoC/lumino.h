// clang-format off
#ifndef LUMINO_API_H_
#define LUMINO_API_H_
#include "lumino_types.h"

#ifdef __cplusplus
extern "C" {
#endif // __cplusplus

//------------------------------------------------------------------------------
// for smoke tests.
//------------------------------------------------------------------------------

/**
 * stdout に "Lumino HelloTest: <value>" を出力して value を返します。(動作確認用)
 * ランタイムの初期化は不要です。
 * Emscripten のツールチェインとシンボルエクスポートの疎通確認に使用します。
 */
extern LUMINO_API int32_t LNHelloTest(int32_t value);

/**
 * このバイナリのビルド情報を文字列で返します。
 * 正しいバイナリが読み込まれているかの確認に使用します。
 * TODO: 内容は未定。ビルド日時やコミットハッシュなどを含める予定
 */
extern LUMINO_API const char* LNBuildInfo_GetBuildTimestamp();

//------------------------------------------------------------------------------
// LNLogger
//------------------------------------------------------------------------------

/**
 * ログ出力レベルを設定します。(Default: LN_LOG_LEVEL_INFO)
 *
 * 設定したレベル未満のログは破棄されます。
 * ランタイムの初期化は不要です。
 * 初期化処理のログを制御するには LNInstance_Initialize より前に呼び出してください。
 *
 * @param[in] level 出力するログの下限レベル
 */
extern LUMINO_API LNResult LNLogger_SetLevel(LNLogLevel level);

//------------------------------------------------------------------------------
// LNInstance
//------------------------------------------------------------------------------
typedef struct LNInstanceInitializeSettings {
    /** 使用するグラフィックスバックエンド (デフォルト: LN_GRAPHICS_BACKEND_DEFAULT) */
    LNGraphicsBackend preferredBackend;
    /**
     * デバッグ用のバリデーションレイヤーを有効にするかどうか
     *
     * @warning 性能計測時は LN_FALSE にしてください。
     *          Vulkan は検証レイヤーでフレーム時間が約 8 倍になります。(0.56ms -> 4.4ms)
     *          WebGL2 には効果が無いため、有効のまま比較すると Vulkan だけ遅く見えます。
     */
    LNBool enableValidation;
    /**
     * 描画先 canvas の CSS セレクタ (例: "#my_canvas")
     *
     * Web の WebGL2 バックエンドでのみ使用します。他のバックエンドでは無視されます。
     * NULL または空文字列の場合は Emscripten の既定 canvas ("#canvas") を使用します。
     * WebGL のコンテキストはあとから別の canvas へ移せないため、初期化時に指定します。
     */
    const char* canvasSelector;
} LNInstanceInitializeSettings;

/**
 * Lumino のインスタンスを初期化します。
 */
extern LUMINO_API LNResult LNInstance_Initialize(const LNInstanceInitializeSettings* settings);

/**
 * Lumino のインスタンスを終了します。
 */
extern LUMINO_API void LNInstance_Terminate();

//------------------------------------------------------------------------------
// LNObject
//------------------------------------------------------------------------------

/**
 * ハンドルに対応するオブジェクトを解放します。
 */
extern LUMINO_API LNResult LNObject_Release(LNHandle handle);

//------------------------------------------------------------------------------
// LNWindow
//------------------------------------------------------------------------------

/**
 * ウィンドウを作成します。(デスクトップ専用)
 *
 * 内部で GraphicsContext も作成されます。
 * Web (WASM) ビルドでは LN_ERROR_UNKNOWN を返します。Web では LNWindow_CreateFromCanvas を使用してください。
 *
 * @param[in]  title     ウィンドウタイトル
 * @param[in]  width     幅 (ピクセル)
 * @param[in]  height    高さ (ピクセル)
 * @param[out] outHandle 作成されたウィンドウのハンドル
 */
extern LUMINO_API LNResult LNWindow_Create(
    const char* title,
    uint32_t width,
    uint32_t height,
    LNHandle* outHandle
);

/**
 * HTML canvas に紐づく Window を作成します。(Web 専用)
 *
 * デスクトップビルドでは LN_ERROR_UNKNOWN を返します。
 *
 * @param[in]  canvasSelector canvas の CSS セレクタ (例: "#my_canvas")
 * @param[in]  width          キャンバスの幅 (ピクセル)
 * @param[in]  height         キャンバスの高さ (ピクセル)
 * @param[out] outHandle      作成されたウィンドウのハンドル
 */
extern LUMINO_API LNResult LNWindow_CreateFromCanvas(
    const char* canvasSelector,
    uint32_t width,
    uint32_t height,
    LNHandle* outHandle
);

/**
 * ウィンドウに関連付けられた GraphicsContext のハンドルを取得します。
 * 繰り返し呼び出しても同じハンドルを返します。
 *
 * @param[in]  handle            ウィンドウのハンドル
 * @param[out] outGraphicsContext GraphicsContext のハンドル
 */
extern LUMINO_API LNResult LNWindow_GetGraphicsContext(LNHandle handle, LNHandle* outGraphicsContext);

/**
 * ウィンドウのイベントを処理します。
 *
 * @param[in]  handle      ウィンドウのハンドル
 * @param[out] outQuit 終了フラグ (LN_TRUE でループ終了)
 */
extern LUMINO_API LNResult LNWindow_ProcessEvents(LNHandle handle, LNBool* outQuit);

//------------------------------------------------------------------------------
// 定数
//------------------------------------------------------------------------------

/** 同時に指定できるカラーアタッチメントの最大数です。(OpenGL ES 3.0 の MAX_DRAW_BUFFERS 保証下限) */
#define LN_MAX_COLOR_ATTACHMENTS 4

//------------------------------------------------------------------------------
// レンダーパス記述子の構造体
//------------------------------------------------------------------------------

/**
 * カラーアタッチメントの設定です。
 * @note renderTarget が LN_NULL_HANDLE の場合、バックバッファが使用されます。
 */
typedef struct LNColorAttachmentDesc {
    LNHandle renderTarget;  /**< 描画先テクスチャ (LN_NULL_HANDLE = バックバッファ) */
    float    clearColor[4]; /**< クリアカラー RGBA (loadOp == CLEAR 時に使用) */
    LNLoadOp loadOp;        /**< ロード操作 (デフォルト: LN_LOAD_OP_CLEAR) */
} LNColorAttachmentDesc;

/**
 * デプスステンシルアタッチメントの設定です。
 * @note depthBuffer が LN_NULL_HANDLE の場合、バックバッファのデプスバッファが使用されます。
 */
typedef struct LNDepthStencilAttachmentDesc {
    LNHandle depthBuffer;     /**< デプスバッファ (LN_NULL_HANDLE = バックバッファのデプス) */
    float    clearDepth;      /**< クリアデプス値 (デフォルト: 1.0f、要 LNRenderPassDesc_Init) */
    uint32_t clearStencil;    /**< クリアステンシル値 (デフォルト: 0) */
    LNLoadOp depthLoadOp;     /**< デプスのロード操作 (デフォルト: LN_LOAD_OP_CLEAR) */
    LNLoadOp stencilLoadOp;   /**< ステンシルのロード操作 (デフォルト: LN_LOAD_OP_CLEAR) */
} LNDepthStencilAttachmentDesc;

/**
 * 同一 zIndex 内での描画順です。(二次ソート)
 *
 * zIndex は常に主キーで、このモードはその中での並びだけを決めます。
 * 距離はビュー平面からの距離 (ビュー空間 Z) です。Perspective / Orthographic の両方で機能します。
 * @note 深度ソートはカメラを指定した RenderPass でのみ有効です。
 */
typedef enum LNSortMode {
    /** 投入順 (描画順 = 呼び出し順) です。(既定値) */
    LN_SORT_MODE_STABLE = 0,
    /** 手前から奥 (ビュー平面からの距離が小さい順) です。(不透明の overdraw 削減向け) */
    LN_SORT_MODE_FRONT_TO_BACK = 1,
    /** 奥から手前 (ビュー平面からの距離が大きい順) です。(半透明のアルファ合成向け) */
    LN_SORT_MODE_BACK_TO_FRONT = 2,
} LNSortMode;

/**
 * レンダーパスの設定です。
 * LNRenderPassDesc_Init で初期化してから使用してください。
 */
typedef struct LNRenderPassDesc {
    uint32_t colorAttachmentCount; /**< 使用するカラーアタッチメント数 (0 の場合バックバッファを使用) */
    LNColorAttachmentDesc colorAttachments[LN_MAX_COLOR_ATTACHMENTS]; /**< カラーアタッチメント配列 */
    LNDepthStencilAttachmentDesc depthStencil;     /**< デプスステンシルアタッチメント */
    /**
     * このレンダーパス内でマテリアルから選択する ShaderPass の名前 (例: "Forward", "GBuffer", "Shadow")
     *
     * NULL または空文字列の場合は "Forward" が使用されます。
     * マテリアルがこの名前の ShaderPass を持たない場合、そのメッシュの描画はスキップされます。(Unity の ShaderTagId と同じ)
     * 文字列は LNRenderer_BeginRenderPass の呼び出し中のみ有効である必要があります。
     */
    const char* shaderPassName;
    /**
     * 同一 zIndex 内のスプライト/メッシュの描画順 (デフォルト: LN_SORT_MODE_STABLE)
     *
     * FRONT_TO_BACK / BACK_TO_FRONT はカメラ指定時のみ有効です。
     */
    LNSortMode sortMode;
} LNRenderPassDesc;

//------------------------------------------------------------------------------
// LNGraphicsContext
//------------------------------------------------------------------------------

/**
 * フレームの描画を開始します。
 *
 * 内部で Renderer の beginFrame も呼び出します。
 * width/height が前フレームと異なる場合、SwapChain と深度バッファをリサイズします。
 * 返されたハンドルは graphicsContext が管理するため、LNObject_Release を呼ぶ必要はありません。
 *
 * デバイスロスト (GPU ドライバ更新、ブラウザのタブ復帰など) を検出すると LN_ERROR_DEVICE_LOST を返します。
 * 復旧はこの関数の呼び出しごとに 1 ステップずつ進みます。
 * クライアントはフレームループを回し続けるだけでよく、復旧が完了すると再び LN_OK を返します。
 *
 * ロスト時のハンドルの扱いは次の通りです。
 * - Window / GraphicsContext / Camera のハンドルはロストをまたいで有効です。
 * - Texture / Mesh / Material のハンドルは stale となり、描画に渡してもスキップされます。
 *   復旧後に LNObject_Release で解放して作り直してください。(Release はロスト中も成功する)
 * - RenderTarget / DepthStencil の内容は復旧時に失われます。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  width          描画先の幅 (ピクセル)
 * @param[in]  height         描画先の高さ (ピクセル)
 * @param[out] outRenderer     Renderer のハンドル
 * @param[out] outColorBuffer  現フレームのバックバッファ (SwapChain のカラーテクスチャ) のハンドル
 * @param[out] outDepthBuffer  現フレームのデプスバッファのハンドル
 */
extern LUMINO_API LNResult LNGraphicsContext_BeginFrame(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    LNHandle* outRenderer,
    LNHandle* outColorBuffer,
    LNHandle* outDepthBuffer);

/**
 * LNRenderPassDesc を適切なデフォルト値で初期化します。
 * (clearDepth=1.0f, clearStencil=0, loadOp=CLEAR, renderTarget=NULL_HANDLE)
 *
 * @param[out] desc 初期化するデスクリプタ
 */
extern LUMINO_API void LNRenderPassDesc_Init(LNRenderPassDesc* desc);

/**
 * フレームの描画を終了し、画面に表示します。
 * 内部で Renderer の endFrame と GPU コマンド送信も行います。
 * LNGraphicsContext_BeginFrame を呼んだフレームに対応して呼び出してください。
 */
extern LUMINO_API LNResult LNGraphicsContext_EndFrame(LNHandle graphicsContext);

/**
 * @internal GPU の処理が完了するまで待機します。
 * 通常は必要ありません。ライブラリ内部の問題調査に使用します。
 *
 * Web (WASM) ビルドでは常に LN_ERROR_NOT_SUPPORTED を返します。
 */
extern LUMINO_API LNResult LNGraphicsContext_WaitIdle(LNHandle graphicsContext);

/**
 * 現在のフレームのバックバッファをキャプチャするよう要求します。
 * LNGraphicsContext_EndFrame の前に呼び出してください。
 *
 * 実際の読み戻しは present 直前 (EndFrame 内) に行われます。
 * 読み戻した内容は EndFrame の後に LNGraphicsContext_CaptureBackbuffer で取得します。
 *
 * Web (WASM) ビルドでは常に LN_ERROR_NOT_SUPPORTED を返します。
 *
 * @param[in] graphicsContext GraphicsContext のハンドル
 */
extern LUMINO_API LNResult LNGraphicsContext_RequestCaptureBackbuffer(LNHandle graphicsContext);

/**
 * 直前のフレームのバックバッファの内容を RGBA8 ピクセルデータとして取得します。
 * EndFrame の前に LNGraphicsContext_RequestCaptureBackbuffer を呼び、EndFrame の後にこの関数を呼び出してください。
 * 返されるポインタは、次の LNGraphicsContext_CaptureBackbuffer 呼び出しまで有効です。
 *
 * Web (WASM) ビルドでは常に LN_ERROR_NOT_SUPPORTED を返します。
 * このとき outData に nullptr、outWidth/outHeight に 0 が設定されます。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[out] outData         ピクセルデータの先頭ポインタ
 * @param[out] outWidth        画像の幅 (ピクセル)
 * @param[out] outHeight       画像の高さ (ピクセル)
 */
extern LUMINO_API LNResult LNGraphicsContext_CaptureBackbuffer(
    LNHandle graphicsContext,
    const uint8_t** outData,
    int32_t* outWidth,
    int32_t* outHeight
);

//------------------------------------------------------------------------------
// 値構造体
//------------------------------------------------------------------------------

/**
 * 標準頂点です。(64 bytes, ln::Vertex と同一レイアウト)
 */
typedef struct LNVertex {
    float posX, posY, posZ;
    float normX, normY, normZ;
    float u, v;
    float colorR, colorG, colorB, colorA;
    float tanX, tanY, tanZ, tanW;
} LNVertex;

/**
 * サブメッシュです。(インデックスバッファの部分範囲 + マテリアルインデックス)
 */
typedef struct LNSubMesh {
    uint32_t indexOffset;
    uint32_t indexCount;
    uint32_t materialIndex;
} LNSubMesh;

/**
 * TRS トランスフォームです。
 */
typedef struct LNTransform {
    float posX, posY, posZ;
    float rotX, rotY, rotZ, rotW;   /* クォータニオン (x, y, z, w) */
    float scaleX, scaleY, scaleZ;
} LNTransform;

/**
 * 列優先の 4x4 行列です。(ln::Matrix4x4 と同一レイアウト)
 *
 * 要素は m[col * 4 + row] でアクセスします。
 * 平行移動成分は m[12], m[13], m[14] です。
 * 点の変換は列ベクトル規約 (world = M * (v, 1)) です。
 * TRS では表現できない変換 (非一様スケールと回転によるシアなど) も指定できます。
 */
typedef struct LNMatrix {
    float m[16];
} LNMatrix;

//------------------------------------------------------------------------------
// LNTexture2D
//------------------------------------------------------------------------------

/**
 * 2D テクスチャを作成します。
 *
 * @param[in]  width     幅 (ピクセル)
 * @param[in]  height    高さ (ピクセル)
 * @param[in]  format    テクスチャフォーマット
 * @param[out] outHandle 作成されたテクスチャのハンドル
 */
extern LUMINO_API LNResult LNTexture2D_Create(
    uint32_t width,
    uint32_t height,
    uint32_t format,
    LNHandle* outHandle
);

/**
 * レンダーターゲットテクスチャ (カラーのみ) を作成します。
 *
 * フォーマットはバックバッファと同じで、環境によって BGRA8 / RGBA8 のどちらにもなります。
 * 特定のフォーマットが必要な場合は LNTexture2D_CreateRenderTargetEx を使用してください。
 * 深度バッファは LNTexture2D_CreateDepthStencil で別途作成してください。
 * 作成したテクスチャは LNRenderPassDesc の renderTarget に指定して描画先にできます。
 * 描画後は LNMaterial_SetMainTexture でマテリアルに設定してサンプリングできます。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  width           幅 (ピクセル)
 * @param[in]  height          高さ (ピクセル)
 * @param[out] outHandle       作成されたテクスチャのハンドル
 */
extern LUMINO_API LNResult LNTexture2D_CreateRenderTarget(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    LNHandle* outHandle
);

/**
 * 指定フォーマットのレンダーターゲットテクスチャを作成します。(Sampled | RenderTarget)
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  width           幅 (ピクセル)
 * @param[in]  height          高さ (ピクセル)
 * @param[in]  format          テクスチャフォーマット (LNTextureFormat)
 * @param[out] outHandle       作成されたテクスチャのハンドル
 */
extern LUMINO_API LNResult LNTexture2D_CreateRenderTargetEx(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    uint32_t format,
    LNHandle* outHandle
);

/**
 * 深度ステンシルテクスチャを作成します。
 * 作成されたテクスチャは LNDepthStencilAttachmentDesc の depthBuffer に指定して使用します。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  width           幅 (ピクセル)
 * @param[in]  height          高さ (ピクセル)
 * @param[out] outHandle       作成されたテクスチャのハンドル
 */
extern LUMINO_API LNResult LNTexture2D_CreateDepthStencil(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    LNHandle* outHandle
);

/**
 * 画像ファイルから 2D テクスチャを読み込みます (PNG, JPG, BMP, TGA 等)。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  filePath        画像ファイルパス (UTF-8)
 * @param[out] outHandle       作成されたテクスチャのハンドル
 */
extern LUMINO_API LNResult LNTexture2D_LoadFromFile(
    LNHandle graphicsContext,
    const char* filePath,
    LNHandle* outHandle
);

/**
 * メモリ上の画像データから 2D テクスチャを読み込みます (PNG, JPG, BMP, TGA 等)。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  data            画像データへのポインタ
 * @param[in]  size            データサイズ (バイト)
 * @param[out] outHandle       作成されたテクスチャのハンドル
 */
extern LUMINO_API LNResult LNTexture2D_LoadFromMemory(
    LNHandle graphicsContext,
    const void* data,
    uint32_t size,
    LNHandle* outHandle
);

/**
 * デコード済みのピクセルデータから 2D テクスチャを作成します。
 * ブラウザの createImageBitmap などでデコードしたピクセルのアップロードに使用します。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  width           幅 (ピクセル)
 * @param[in]  height          高さ (ピクセル)
 * @param[in]  format          テクスチャフォーマット (LNTextureFormat)
 * @param[in]  pixelData       ピクセルデータへのポインタ (format で指定されたフォーマットに従う)
 * @param[in]  dataSizeBytes   ピクセルデータサイズ (バイト)
 * @param[out] outHandle       作成されたテクスチャのハンドル
 */
extern LUMINO_API LNResult LNTexture2D_CreateFromPixels(
    LNHandle graphicsContext,
    uint32_t width,
    uint32_t height,
    uint32_t format,
    const void* pixelData,
    uint32_t dataSizeBytes,
    LNHandle* outHandle
);

/**
 * テクスチャの矩形領域へピクセルデータを書き込みます。
 *
 * 引数の並びは WebGPU の queue.writeTexture に合わせています。
 * 対象は LNTexture2D_CreateFromPixels / LNTexture2D_LoadFromMemory / LNTexture2D_LoadFromFile で作成したテクスチャです。
 * レンダーターゲットと深度バッファには書き込めません。(LN_ERROR_INVALID_ARGUMENT)
 * 同一フレーム内の描画は、書き込んだ順序によらずそのフレームで最後に書いた内容を読みます。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  texture         書き込み先テクスチャのハンドル
 * @param[in]  x               書き込み先矩形の左端 (ピクセル)
 * @param[in]  y               書き込み先矩形の上端 (ピクセル)
 * @param[in]  width           書き込み先矩形の幅 (ピクセル)
 * @param[in]  height          書き込み先矩形の高さ (ピクセル)
 * @param[in]  pixelData       ピクセルデータへのポインタ (行は上から下へ詰めて並べる)
 * @param[in]  dataSizeBytes   ピクセルデータサイズ (バイト, width * height * 1 ピクセルのバイト数と一致すること)
 */
extern LUMINO_API LNResult LNTexture2D_WritePixels(
    LNHandle graphicsContext,
    LNHandle texture,
    uint32_t x,
    uint32_t y,
    uint32_t width,
    uint32_t height,
    const void* pixelData,
    uint32_t dataSizeBytes
);

//------------------------------------------------------------------------------
// LNImage
//------------------------------------------------------------------------------

/**
 * メモリ上の画像データ (PNG, JPG, BMP, TGA 等) を RGBA8 ピクセルデータにデコードします。
 * GPU コンテキストは不要です。
 * 返されたピクセルデータは LNImage_FreePixels で解放してください。
 *
 * @param[in]  data          画像データへのポインタ
 * @param[in]  size          データサイズ (バイト)
 * @param[out] outWidth      画像の幅 (ピクセル)
 * @param[out] outHeight     画像の高さ (ピクセル)
 * @param[out] outPixels     デコードされた RGBA8 ピクセルデータへのポインタ
 * @param[out] outPixelsSize ピクセルデータのサイズ (バイト, = width * height * 4)
 */
extern LUMINO_API LNResult LNImage_DecodeFromMemory(
    const void* data,
    uint32_t size,
    uint32_t* outWidth,
    uint32_t* outHeight,
    const void** outPixels,
    uint32_t* outPixelsSize
);

/**
 * LNImage_DecodeFromMemory で確保されたピクセルデータを解放します。
 *
 * @param[in] pixels 解放するピクセルデータへのポインタ
 */
extern LUMINO_API LNResult LNImage_FreePixels(const void* pixels);

//------------------------------------------------------------------------------
// LNShader
//------------------------------------------------------------------------------

/**
 * コンパイル済みシェーダ (.lcsh) のバイナリデータから Shader を作成します。
 *
 * Shader は GPU シェーダモジュールとパイプラインレイアウトを保持する共有オブジェクトです。
 * LNMaterial_CreateFromShader で作成した Material はこれらを共有します。
 * 同一 Shader から Material を何個作っても GPU リソースは増えません。
 * 共有できているかは LNGraphicsProfiler::shaderPassCount で確認できます。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  data            コンパイル済みシェーダのバイナリデータ
 * @param[in]  size            バイナリデータのサイズ (バイト)
 * @param[out] outHandle       作成されたシェーダのハンドル
 */
extern LUMINO_API LNResult LNShader_CreateFromCompiledShader(
    LNHandle graphicsContext,
    const void* data,
    uint32_t size,
    LNHandle* outHandle
);

/**
 * シェーダソースファイル (.slang) を実行時コンパイルして Shader を作成します。
 * デスクトップ環境 (LUMINO_USE_SLANG が有効な場合) のみ使用できます。
 * テストやサンプル向けです。本番環境では LNShader_CreateFromCompiledShader を使用してください。
 *
 * @param[in]  graphicsContext  GraphicsContext のハンドル
 * @param[in]  shaderFilePath   コンパイルする .slang ファイルのパス
 * @param[in]  searchPathOrNull lumino.slang を含むディレクトリのパス (NULL 可)
 * @param[out] outHandle        作成されたシェーダのハンドル
 */
extern LUMINO_API LNResult LNShader_CreateFromShaderSourceFile(
    LNHandle graphicsContext,
    const char* shaderFilePath,
    const char* searchPathOrNull,
    LNHandle* outHandle
);

//------------------------------------------------------------------------------
// LNMaterial
//
// パラメータは GPU で描画されるときに読まれるため、同じフレームでは後勝ちになります。
// 描画ごとに値を変えたい場合は LNMaterial_CreateFromShader でマテリアルを分けてください。
// 詳細は docs/graphics-conventions.md の「マテリアルのパラメータが読まれるタイミング」を参照してください。
//------------------------------------------------------------------------------

/** 合成方法 */
typedef enum LNBlendMode {
    /** 通常 */
    LN_BLEND_MODE_NORMAL = 0,
    /** アルファブレンド (RGB をアルファブレンドし、A を加算合成) */
    LN_BLEND_MODE_ALPHA = 1,
    /** 加算合成 */
    LN_BLEND_MODE_ADD = 2,
    /** 減算合成 */
    LN_BLEND_MODE_SUBTRACT = 3,
    /** 乗算合成 */
    LN_BLEND_MODE_MULTIPLY = 4,
    /**
     * 乗算済みアルファのアルファブレンド (色も A も One, OneMinusSrcAlpha)
     * シェーダが RGB に A を掛けた色を出力する場合に使います。
     */
    LN_BLEND_MODE_PREMULTIPLIED_ALPHA = 5,
    /** 比較 (暗) 合成 (RGBA の各成分で小さい方を残す。アルファは考慮しない) */
    LN_BLEND_MODE_MIN = 6,
    /** 比較 (明) 合成 (RGBA の各成分で大きい方を残す。アルファは考慮しない) */
    LN_BLEND_MODE_MAX = 7,
} LNBlendMode;

/** 比較関数 (深度テストなどで使います) */
typedef enum LNCompareFunction {
    /** 常に不合格 */
    LN_COMPARE_FUNCTION_NEVER = 0,
    /** 新しい値 < 既存の値 で合格 (深度テストの既定) */
    LN_COMPARE_FUNCTION_LESS = 1,
    /** 新しい値 <= 既存の値 で合格 */
    LN_COMPARE_FUNCTION_LESS_EQUAL = 2,
    /** 新しい値 > 既存の値 で合格 */
    LN_COMPARE_FUNCTION_GREATER = 3,
    /** 新しい値 >= 既存の値 で合格 */
    LN_COMPARE_FUNCTION_GREATER_EQUAL = 4,
    /** 新しい値 == 既存の値 で合格 */
    LN_COMPARE_FUNCTION_EQUAL = 5,
    /** 新しい値 != 既存の値 で合格 */
    LN_COMPARE_FUNCTION_NOT_EQUAL = 6,
    /** 常に合格 */
    LN_COMPARE_FUNCTION_ALWAYS = 7,
} LNCompareFunction;

/** プリミティブの組み立て方 (メッシュの頂点をどう繋いで描くか) */
typedef enum LNPrimitiveTopology {
    /** 頂点 3 つごとに 1 つの三角形 (既定) */
    LN_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST = 0,
    /** 連続する三角形の帯 */
    LN_PRIMITIVE_TOPOLOGY_TRIANGLE_STRIP = 1,
    /** 頂点 2 つごとに 1 本の線 */
    LN_PRIMITIVE_TOPOLOGY_LINE_LIST = 2,
    /** 連続する折れ線 */
    LN_PRIMITIVE_TOPOLOGY_LINE_STRIP = 3,
    /** 頂点ごとに 1 つの点 */
    LN_PRIMITIVE_TOPOLOGY_POINT_LIST = 4,
} LNPrimitiveTopology;

/** テクスチャのフィルタリング方法 */
typedef enum LNTextureFilterMode {
    /** 最近傍 (ドット絵の拡大表示向け) */
    LN_TEXTURE_FILTER_MODE_NEAREST = 0,
    /** 線形補間 (デフォルト) */
    LN_TEXTURE_FILTER_MODE_LINEAR  = 1,
} LNTextureFilterMode;

/** テクスチャ座標が 0.0 - 1.0 の範囲外になったときの回り込み方法 */
typedef enum LNTextureAddressMode {
    /** 繰り返し (タイリングする模様やノイズテクスチャ向け) */
    LN_TEXTURE_ADDRESS_MODE_REPEAT          = 0,
    /** 反転繰り返し */
    LN_TEXTURE_ADDRESS_MODE_MIRRORED_REPEAT = 1,
    /** 端のピクセルを引き伸ばす (デフォルト) */
    LN_TEXTURE_ADDRESS_MODE_CLAMP_TO_EDGE   = 2,
} LNTextureAddressMode;

/** ポリゴンのカリングモード */
typedef enum LNCullMode {
    /** カリングなし (両面描画) */
    LN_CULL_MODE_NONE  = 0,
    /** 前面をカリング */
    LN_CULL_MODE_FRONT = 1,
    /** 背面をカリング (デフォルト) */
    LN_CULL_MODE_BACK  = 2,
} LNCullMode;

/**
 * ビルトインシェーダを指定してマテリアルを作成します。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  shader          使用するビルトインシェーダ
 * @param[out] outHandle       作成されたマテリアルのハンドル
 */
extern LUMINO_API LNResult LNMaterial_CreateFromBuiltinShader(
    LNHandle graphicsContext,
    LNBuiltinShader shader,
    LNHandle* outHandle
);

/**
 * 作成済みの Shader からマテリアルを作成します。
 *
 * GPU シェーダモジュールとパイプラインレイアウトは Shader のものを共有します。
 * 同一 Shader から Material を何個作っても GPU リソースは増えません。
 *
 * @param[in]  shader    LNShader_CreateFromCompiledShader 等で作成したシェーダのハンドル
 * @param[out] outHandle 作成されたマテリアルのハンドル
 */
extern LUMINO_API LNResult LNMaterial_CreateFromShader(
    LNHandle shader,
    LNHandle* outHandle
);

/**
 * コンパイル済みシェーダ (.lcsh) のバイナリデータからマテリアルを作成します。
 *
 * 呼び出しごとに GPU シェーダモジュールとパイプラインレイアウトを新規作成します。
 * 同一シェーダから複数の Material を作る場合は LNShader_CreateFromCompiledShader と LNMaterial_CreateFromShader を使用してください。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  data            コンパイル済みシェーダのバイナリデータ
 * @param[in]  size            バイナリデータのサイズ (バイト)
 * @param[out] outHandle       作成されたマテリアルのハンドル
 */
extern LUMINO_API LNResult LNMaterial_CreateFromCompiledShader(
    LNHandle graphicsContext,
    const void* data,
    uint32_t size,
    LNHandle* outHandle
);

/**
 * シェーダソースファイル (.slang) を実行時コンパイルしてマテリアルを作成します。
 * デスクトップ環境 (LUMINO_USE_SLANG が有効な場合) のみ使用できます。
 * テストやサンプル向けです。本番環境では LNMaterial_CreateFromCompiledShader を使用してください。
 *
 * @param[in]  graphicsContext  GraphicsContext のハンドル
 * @param[in]  shaderFilePath   コンパイルする .slang ファイルのパス
 * @param[in]  searchPathOrNull lumino.slang を含むディレクトリのパス (NULL 可)
 * @param[out] outHandle       作成されたマテリアルのハンドル
 */
extern LUMINO_API LNResult LNMaterial_CreateFromShaderSourceFile(
    LNHandle graphicsContext,
    const char* shaderFilePath,
    const char* searchPathOrNull,
    LNHandle* outHandle
);

/**
 * マテリアルのベースカラーを設定します。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] r,g,b,a  カラー成分 (0.0 - 1.0)
 */
extern LUMINO_API LNResult LNMaterial_SetColor(
    LNHandle material,
    float r, float g, float b, float a
);

/**
 * マテリアルのメインテクスチャを設定します。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] texture  Texture のハンドル
 */
extern LUMINO_API LNResult LNMaterial_SetMainTexture(
    LNHandle material,
    LNHandle texture
);

/**
 * シェーダの float4 パラメータを名前で設定します。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] name     シェーダ内の uniform 変数名 (UTF-8)
 * @param[in] values   設定する値 (float x 4)
 */
extern LUMINO_API LNResult LNMaterial_SetFloat4(
    LNHandle material,
    const char* name,
    const float* values
);

/**
 * シェーダの float4x4 パラメータを名前で設定します。
 *
 * values は LNMatrix::m と同じ列優先の 16 要素です。(values[12], values[13], values[14] が平行移動)
 * 並べ替えずに定数バッファへ 64 バイトそのまま書き込みます。
 * LNCamera_SetMatrices で渡す行列と同じ書き方なので、呼び出し側で転置する必要はありません。
 * 全バックエンドで同じ結果になります。
 *
 * シェーダで uniform float4x4 M と宣言し、行列 A を渡した場合:
 * - mul(M, v) は数学の A * v です。(mul(ln_ViewProjection, v) と同じ書き方)
 * - M[i] は数学の i 行目 (values[i], values[4 + i], values[8 + i], values[12 + i]) です。
 * - M[i][j] は A の i 行 j 列 = values[j * 4 + i] です。
 *
 * 名前が見つからない、または定数バッファの範囲に収まらない場合は何もせず LN_OK を返します。
 * パラメータは GPU で描画されるときに読まれるため、同じフレームでは後勝ちです。
 * 1 フレームの中で別の値で描くには Material を分けてください。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] name     シェーダ内の uniform 変数名 (UTF-8)
 * @param[in] values   設定する値 (列優先の float x 16)
 */
extern LUMINO_API LNResult LNMaterial_SetMatrix(
    LNHandle material,
    const char* name,
    const float* values
);

/**
 * シェーダの float パラメータを名前で設定します。
 *
 * 組み込みの Unlit では "alphaCutoff" (アルファテストの閾値) に使います。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] name     シェーダ内の uniform 変数名 (UTF-8)
 * @param[in] value    設定する値
 */
extern LUMINO_API LNResult LNMaterial_SetFloat(
    LNHandle material,
    const char* name,
    float value
);

/**
 * シェーダバインディング名でテクスチャを設定します。
 * シェーダの uniform Texture2D 変数名 (例: "u_sceneColor") を指定します。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] name     シェーダ内のテクスチャバインディング名 (UTF-8)
 * @param[in] texture  Texture のハンドル
 */
extern LUMINO_API LNResult LNMaterial_SetNamedTexture(
    LNHandle material,
    const char* name,
    LNHandle texture
);

/**
 * マテリアル全体のテクスチャサンプリング方法を設定します。
 *
 * このマテリアルが参照する全テクスチャの既定値になります。
 * 個別のテクスチャは LNMaterial_SetNamedSamplerState で上書きできます。
 * 既定は LN_TEXTURE_FILTER_MODE_LINEAR + LN_TEXTURE_ADDRESS_MODE_CLAMP_TO_EDGE です。
 *
 * @param[in] material    マテリアルのハンドル
 * @param[in] filterMode  拡大/縮小フィルタ
 * @param[in] addressMode UV が 0.0 - 1.0 の範囲外に出たときの回り込み方法
 */
extern LUMINO_API LNResult LNMaterial_SetSamplerState(
    LNHandle material,
    LNTextureFilterMode filterMode,
    LNTextureAddressMode addressMode
);

/**
 * 名前付きテクスチャ 1 スロットのサンプリング方法を設定します。
 * LNMaterial_SetSamplerState によるマテリアル単位の設定を上書きします。
 *
 * name にはシェーダの uniform Texture2D 変数名 (例: "u_sceneColor") を指定します。
 * ペアになる SamplerState 変数名 (例: "u_sceneColorSampler") ではありません。
 *
 * @param[in] material    マテリアルのハンドル
 * @param[in] name        シェーダ内のテクスチャバインディング名 (UTF-8)
 * @param[in] filterMode  拡大/縮小フィルタ
 * @param[in] addressMode UV が 0.0 - 1.0 の範囲外に出たときの回り込み方法
 */
extern LUMINO_API LNResult LNMaterial_SetNamedSamplerState(
    LNHandle material,
    const char* name,
    LNTextureFilterMode filterMode,
    LNTextureAddressMode addressMode
);

/**
 * マテリアルのブレンドモードを設定します。
 *
 * @param[in] material  マテリアルのハンドル
 * @param[in] blendMode 合成方法
 */
extern LUMINO_API LNResult LNMaterial_SetBlendMode(
    LNHandle material,
    LNBlendMode blendMode
);

/**
 * マテリアルのカリングモードを設定します。
 *
 * @param[in] material  マテリアルのハンドル
 * @param[in] cullMode  カリングモード
 */
extern LUMINO_API LNResult LNMaterial_SetCullMode(
    LNHandle material,
    LNCullMode cullMode
);

/**
 * マテリアルのデプステスト有効/無効を設定します。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] enabled  LN_TRUE: 有効, LN_FALSE: 無効
 */
extern LUMINO_API LNResult LNMaterial_SetDepthTestEnabled(
    LNHandle material,
    LNBool enabled
);

/**
 * マテリアルのデプス書き込み有効/無効を設定します。
 * 呼ばない場合は、ブレンドモードが LN_BLEND_MODE_NORMAL のときだけ書き込みます。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] enabled  LN_TRUE: 有効, LN_FALSE: 無効
 */
extern LUMINO_API LNResult LNMaterial_SetDepthWriteEnabled(
    LNHandle material,
    LNBool enabled
);

/**
 * マテリアルの深度テストの比較関数を設定します。(Default: LN_COMPARE_FUNCTION_LESS)
 * 深度テストが無効のときは無視されます。
 *
 * @param[in] material マテリアルのハンドル
 * @param[in] func     比較関数
 */
extern LUMINO_API LNResult LNMaterial_SetDepthCompareFunction(
    LNHandle material,
    LNCompareFunction func
);

//------------------------------------------------------------------------------
// LNMesh
//------------------------------------------------------------------------------

/**
 * 頂点データとインデックスデータからメッシュを作成します。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  vertices        LNVertex 配列
 * @param[in]  vertexCount     頂点数
 * @param[in]  indices         uint32_t インデックス配列
 * @param[in]  indexCount       インデックス数
 * @param[in]  submeshes       LNSubMesh 配列
 * @param[in]  submeshCount     サブメッシュ数
 * @param[out] outHandle        作成されたメッシュのハンドル
 */
extern LUMINO_API LNResult LNMesh_Create(
    LNHandle graphicsContext,
    const LNVertex* vertices,
    uint32_t vertexCount,
    const uint32_t* indices,
    uint32_t indexCount,
    const LNSubMesh* submeshes,
    uint32_t submeshCount,
    LNHandle* outHandle
);

/**
 * プリミティブの組み立て方を指定してメッシュを作成します。
 * LNMesh_Create は topology に LN_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST を指定した場合と同じです。
 * 線 (LINE_LIST / LINE_STRIP) の太さは 1px 固定です。
 *
 * @param[in]  topology プリミティブの組み立て方
 * @see LNMesh_Create (その他の引数)
 */
extern LUMINO_API LNResult LNMesh_CreateWithTopology(
    LNHandle graphicsContext,
    const LNVertex* vertices,
    uint32_t vertexCount,
    const uint32_t* indices,
    uint32_t indexCount,
    const LNSubMesh* submeshes,
    uint32_t submeshCount,
    LNPrimitiveTopology topology,
    LNHandle* outHandle
);

/**
 * 毎フレーム CPU から更新可能な動的メッシュを作成します。
 * 内部で host-visible なバッファを確保します。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[in]  maxVertexCount  最大頂点数
 * @param[in]  maxIndexCount   最大インデックス数
 * @param[out] outHandle        作成されたメッシュのハンドル
 */
extern LUMINO_API LNResult LNMesh_CreateDynamic(
    LNHandle graphicsContext,
    uint32_t maxVertexCount,
    uint32_t maxIndexCount,
    LNHandle* outHandle
);

/**
 * 動的メッシュの頂点データを更新します。
 *
 * @param[in] mesh         メッシュのハンドル
 * @param[in] firstVertex  書き込み開始頂点インデックス
 * @param[in] vertices     LNVertex 配列
 * @param[in] count        頂点数
 */
extern LUMINO_API LNResult LNMesh_UpdateVertices(
    LNHandle mesh,
    uint32_t firstVertex,
    const LNVertex* vertices,
    uint32_t count
);

/**
 * 動的メッシュのインデックスデータを更新します。
 *
 * @param[in] mesh        メッシュのハンドル
 * @param[in] firstIndex  書き込み開始インデックスオフセット
 * @param[in] indices     uint32_t インデックス配列
 * @param[in] count       インデックス数
 */
extern LUMINO_API LNResult LNMesh_UpdateIndices(
    LNHandle mesh,
    uint32_t firstIndex,
    const uint32_t* indices,
    uint32_t count
);

/**
 * メッシュのサブメッシュ配列を差し替えます。
 * マテリアルスロットは必要に応じて拡張されます。
 *
 * @param[in] mesh          メッシュのハンドル
 * @param[in] submeshes     LNSubMesh 配列
 * @param[in] submeshCount  サブメッシュ数
 */
extern LUMINO_API LNResult LNMesh_SetSubMeshes(
    LNHandle mesh,
    const LNSubMesh* submeshes,
    uint32_t submeshCount
);

/**
 * メッシュの指定マテリアルスロットにマテリアルを設定します。
 *
 * @param[in] mesh            メッシュのハンドル
 * @param[in] materialIndex   マテリアルスロットインデックス
 * @param[in] material        マテリアルのハンドル
 */
extern LUMINO_API LNResult LNMesh_SetMaterial(
    LNHandle mesh,
    uint32_t materialIndex,
    LNHandle material
);

//------------------------------------------------------------------------------
// LNCamera
//------------------------------------------------------------------------------

/**
 * デフォルト設定のカメラを作成します。
 *
 * @param[out] outHandle 作成されたカメラのハンドル
 */
extern LUMINO_API LNResult LNCamera_Create(LNHandle* outHandle);

/**
 * カメラに透視投影を設定します。
 *
 * @param[in] camera   カメラのハンドル
 * @param[in] fovY     垂直視野角 (ラジアン)
 * @param[in] aspect   アスペクト比 (幅 / 高さ)
 * @param[in] nearClip ニアクリップ距離
 * @param[in] farClip  ファークリップ距離
 */
extern LUMINO_API LNResult LNCamera_SetPerspective(
    LNHandle camera,
    float fovY, float aspect, float nearClip, float farClip
);

/**
 * カメラに正射影投影を設定します。
 *
 * @param[in] camera   カメラのハンドル
 * @param[in] width    投影幅
 * @param[in] height   投影高さ
 * @param[in] nearClip ニアクリップ距離
 * @param[in] farClip  ファークリップ距離
 */
extern LUMINO_API LNResult LNCamera_SetOrthographic(
    LNHandle camera,
    float width, float height, float nearClip, float farClip
);

/**
 * カメラに 2D 用の正射影投影 (左上原点、Y 軸下向き) を設定します。
 *
 * 画面座標 (0, 0) が左上、(width, height) が右下に対応します。
 * ビュー行列は単位行列に設定されます。
 * LNRenderer_DrawSprite のスプライト頂点は左上原点、Y 軸下向きで生成されます。(UV 反転やカリング設定の変更は不要)
 * pivotX, pivotY で原点の位置を指定します。(0,0) で左上、(0.5,0.5) で画面中央、(1,1) で右下が原点になります。
 *
 * @note 3D メッシュ (LNRenderer_DrawMesh) はワインディングが反転します。
 *       マテリアルの CullMode を None にするか、フロントフェイス向きを CW に揃えてください。
 *
 * @param[in] camera   カメラのハンドル
 * @param[in] width    画面幅 (ピクセル)
 * @param[in] height   画面高さ (ピクセル)
 * @param[in] nearClip ニアクリップ距離
 * @param[in] farClip  ファークリップ距離
 * @param[in] pivotX   原点の水平位置 (0..1)。0=左, 0.5=中央, 1=右
 * @param[in] pivotY   原点の垂直位置 (0..1)。0=上, 0.5=中央, 1=下
 */
extern LUMINO_API LNResult LNCamera_SetOrthographic2D(
    LNHandle camera,
    float width, float height, float nearClip, float farClip,
    float pivotX, float pivotY
);

/**
 * カメラの注視点を設定します。
 *
 * @param[in] camera                   カメラのハンドル
 * @param[in] eyeX, eyeY, eyeZ        視点位置
 * @param[in] targetX, targetY, targetZ 注視点
 * @param[in] upX, upY, upZ            上方向ベクトル
 */
extern LUMINO_API LNResult LNCamera_SetLookAt(
    LNHandle camera,
    float eyeX, float eyeY, float eyeZ,
    float targetX, float targetY, float targetZ,
    float upX, float upY, float upZ
);

/**
 * カメラのビュー行列とプロジェクション行列を直接設定します。
 *
 * @param[in] camera       カメラのハンドル
 * @param[in] viewMatrix   ビュー行列 (float x 16, 列優先)
 * @param[in] projMatrix   プロジェクション行列 (float x 16, 列優先)
 * @param[in] is2D         2D モードフラグ (LN_TRUE: 2D, LN_FALSE: 3D)
 */
extern LUMINO_API LNResult LNCamera_SetMatrices(
    LNHandle camera,
    const float* viewMatrix,
    const float* projMatrix,
    LNBool is2D
);

//------------------------------------------------------------------------------
// LNRenderer
//------------------------------------------------------------------------------

/**
 * レンダーパスを開始します。
 *
 * desc は LNRenderPassDesc_Init で初期化してから使用してください。
 * renderTarget / depthBuffer が LN_NULL_HANDLE の場合、バックバッファが使用されます。
 * cameraOrNull を指定した場合、カメラデータを set=0 の View UBO にアップロードします。
 * cameraOrNull が LN_NULL_HANDLE の場合は単位行列のビューデータを使います。(LNRenderer_DrawScreenRect など NDC で描く用途)
 *
 * @param[in] renderer         Renderer のハンドル
 * @param[in] graphicsContext  GraphicsContext のハンドル (バックバッファ取得用)
 * @param[in] desc             レンダーパスの設定
 * @param[in] cameraOrNull     カメラのハンドル (LN_NULL_HANDLE でカメラなし)
 */
extern LUMINO_API LNResult LNRenderer_BeginRenderPass(
    LNHandle renderer,
    LNHandle graphicsContext,
    const LNRenderPassDesc* desc,
    LNHandle cameraOrNull
);

/**
 * レンダーパスを終了します。
 *
 * @param[in] renderer Renderer のハンドル
 */
extern LUMINO_API LNResult LNRenderer_EndRenderPass(LNHandle renderer);

/**
 * メッシュ描画コマンドを内部コマンドバッファに蓄積します。
 * 蓄積されたコマンドは LNRenderer_EndRenderPass 時にソート、バッチ化され、描画されます。
 * メッシュに設定されたマテリアルを使用します。
 *
 * @param[in] renderer   Renderer のハンドル
 * @param[in] mesh       メッシュのハンドル
 * @param[in] transform  LNTransform へのポインタ (NULL で単位変換)
 * @param[in] zIndex     ソート優先度
 */
extern LUMINO_API LNResult LNRenderer_DrawMesh(
    LNHandle renderer,
    LNHandle mesh,
    const LNTransform* transform,
    int32_t zIndex
);

/**
 * メッシュを即座に描画します。(バッチ化なし)
 *
 * @param[in] renderer   Renderer のハンドル
 * @param[in] mesh       メッシュのハンドル
 * @param[in] transform  LNTransform へのポインタ (NULL で単位変換)
 */
extern LUMINO_API LNResult LNRenderer_DrawMeshImmediate(
    LNHandle renderer,
    LNHandle mesh,
    const LNTransform* transform
);

/**
 * メッシュを指定マテリアルで即座に描画します。(バッチ化なし)
 * メッシュに設定されたマテリアルではなく、引数のマテリアルを使用します。
 *
 * @param[in] renderer  Renderer のハンドル
 * @param[in] mesh      メッシュのハンドル
 * @param[in] transform ワールドトランスフォーム (NULL で単位行列)
 * @param[in] material  マテリアルのハンドル
 */
extern LUMINO_API LNResult LNRenderer_DrawMeshImmediateWithMaterial(
    LNHandle renderer,
    LNHandle mesh,
    const LNTransform* transform,
    LNHandle material
);

/**
 * NDC [-1,1]x[-1,1] を覆う矩形を指定マテリアルで描画します。(ポストプロセス用)
 *
 * @param[in] renderer  Renderer のハンドル
 * @param[in] material  マテリアルのハンドル
 */
extern LUMINO_API LNResult LNRenderer_DrawScreenRect(
    LNHandle renderer,
    LNHandle material
);

/**
 * スプライト描画コマンドを内部コマンドバッファに蓄積します。
 *
 * size と pivot で決まるローカル矩形を offset だけずらし、transform でワールド空間へ配置します。
 * (world = transform * (localCorner + offset))
 * 位置、回転、スケールは transform に畳み込んでください。
 * offset は、Tilemap のように transform を共有しつつタイルごとの位置だけを変えるために使います。
 *
 * 頂点の法線は、ローカルの法線 (0, 0, 1) を transform の逆転置で変換して正規化したワールド座標の法線です。
 * 頂点はワールド座標でまとめて描くため、シェーダの ln_World と ln_WorldIT は単位行列です。
 * そのため、メッシュと同じ式 normalize(mul(ln_WorldIT, float4(input.normal, 0)).xyz) でスプライトも扱えます。
 * 2D の変換 (z 軸まわりの回転、x, y の拡大や反転、平行移動) では法線は (0, 0, 1) のままです。
 * 行列式が 0 で向きが決まらないときは (0, 0, 1) になります。
 * 接ベクトル (tangent) は (1, 0, 0, 1) で固定です。
 *
 * 蓄積されたコマンドは LNRenderer_EndRenderPass 時にソート、バッチ化され、描画されます。
 *
 * @param[in] renderer  Renderer のハンドル
 * @param[in] material  マテリアルのハンドル
 * @param[in] zIndex    ソート優先度
 * @param[in] transform LNMatrix へのポインタ (ワールド変換行列, NULL で単位行列)
 * @param[in] offsetX,offsetY ノードローカル空間でのスプライト位置 (transform 適用前に加算)
 *                            矩形上の pivot 位置がこの座標に配置されます。
 * @param[in] sizeW,sizeH     サイズ (ローカル)
 * @param[in] pivotX,pivotY   矩形上の基準点 (0.0-1.0, (0,0)=左上, (0.5,0.5)=中央, (1,1)=右下)
 *                            この点が offset 位置に配置され、transform の回転軸にもなります。
 * @param[in] uvX,uvY,uvW,uvH UV 矩形
 * @param[in] colorR,colorG,colorB,colorA 頂点カラー
 *
 * ## DrawMesh と DrawSprite
 * 4 頂点の四角形 Mesh を 5000 個描画する場合、DrawMesh は 5000 ドローコール、DrawSprite は 1 ドローコールになります。
 * Intel Core i9, GeForce RTX 3070 の環境で、前者は 20ms 近く、後者は 1ms 未満でした。
 * 同一マテリアルで多数のスプライトを描画する場合は DrawSprite を使用してください。
 */
extern LUMINO_API LNResult LNRenderer_DrawSprite(
    LNHandle renderer,
    LNHandle material,
    int32_t zIndex,
    const LNMatrix* transform,
    float offsetX, float offsetY,
    float sizeW, float sizeH,
    float pivotX, float pivotY,
    float uvX, float uvY, float uvW, float uvH,
    float colorR, float colorG, float colorB, float colorA
);

/**
 * ステンシルマスクをプッシュします。
 *
 * mesh をステンシルバッファにのみ描画します。(カラー書き込みなし)
 * 以降の描画はマスク領域内のみに制限されます。
 * ネストできます。(内部でステンシル参照値をインクリメントする)
 *
 * @param[in] renderer   Renderer のハンドル
 * @param[in] mesh       マスク形状のメッシュ (アルファマスクテクスチャ付き)
 * @param[in] transform  LNTransform へのポインタ (NULL で単位変換)
 * @param[in] material   マスク描画に使うマテリアルのハンドル
 */
extern LUMINO_API LNResult LNRenderer_PushStencilMask(
    LNHandle renderer,
    LNHandle mesh,
    const LNTransform* transform,
    LNHandle material
);

/**
 * 直前の PushStencilMask に対応するマスクを解除します。
 * 内部でマスクメッシュを再描画してステンシル値をデクリメントします。
 *
 * @param[in] renderer Renderer のハンドル
 */
extern LUMINO_API LNResult LNRenderer_PopStencilMask(LNHandle renderer);

/**
 * 以降の描画をシザー矩形の内側に制限します。
 *
 * 座標は現在のレンダーパスのカラーターゲットのピクセル座標 (左上原点) です。
 * ターゲットの範囲外は切り詰めるため、負の座標やターゲットより大きい矩形もそのまま渡せます。
 * 幅か高さが 0 以下なら、以降の描画は何も出力されなくなります。
 * 設定はレンダーパスの中だけで有効で、LNRenderer_BeginRenderPass でターゲット全体に戻ります。
 * パスの途中でターゲット全体に戻すには、(0, 0, INT32_MAX, INT32_MAX) を渡してください。
 *
 * 呼び出しより前に積んだ描画には効きません。(それまでの描画コマンドを先に描画する)
 * そのため zIndex によるソートは、この呼び出しの前後で区切られます。
 * ステンシルマスクの解除もシザーの内側だけに効きます。PushStencilMask と PopStencilMask の間ではシザーを変えないでください。
 *
 * @param[in] renderer       Renderer のハンドル
 * @param[in] x,y            矩形の左上 (ピクセル)
 * @param[in] width,height   矩形のサイズ (ピクセル)
 * @return レンダーパスの外で呼び出した場合は LN_ERROR_UNKNOWN
 */
extern LUMINO_API LNResult LNRenderer_SetScissorRect(
    LNHandle renderer,
    int32_t x, int32_t y,
    int32_t width, int32_t height
);

/**
 * パーティクルのインスタンスの描画器 1 つを描く描画コマンドを内部コマンドバッファに蓄積します。
 *
 * LNRenderer_DrawSprite と同じくソートとバッチの対象です。
 * 粒は LNRenderer_EndRenderPass 時にワールドから読み出して頂点に展開します。(粒の数によらず FFI は 1 回)
 * 連続する同じ Material の描画は 1 回のドローコールにまとめられます。
 *
 * 四角形は粒の空間 (Y-Up) で組み立て、transform で描画先の空間へ移します。
 * Y-Down の 2D カメラ (LNCamera_SetOrthographic2D) で描くときは、y と z を反転する行列を掛けてください。
 * テクスチャ、ブレンド、照明の有無は material で決まります。
 * world は LNRenderer_EndRenderPass まで解放しないでください。
 *
 * @param[in] renderer      Renderer のハンドル
 * @param[in] material      マテリアルのハンドル
 * @param[in] world         LNParticleWorld のハンドル
 * @param[in] instance      インスタンスのハンドル (クライアントが採番したもの)
 * @param[in] rendererIndex 定義の描画器のインデックス (全エミッタの renderers を順に並べたもの)
 * @param[in] zIndex        ソート優先度
 * @param[in] transform     粒の空間から描画先の空間への変換行列 (NULL で単位行列)
 */
extern LUMINO_API LNResult LNRenderer_DrawParticles(
    LNHandle renderer,
    LNHandle material,
    LNHandle world,
    uint32_t instance,
    uint32_t rendererIndex,
    int32_t zIndex,
    const LNMatrix* transform
);

//------------------------------------------------------------------------------
// LNParticleEffectDesc
//
// パーティクルエフェクトの定義 (GPU リソースは持たない)
// JSON の検証、既定値の補完、バイナリへの変換は luminojs が行う
// 座標系は Y-Up の右手系、角度は反時計回りが正
//------------------------------------------------------------------------------

/**
 * バイナリからパーティクルエフェクトの定義を作成します。
 * バイナリは luminojs の compileParticleEffect が出力したものです。
 *
 * @param[in]  data      バイナリの先頭
 * @param[in]  size      バイナリのバイト数
 * @param[out] outHandle 作成した定義のハンドル (LNObject_Release で解放する)
 * @return 形式が正しくない場合は LN_ERROR_INVALID_ARGUMENT、バージョンが未対応なら LN_ERROR_NOT_SUPPORTED
 */
extern LUMINO_API LNResult LNParticleEffectDesc_CreateFromBinary(
    const void* data,
    uint32_t size,
    LNHandle* outHandle
);

/**
 * 描画器が使うテクスチャの大きさ (px) を設定します。
 * 粒の大きさ 1 は、テクスチャのコマ 1 つ分 (flipbook なら幅 / cols, 高さ / rows) です。
 * 既定は 1 x 1 です。
 *
 * @param[in] desc          定義のハンドル
 * @param[in] rendererIndex 描画器のインデックス
 * @param[in] width,height  テクスチャの大きさ (px)
 */
extern LUMINO_API LNResult LNParticleEffectDesc_SetTextureSize(
    LNHandle desc,
    uint32_t rendererIndex,
    float width,
    float height
);

//------------------------------------------------------------------------------
// LNParticleWorld
//
// パーティクルのインスタンスを固定容量で管理し、固定ステップでシミュレーションする
// 1 フレームの FFI は Submit, Update の 2 回と、描画器ごとの LNRenderer_DrawParticles だけ
// インスタンスの生成や設定はすべてコマンドバッファ (LNParticleCommand) で送る
//------------------------------------------------------------------------------

/**
 * パーティクルのワールドを作成します。
 *
 * @param[in]  settings  設定
 * @param[out] outHandle 作成したワールドのハンドル (LNObject_Release で解放する)
 */
extern LUMINO_API LNResult LNParticleWorld_Create(
    const LNParticleWorldSettings* settings,
    LNHandle* outHandle
);

/**
 * コマンドバッファを処理します。(形式は LNParticleCommand を参照)
 * 破棄済みのインスタンスへのコマンドは無視します。
 *
 * @param[in] world    ワールドのハンドル
 * @param[in] commands コマンドバッファの先頭
 * @param[in] size     コマンドバッファのバイト数
 * @return 形式が正しくない場合は LN_ERROR_INVALID_ARGUMENT (そのコマンドより前は処理済み)
 */
extern LUMINO_API LNResult LNParticleWorld_Submit(
    LNHandle world,
    const void* commands,
    uint32_t size
);

/**
 * 経過秒数を渡してシミュレーションを進めます。
 * 渡された秒数をためて固定ステップの倍数だけ進めます。
 * 余りは描画時の位置の補間に使います。
 * 1 回で進めるのは最大 4 ステップで、それ以上の遅れは捨てます。
 *
 * @param[in] world          ワールドのハンドル
 * @param[in] elapsedSeconds 前回からの経過秒数
 */
extern LUMINO_API LNResult LNParticleWorld_Update(
    LNHandle world,
    float elapsedSeconds
);

/**
 * ワールドの共有状態を取得します。
 * 指す先はワールドが生きている間有効です。
 * 内容は Submit / Update のたびに更新されます。
 *
 * @param[in]  world    ワールドのハンドル
 * @param[out] outState 共有状態へのポインタ
 */
extern LUMINO_API LNResult LNParticleWorld_GetSharedState(
    LNHandle world,
    const LNParticleWorldSharedState** outState
);

/**
 * インスタンスの状態のハッシュを取得します。
 * 位置は 1/1024 px に量子化してから求めます。
 * ネイティブと WASM の結果の一致を確かめるために使用します。
 *
 * @param[in]  world    ワールドのハンドル
 * @param[in]  instance インスタンスのハンドル
 * @param[out] outHash  ハッシュ (インスタンスが無ければ 0)
 */
extern LUMINO_API LNResult LNParticleWorld_GetStateHash(
    LNHandle world,
    uint32_t instance,
    uint32_t* outHash
);

//------------------------------------------------------------------------------
// LNDebug
//------------------------------------------------------------------------------

/**
 * グラフィックスプロファイリング情報です。
 */
typedef struct LNGraphicsProfiler {
    /** 現在フレームのドローコール数 */
    int32_t drawCallCount;

    /** 実際のフレームレート (FPS) */
    float fps;

    /** 直前フレームの所要時間 (ミリ秒) */
    float lastFrameTimeMs;

    /**
     * 生存しているシェーダパスの数 (プロセス全体, フレームでリセットされない)
     *
     * 1 パスは GPU シェーダモジュール 2 個 (頂点/フラグメント) とパイプラインレイアウト 1 個を所有します。
     * LNMaterial_CreateFromShader で同じ Shader から Material を増やしてもこの値は増えません。
     * LNMaterial_CreateFromCompiledShader は呼び出しごとに増えます。
     * ビルトインシェーダの分も含まれるため、Material を増やしたときの増分で確認してください。
     */
    int32_t shaderPassCount;

    /**
     * マテリアル BindGroup キャッシュのエントリ数 (フレームでリセットされない)
     *
     * Material の破棄でエビクトされます。
     * 増え続ける場合は Material がどこかで保持されたままになっています。
     */
    int32_t materialCacheCount;

    /**
     * LNGraphicsContext_EndFrame を完了したフレームの累計数 (フレームでリセットされない)
     *
     * LNGraphicsContext_BeginFrame が失敗したフレームは数えません。
     * フレームが処理されたことの確認には、lastFrameTimeMs ではなくこの値の増分を使ってください。
     */
    uint32_t frameCount;
} LNGraphicsProfiler;

/**
 * グラフィックスプロファイリング情報を取得します。
 * LNGraphicsContext_EndFrame の後に呼び出すと前フレームの計測値が得られます。
 * BeginFrame と EndFrame の間に呼び出すと、drawCallCount はその時点までの途中経過になります。
 *
 * @param[in]  graphicsContext GraphicsContext のハンドル
 * @param[out] outProfiler    プロファイリング情報の出力先
 */
extern LUMINO_API LNResult LNDebug_GetGraphicsProfiler(
    LNHandle graphicsContext,
    LNGraphicsProfiler* outProfiler);

/**
 * デバッグ文字列を画面左上に描画します。
 * ASCII 文字のみ使用できます。最大 512 文字まで蓄積できます。
 * 実際の描画は LNGraphicsContext_EndFrame の内部で行われます。
 *
 * @param[in] graphicsContext GraphicsContext のハンドル
 * @param[in] str            描画する文字列 (UTF-8/ASCII)
 */
extern LUMINO_API LNResult LNDebug_Print(
    LNHandle graphicsContext,
    const char* str);

/**
 * 指定した公開構造体の sizeof (バイト数) を返します。(デバッグ用)
 *
 * C API と各言語バインディングの構造体レイアウトの一致を実行時に検証するために使用します。
 * ランタイムの初期化は不要です。
 * 構造体サイズはポインタ幅などでプラットフォームごとに異なります。(例: LNRenderPassDesc は wasm32 と x64 で異なる)
 * バインディング側は定数をハードコードせず、この関数で問い合わせた値と照合してください。
 *
 * @param[in]  structName 構造体名 (lumino.h の typedef 名。例: "LNRenderPassDesc")
 * @param[out] outSize    sizeof の結果 (バイト数)
 * @return 成功時は LN_OK、未知の構造体名の場合は LN_ERROR_INVALID_ARGUMENT
 */
extern LUMINO_API LNResult LNDebug_GetStructSize(
    const char* structName,
    uint32_t* outSize);

/**
 * デバイスロストをシミュレートします。(テスト用)
 *
 * 以後、LNGraphicsContext_BeginFrame などの GPU 依存の API は LN_ERROR_DEVICE_LOST を返します。
 * 内部の自動復旧が完了すると、LNGraphicsContext_BeginFrame は再び LN_OK を返します。
 *
 * @param[in] deep LN_TRUE の場合、WebGPU では実際にデバイスを破棄し、後続 API のエラー挙動まで再現します。
 *                 Vulkan では無視され、ロストフラグを立てるのみです。
 */
extern LUMINO_API LNResult LNDebug_SimulateDeviceLost(LNBool deep);

#ifdef __cplusplus
} // extern "C"
#endif // __cplusplus

#endif // LUMINO_API_H_
