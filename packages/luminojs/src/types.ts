/** Lumino C-API の結果コードです。(失敗時は例外として投げられる) */
export enum Result {
    /** 成功 */
    OK = 0,
    /** 不明なエラー */
    ERROR_UNKNOWN = -1,
    /** ランタイム未初期化 */
    RUNTIME_UNINITIALIZED = -2,
    /** 無効な引数 */
    ERROR_INVALID_ARGUMENT = -3,
    /** 無効なハンドル */
    ERROR_INVALID_HANDLE = -4,
    /** 現在のビルド/プラットフォームでは未対応の機能 */
    ERROR_NOT_SUPPORTED = -5,
    /**
     * GPU デバイスロスト
     * 復旧は Lumino 内部で自動的に行われます。このフレームの描画をスキップして次のフレームで再試行してください。
     */
    ERROR_DEVICE_LOST = -6,
}

/**
 * ログ出力レベルです。(値が大きいほど重大)
 */
export enum LogLevel {
    /** 関数の入口や分岐のトレース */
    TRACE = 0,
    /** Lumino 開発者向けのデバッグ情報 */
    DEBUG = 1,
    /** Info に加えたクライアント向けの詳細情報 */
    VERBOSE = 2,
    /** 通常運用で有用な情報 (デフォルト) */
    INFO = 3,
    /** 問題になる可能性がある状況 */
    WARNING = 4,
    /** 処理を続行できない障害 */
    ERROR = 5,
    /** プログラム実行が不可能な状況 */
    FATAL = 6,
    /** すべてのログを破棄します。 */
    DISABLE = 7,
}

/** グラフィックスバックエンドです。 */
export enum GraphicsBackend {
    DEFAULT = 0,
    VULKAN = 1,
    WEBGPU = 2,
    /**
     * WebGL 2.0 (OpenGL ES 3.0) (Web でのみ使用できる)
     * `Runtime.initialize({ backend, canvasSelector })` で描画先 canvas も指定してください。
     */
    WEBGL2 = 3,
}

/**
 * レンダーパスのアタッチメントのロード操作です。(ゼロ初期化時は `Clear`)
 */
export enum LoadOp {
    /** 内容をクリアします。 */
    Clear = 0,
    /** 既存の内容を保持します。 */
    Load = 1,
    /**
     * 内容不定
     * ポストプロセスや G-Buffer のように出力先の全ピクセルを書き換える場合に指定できます。
     */
    DontCare = 2,
}

/**
 * 同一 zIndex 内での描画順です。(二次ソート, C の `LNSortMode` に対応)
 *
 * zIndex は常に主キーで、このモードはその中での並びだけを決めます。
 * 距離はビュー平面からの距離 (ビュー空間 Z) です。Perspective / Orthographic の両方で機能します。
 * @note 深度ソートはカメラを指定した RenderPass でのみ有効です。
 */
export enum SortMode {
    /** 投入順 (描画順 = 呼び出し順) です。(既定値) */
    Stable = 0,
    /** 手前から奥 (ビュー平面からの距離が小さい順) です。(不透明の overdraw 削減向け) */
    FrontToBack = 1,
    /** 奥から手前 (ビュー平面からの距離が大きい順) です。(半透明のアルファ合成向け) */
    BackToFront = 2,
}

/** 合成方法です。(C の LNBlendMode に対応) */
export enum BlendMode {
    /** 通常 */
    Normal   = 0,
    /** アルファブレンド (RGB をアルファブレンドし、A を加算合成) */
    Alpha    = 1,
    /** 加算合成 */
    Add      = 2,
    /** 減算合成 */
    Subtract = 3,
    /** 乗算合成 */
    Multiply = 4,
    /**
     * 乗算済みアルファのアルファブレンド (色も A も One, OneMinusSrcAlpha)
     * シェーダが RGB に A を掛けた色を出力する場合に使います。
     */
    PremultipliedAlpha = 5,
    /** 比較 (暗) 合成 (RGBA の各成分で小さい方を残す。アルファは考慮しない) */
    Min = 6,
    /** 比較 (明) 合成 (RGBA の各成分で大きい方を残す。アルファは考慮しない) */
    Max = 7,
}

/** プリミティブの組み立て方です。(C の LNPrimitiveTopology に対応、線の太さは 1px 固定) */
export enum PrimitiveTopology {
    /** 頂点 3 つごとに 1 つの三角形 (既定) */
    TriangleList  = 0,
    /** 連続する三角形の帯 */
    TriangleStrip = 1,
    /** 頂点 2 つごとに 1 本の線 */
    LineList      = 2,
    /** 連続する折れ線 */
    LineStrip     = 3,
    /** 頂点ごとに 1 つの点 */
    PointList     = 4,
}

/** 深度テストなどで使う比較関数です。(C の LNCompareFunction に対応) */
export enum CompareFunction {
    /** 常に不合格 */
    Never        = 0,
    /** 新しい値 < 既存の値 で合格 (深度テストの既定) */
    Less         = 1,
    /** 新しい値 <= 既存の値 で合格 */
    LessEqual    = 2,
    /** 新しい値 > 既存の値 で合格 */
    Greater      = 3,
    /** 新しい値 >= 既存の値 で合格 */
    GreaterEqual = 4,
    /** 新しい値 == 既存の値 で合格 */
    Equal        = 5,
    /** 新しい値 != 既存の値 で合格 */
    NotEqual     = 6,
    /** 常に合格 */
    Always       = 7,
}

/** ポリゴンのカリングモードです。(C の LNCullMode に対応) */
export enum CullMode {
    /** カリングなし (両面描画) */
    None  = 0,
    /** 前面をカリング */
    Front = 1,
    /** 背面をカリング (デフォルト) */
    Back  = 2,
}

/** テクスチャのフィルタリング方法です。(C の `LNTextureFilterMode` に対応) */
export enum TextureFilterMode {
    /** 最近傍 (ドット絵の拡大表示向け) */
    Nearest = 0,
    /** 線形補間 (デフォルト) */
    Linear  = 1,
}

/**
 * テクスチャ座標が 0.0 - 1.0 の範囲外になったときの回り込み方法です。(C の `LNTextureAddressMode` に対応)
 */
export enum TextureAddressMode {
    /** 繰り返し (タイリングする模様やノイズテクスチャ向け) */
    Repeat         = 0,
    /** 反転繰り返し */
    MirroredRepeat = 1,
    /** 端のピクセルを引き伸ばす (デフォルト) */
    ClampToEdge    = 2,
}

/** ビルトインシェーダの種類です。(C の `LNBuiltinShader` に対応) */
export enum BuiltinShader {
    /** Unlit: テクスチャ * カラー、ライティングなし */
    Unlit       = 0,
    /** BasicLit: Blinn-Phong、1 方向ライト */
    BasicLit    = 1,
    /** StencilMask: ステンシルバッファへの書き込み専用 */
    StencilMask = 2,
}

/** テクスチャフォーマットです。(C の LNTextureFormat に対応、各値の制約は同ヘッダを参照) */
export enum TextureFormat {
    Undefined       = 0,
    /** @deprecated WebGL2 でエミュレートできません。`RGBA8_UNORM` を使ってください。 */
    BGRA8_UNORM     = 1,
    /** @deprecated WebGL2 でエミュレートできません。`RGBA8_UNORM_SRGB` を使ってください。 */
    BGRA8_UNORM_SRGB = 2,
    RGBA8_UNORM     = 3,
    RGBA8_UNORM_SRGB = 4,
    R8_UNORM        = 7,
    RG8_UNORM       = 8,
    RGBA16_FLOAT    = 9,
    /** @note OpenGL ES 3.0 では拡張依存です。HDR には `RGBA16_FLOAT` を使ってください。 */
    RGBA32_FLOAT    = 10,
}

/** 不透明なオブジェクトハンドル (uint32) です。 */
export type Handle = number;

/** NULL ハンドルを表す番兵値です。 */
export const LN_NULL_HANDLE: Handle = 0;

/** 同時に使用できるカラーアタッチメントの最大数です。(C の LN_MAX_COLOR_ATTACHMENTS に対応) */
export const LN_MAX_COLOR_ATTACHMENTS = 4;

/**
 * カラーアタッチメントの設定です。
 * @note `renderTarget` が未設定の場合、バックバッファが使用されます。
 */
export interface ColorAttachmentDesc {
    /** レンダーターゲットのハンドル (`LN_NULL_HANDLE` = バックバッファ) */
    renderTarget?: Handle;
    /** RGBA クリアカラー (`loadOp` が `Clear` のときに使用, デフォルト `[0, 0, 0, 1]`) */
    clearColor?: [number, number, number, number];
    /** ロード操作 (デフォルト `LoadOp.Clear`) */
    loadOp?: LoadOp;
}

/**
 * デプスステンシルアタッチメントの設定です。
 * @note `depthBuffer` が未設定の場合、バックバッファのデプスバッファが使用されます。
 */
export interface DepthStencilAttachmentDesc {
    /** デプスバッファ (未設定 = バックバッファのデプス) */
    depthBuffer?: Handle;
    /** クリアデプス値 (デフォルト: 1.0) */
    clearDepth?: number;
    /** クリアステンシル値 (デフォルト: 0) */
    clearStencil?: number;
    /** デプスのロード操作 (デフォルト: `LoadOp.Clear`) */
    depthLoadOp?: LoadOp;
    /** ステンシルのロード操作 (デフォルト: `LoadOp.Clear`) */
    stencilLoadOp?: LoadOp;
}

/**
 * レンダーパスの設定です。(C の `LNRenderPassDesc` に対応)
 */
export interface RenderPassDesc {
    /** カラーアタッチメント配列 (未設定または空配列の場合、バックバッファが使用される) */
    colorAttachments?: ColorAttachmentDesc[];
    /** デプスステンシルアタッチメント */
    depthStencil?: DepthStencilAttachmentDesc;
    /**
     * マテリアルから選択する ShaderPass の名前 (例: "Forward", "GBuffer", "Shadow")
     *
     * 未設定または空文字列の場合は "Forward" が使用されます。
     * マテリアルがこの名前の ShaderPass を持たない場合、そのメッシュの描画はスキップされます。
     */
    shaderPassName?: string;
    /**
     * 同一 zIndex 内のスプライト/メッシュの描画順 (デフォルト: `SortMode.Stable`)
     *
     * `FrontToBack` / `BackToFront` はカメラ指定時のみ有効です。
     */
    sortMode?: SortMode;
}

/**
 * `Runtime.decodeImage` のデコード結果です。(CPU でデコードした RGBA8 画像)
 */
export interface DecodedImage {
    /** 画像の幅 (ピクセル) */
    width: number;
    /** 画像の高さ (ピクセル) */
    height: number;
    /**
     * RGBA8 ピクセル列 (長さ = width * height * 4)
     * WASM ヒープからコピー済みの JS 所有バッファです。
     */
    pixels: Uint8Array;
}

/** `Runtime.initialize` のオプションです。 */
export interface RuntimeOptions {
    /** `LuminoC.wasm` のパス または URL (Emscripten の `locateFile` に渡される) */
    wasmPath?: string;
    /** C ランタイムの stdout 出力行を受け取るコールバック */
    print?: (text: string) => void;
    /** C ランタイムの stderr 出力行を受け取るコールバック */
    printErr?: (text: string) => void;
    /** グラフィックスのバリデーションレイヤを有効にするかどうか */
    enableValidation?: boolean;
    /** 使用するグラフィックスバックエンド (省略時は `GraphicsBackend.WEBGPU`) */
    backend?: GraphicsBackend;
    /**
     * 描画先 canvas の CSS セレクタ (例: `"#my_canvas"`)
     *
     * `GraphicsBackend.WEBGL2` でのみ使用します。
     * 省略時は Emscripten の既定 canvas (`"#canvas"`) を使います。
     * WebGL のコンテキストはあとから別の canvas へ移せないため、初期化時に指定します。
     */
    canvasSelector?: string;
    /**
     * ログ出力レベル (省略時は `LogLevel.Info`)
     * ランタイム初期化中のログも対象になります。
     */
    logLevel?: LogLevel;
}

//------------------------------------------------------------------------------
// C 構造体のレイアウト定数 (wasm32, 4 バイトアライン)
//------------------------------------------------------------------------------

/** wasm メモリ上の `LNColorAttachmentDesc` のバイトサイズ。 */
export const SIZEOF_COLOR_ATTACHMENT_DESC = 24;
// レイアウト: renderTarget(u32,0) clearColor(f32x4,4) loadOp(u32,20)

/** wasm メモリ上の `LNDepthStencilAttachmentDesc` のバイトサイズ。 */
export const SIZEOF_DEPTH_STENCIL_ATTACHMENT_DESC = 20;
// レイアウト: depthBuffer(u32,0) clearDepth(f32,4) clearStencil(u32,8)
//         depthLoadOp(u32,12) stencilLoadOp(u32,16)

/** wasm メモリ上の `LNRenderPassDesc` のバイトサイズ。 */
export const SIZEOF_RENDER_PASS_DESC = 128;
// レイアウトは serialize.ts の writeRenderPassDesc を参照。

/** wasm メモリ上の `LNInstanceInitializeSettings` のバイトサイズ。 */
export const SIZEOF_INSTANCE_INIT_SETTINGS = 12;
// レイアウト: preferredBackend(u32,0) enableValidation(u32,4) canvasSelector(ptr,8)

/** wasm メモリ上の `LNVertex` のバイトサイズ。 */
export const SIZEOF_VERTEX = 64;
// レイアウト: posX,posY,posZ(f32x3,0) normX,normY,normZ(f32x3,12)
//         u,v(f32x2,24) colorR,G,B,A(f32x4,32) tanX,Y,Z,W(f32x4,48)

/** wasm メモリ上の `LNSubMesh` のバイトサイズ。 */
export const SIZEOF_SUBMESH = 12;
// レイアウト: indexOffset(u32,0) indexCount(u32,4) materialIndex(u32,8)

/** wasm メモリ上の `LNTransform` のバイトサイズ。 */
export const SIZEOF_TRANSFORM = 40;
// レイアウト: posX,posY,posZ(f32x3,0) rotX,rotY,rotZ,rotW(f32x4,12)
//         scaleX,scaleY,scaleZ(f32x3,28)

/** wasm メモリ上の `LNMatrix` のバイトサイズ (列優先 4x4, float[16])。 */
export const SIZEOF_MATRIX = 64;

/** wasm メモリ上の `LNGraphicsProfiler` のバイトサイズ。 */
export const SIZEOF_GRAPHICS_PROFILER = 24;
// レイアウト: drawCallCount(i32,0) fps(f32,4) lastFrameTimeMs(f32,8)
//         shaderPassCount(i32,12) materialCacheCount(i32,16) frameCount(u32,20)

/** wasm メモリ上の `LNParticleWorldSettings` のバイトサイズ。 */
export const SIZEOF_PARTICLE_WORLD_SETTINGS = 12;
// レイアウト: maxParticles(u32,0) maxInstances(u32,4) stepHz(f32,8)

/** wasm メモリ上の `LNParticleInstanceState` のバイトサイズ。 */
export const SIZEOF_PARTICLE_INSTANCE_STATE = 12;
// レイアウト: instance(u32,0) particleCount(u32,4) flags(u32,8)

/** wasm メモリ上の `LNParticleWorldSharedState` のバイトサイズ。 */
export const SIZEOF_PARTICLE_WORLD_SHARED_STATE = 12;
// レイアウト: instanceCount(u32,0) particleCount(u32,4) instances(ptr,8)

/**
 * 標準頂点データです。(C の `LNVertex` に対応、64 bytes)
 */
export interface Vertex {
    position: [number, number, number];
    normal: [number, number, number];
    uv: [number, number];
    color: [number, number, number, number];
    tangent: [number, number, number, number];
}

/**
 * サブメッシュです。(インデックスバッファの部分範囲とマテリアルインデックス, C の `LNSubMesh` に対応, 12 bytes)
 */
export interface SubMesh {
    indexOffset: number;
    indexCount: number;
    materialIndex: number;
}

/**
 * グラフィックスのプロファイリング情報です。(C の `LNGraphicsProfiler` に対応、24 bytes)
 * `GraphicsContext.getProfiler()` で取得します。
 */
export interface GraphicsProfiler {
    /**
     * ドローコール数
     *
     * `beginFrame()` でリセットされ、描画のたびに加算されます。
     * スプライトのバッチングが効いていれば、スプライト枚数を増やしてもほとんど増えません。
     */
    drawCallCount: number;
    /** 実際のフレームレート (FPS, 直前フレームの所要時間から算出した瞬間値) */
    fps: number;
    /** 直前フレームの所要時間 (ミリ秒) */
    lastFrameTimeMs: number;
    /**
     * 生存しているシェーダパスの数 (プロセス全体, フレームでリセットされない)
     *
     * 1 パスは GPU シェーダモジュール 2 個とパイプラインレイアウト 1 個を所有します。
     * `Material.createFromShader` で同じ `Shader` から Material を増やしてもこの値は増えません。
     * `Material.createFromCompiledShader` は Material ごとに増えます。
     * ビルトインシェーダの分も含まれるため、Material を増やしたときの増分で確認してください。
     */
    shaderPassCount: number;
    /**
     * マテリアル BindGroup キャッシュのエントリ数 (フレームでリセットされない)
     *
     * Material の破棄でエビクトされます。
     * 増え続ける場合は Material がどこかで保持されたままになっています。
     */
    materialCacheCount: number;
    /**
     * `endFrame()` を完了したフレームの累計数 (フレームでリセットされない)
     *
     * `beginFrame()` が `null` を返したフレームは数えません。
     * フレームが処理されたことの確認には、この値の増分を使ってください。
     * `lastFrameTimeMs` は `performance.now()` の分解能に丸められるため、軽いフレームでは 0 になることがあります。
     */
    frameCount: number;
}

/**
 * TRS トランスフォームです。(C の `LNTransform` に対応、40 bytes)
 */
export interface Transform {
    position: [number, number, number];
    rotation: [number, number, number, number]; // クォータニオン (x, y, z, w)
    scale: [number, number, number];
}
