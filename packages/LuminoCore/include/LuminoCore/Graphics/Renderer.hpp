#pragma once
#include "../Common.hpp"
#include "../Object.hpp"
#include "rhi/Rhi.hpp"
#include "Camera.hpp"
#include "Material.hpp"
#include "Mesh.hpp"
#include "Transform.hpp"
#include "DynamicUniformAllocator.hpp"
#include "Batch.hpp"
#include <chrono>

namespace ln {

class GraphicsContext;

/**
 * マルチパスレンダラーです。
 *
 * オブジェクトごとの動的 UBO 割り当て、パイプラインキャッシュ、RenderPass のエンコードを管理します。
 * サブクラス化せずに、G バッファやポストエフェクトなどのマルチパス描画を組み立てられます。
 * すべての状態は呼び出しごとに渡します。
 *
 * BindGroup の規約 (セットインデックスはシェーダリフレクションから決まる):
 * - $Material セット: マテリアルごとのデータ (Material から取得)
 * - View セット: カメラ行列 (beginRenderPass(camera) で設定)
 * - Frame セット: 時間などフレーム共通のデータ (beginFrame() で Renderer が設定)
 * - Object セット: オブジェクトごとのデータ (動的 UBO, Renderer が管理)
 *
 * 使用例:
 * @code
 *   renderer->beginFrame();
 *
 *   // 3Dパス: カメラを渡すと set=0 (ViewUBO) が自動設定される
 *   renderer->beginRenderPass(colorTarget, depthTarget, camera, clearColor);
 *   for (auto& obj : objects) {
 *       renderer->drawMesh(obj.mesh.get(), obj.transform);
 *   }
 *   renderer->endRenderPass();
 *
 *   // ポストエフェクトパス: カメラ不要
 *   renderer->beginRenderPass(screenTarget, nullptr, Color::black());
 *   renderer->drawScreenRect(postMaterial.get());
 *   renderer->endRenderPass();
 *
 *   renderer->endFrame();
 * @endcode
 */
class Renderer : public Object {
public:

    /** 作成時に指定されたカラーフォーマットを取得します。 */
    rhi::TextureFormat colorFormat() const { return m_colorFormat; }

    /** 作成時に指定されたデプスフォーマットを取得します。 */
    rhi::TextureFormat depthFormat() const { return m_depthFormat; }

    // フレームのライフサイクル

    /**
     * 新しいフレームを開始します。
     * フレームごとのアロケータをリセットし、コマンドバッファを取得します。
     * beginRenderPass() より前に呼び出してください。
     */
    void beginFrame();

    /**
     * 現在のフレームを終了し、記録したすべてのコマンドを GPU へ送信します。
     * 最後の endRenderPass() の後に呼び出してください。
     */
    void endFrame();

    /** 現在のインフライトフレームスロットを取得します。(beginFrame() の後に有効) */
    uint32_t currentFrameSlot() const { return m_currentFrameSlot; }

    /** マテリアル BindGroup キャッシュのエントリ数を取得します。(リークの検出用) */
    size_t materialCacheSize() const { return m_materialCache.size(); }

    // パスのライフサイクル

    /**
     * 指定したアタッチメントを対象とするレンダーパスを開始します。
     * カメラデータは内部の View UBO にアップロードされ、set=0 にバインドされます。
     * @param colorTarget  カラーアタッチメント (必須)
     * @param depthTarget  デプスアタッチメント (デプスを使わない場合は nullptr)
     * @param camera       set=0 の View UBO にアップロードするカメラ
     * @param clearColor   カラーアタッチメントのクリアカラー
     */
    void beginRenderPass(
        rhi::TextureView* colorTarget,
        rhi::TextureView* depthTarget,
        const Camera& camera,
        const Color& clearColor = Color{0, 0, 0, 1},
        SortMode sortMode = SortMode::Stable);

    /**
     * カメラ無しでレンダーパスを開始します。(ポストプロセスパスなど)
     * set=0 はバインドされません。必要なら setPassBindGroup(0, ...) を使用してください。
     */
    void beginRenderPass(
        rhi::TextureView* colorTarget,
        rhi::TextureView* depthTarget,
        const Color& clearColor = Color{0, 0, 0, 1});

    /**
     * RenderPassDesc を指定してレンダーパスを開始します。
     * カメラデータは内部の View UBO にアップロードされ、set=0 にバインドされます。
     * @param rpDesc          RHI のレンダーパス記述子
     * @param camera          set=0 の View UBO にアップロードするカメラ
     * @param shaderPassName  描画時にマテリアルから選択する ShaderPass 名 (空 = "Forward")
     *                        マテリアルがこの名前のパスを持たない場合、その描画はスキップされます。
     */
    void beginRenderPass(const rhi::RenderPassDesc& rpDesc, const Camera& camera,
                         const std::string& shaderPassName = {},
                         SortMode sortMode = SortMode::Stable);

    /**
     * RenderPassDesc を指定して、カメラ無しのレンダーパスを開始します。
     * set=0 はバインドされません。必要なら setPassBindGroup(0, ...) を使用してください。
     * @param rpDesc          RHI のレンダーパス記述子
     * @param shaderPassName  描画時にマテリアルから選択する ShaderPass 名 (空 = "Forward")
     */
    void beginRenderPass(const rhi::RenderPassDesc& rpDesc,
                         const std::string& shaderPassName = {});

    /** 現在のレンダーパスを終了します。 */
    void endRenderPass();

    /**
     * カラーターゲットをクリアせずに (LoadOp::Load) オーバーレイ用のレンダーパスを開始します。(HUD やデバッグ表示用)
     * カメラはバインドされないため、位置は NDC で指定してください。
     */
    void beginOverlayRenderPass(rhi::TextureView* colorTarget);

    /**
     * 現在のパスの set=0 に、単位行列のビューデータをバインドします。
     * カメラ無しのパスで、頂点を NDC で指定するシェーダを描くために使います。
     * beginRenderPass の後に呼び出してください。
     */
    void bindIdentityView();

    /**
     * 現在のパスの指定したディスクリプタセットに BindGroup をバインドします。
     * 変更は次の setPipeline 呼び出しの後に GPU へフラッシュされます。
     *
     * @param setIndex        ディスクリプタセットのインデックス (0-3)
     * @param bindGroup       バインドする BindGroup (nullptr でバインドを解除)
     * @param dynamicOffset   UBO バインディングの動的オフセット (無ければ 0)
     * @param dynamicOffsetCount 動的オフセットの数 (0 または 1)
     */
    void setPassBindGroup(uint32_t setIndex, rhi::BindGroup* bindGroup,
                          uint32_t dynamicOffset = 0, uint32_t dynamicOffsetCount = 0);

    // 統計

    /** 現在のフレームのドローコール数を取得します。(beginFrame() ごとにリセットされる) */
    uint32_t drawCallCount() const { return m_drawCallCount; }

    /**
     * 現在 (または直前) のレンダーパスのカメラが 2D モードかどうかを取得します。
     * BatchProcessor がスプライト頂点レイアウトの切り替えに使います。
     */
    bool isCurrentCamera2D() const { return m_currentCamera2D; }

    // Drawing (batched)

    /**
     * メッシュ描画コマンドを内部コマンドバッファに蓄積します。
     * 蓄積されたコマンドは endRenderPass() 時にソート、バッチ化され、描画されます。
     * @param mesh      メッシュ
     * @param transform ワールドトランスフォーム
     * @param zIndex    ソート優先度 (デフォルト 0)
     */
    void drawMesh(Mesh* mesh, const Transform& transform, int32_t zIndex = 0);

    /**
     * スプライト描画コマンドを内部コマンドバッファに蓄積します。
     * 蓄積されたコマンドは endRenderPass() 時にソート、バッチ化され、描画されます。
     */
    void drawSprite(Material* material, int32_t zIndex,
                    const Matrix4x4& transform, const Vector2& offset,
                    const Vector2& size, const Vector2& pivot,
                    const Vector2& uvOffset, const Vector2& uvSize,
                    const Color& color);

    /**
     * パーティクルのインスタンスの描画器 1 つを描く描画コマンドを蓄積します。
     * スプライトと同じくソートとバッチの対象です。
     * 粒は endRenderPass() 時に world から読み出して四角形に展開します。
     * world はレンダーパスの終わりまで生きている必要があります。
     * @param material      この描画器に使う Material (テクスチャ、ブレンド、照明はここで決まる)
     * @param zIndex        ソート優先度
     * @param world         粒を持つ ParticleWorld
     * @param instance      インスタンスのハンドル
     * @param rendererIndex 定義の描画器のインデックス (全エミッタの描画器を順に並べたもの)
     * @param transform     粒の空間からワールドへの変換
     */
    void drawParticles(Material* material, int32_t zIndex, ParticleWorld* world,
                       uint32_t instance, uint32_t rendererIndex, const Matrix4x4& transform);

    // Drawing (immediate)

    /**
     * メッシュを即座に描画します。(バッチ化なし)
     */
    Result<void> drawMeshImmediate(Mesh* mesh, const Transform& transform);

    /**
     * すべてのサブメッシュに指定したマテリアルを使用してメッシュを即座に描画します。
     */
    Result<void> drawMeshImmediate(Mesh* mesh, const Transform& transform, Material* material);

    /**
     * 指定したマテリアルとトランスフォームで単一のサブメッシュを描画します。(BatchProcessor 用)
     */
    Result<void> drawSingleSubMesh(Mesh* mesh, uint32_t submeshIndex,
                                   Material* material, const Transform& transform);

    /**
     * 指定したマテリアルで全画面の矩形を描画します。(ポストプロセス用)
     * 矩形は NDC [-1,1]x[-1,1] を覆い、UV は左上が (0,0)、右下が (1,1) です。
     */
    Result<void> drawScreenRect(Material* material);

    // Stencil Mask

    /**
     * ステンシルマスクをプッシュします。
     * mesh をステンシルバッファにのみ描画します。(カラー書き込みなし)
     * 以降の描画はマスク領域内のみに制限されます。
     * ネストできます。(内部でステンシル参照値をインクリメントする)
     * @param mesh       マスク形状のメッシュ (アルファマスクテクスチャ付き)
     * @param transform  メッシュのトランスフォーム
     * @param material   マスク描画に使うマテリアル
     */
    Result<void> pushStencilMask(Mesh* mesh, const Transform& transform, Material* material);

    /**
     * 直前の pushStencilMask に対応するマスクを解除します。
     * 内部でマスクメッシュを再描画してステンシル値をデクリメントします。
     */
    Result<void> popStencilMask();

    // シザー矩形

    /**
     * 以降の描画をシザー矩形の内側に制限します。
     * 座標は現在のレンダーパスのカラーターゲットのピクセル座標 (左上原点) です。
     * ターゲットの範囲外は切り詰めます。
     * 幅か高さが 0 以下なら何も描画されなくなります。
     * 設定は beginRenderPass でターゲット全体に戻ります。
     * パスの途中で戻すには (0, 0, INT32_MAX, INT32_MAX) を渡します。
     *
     * 呼び出し前に積んだ描画は、変更前のシザーで先に描画します。(pushStencilMask と同じ)
     * そのため zIndex によるソートは、シザーを変更した位置で区切られます。
     */
    Result<void> setScissorRect(int32_t x, int32_t y, int32_t width, int32_t height);

private:
    friend class GraphicsContext;

    static Result<Ref<Renderer>> create(GraphicsContext* ctx);

    Renderer() = default;
    ~Renderer() override;

    rhi::TextureFormat m_colorFormat = {};
    rhi::TextureFormat m_depthFormat = {};
    // 動的 UBO アロケータ用の参照 PipelineLayout (組み込み ShaderPass 由来)
    rhi::PipelineLayout* m_referencePipelineLayout = nullptr;
    int16_t m_viewSetIndex = -1;
    int16_t m_frameSetIndex = -1;
    int16_t m_objectSetIndex = -1;
    uint64_t m_objectUBOSize = 0;

    // フレームごとの View UBO アロケータ (カメラデータ)
    std::unique_ptr<DynamicUniformAllocator> m_viewAllocator;

    // フレームごとの Frame UBO アロケータ (時間など)
    std::unique_ptr<DynamicUniformAllocator> m_frameAllocator;

    // フレームごとの Object UBO アロケータ
    std::unique_ptr<DynamicUniformAllocator> m_objectAllocator;

    // 全画面クアッドのメッシュ (最初の drawScreenRect で生成)
    Ref<Mesh> m_screenRectMesh;

    // device と pipelineCache を提供するコンテキスト (非所有)
    GraphicsContext* m_ctx = nullptr;

    uint32_t m_frameCounter = 0;
    std::chrono::steady_clock::time_point m_startTime = {};
    std::chrono::steady_clock::time_point m_lastFrameTime = {};
    // beginFrame で確保した今フレームの Frame UBO
    DynamicUniformAllocation m_frameAlloc = {};
    uint32_t m_currentFrameSlot = 0;
    uint32_t m_framesInFlight = 2;
    uint32_t m_drawCallCount = 0;

    // フレームごとのコマンドエンコード状態 (beginFrame / endFrame の間で有効)
    rhi::CommandBuffer*     m_currentCmd  = nullptr;
    rhi::RenderPass* m_currentPass = nullptr;
    rhi::TextureView*       m_currentColorTarget = nullptr;

    // 現在のレンダーパスで選択するシェーダパス名 (既定は "Forward")
    // このパスを持たないマテリアルの描画はスキップされる
    std::string m_currentShaderPassName = "Forward";

    // パス単位の BindGroup (setPassBindGroup で設定し、setPipeline の後にフラッシュ)
    static constexpr uint32_t kMaxBindGroupSets = 4;
    rhi::BindGroup* m_passBindGroups[kMaxBindGroupSets] = {};
    uint32_t             m_passBindGroupDynamicOffsets[kMaxBindGroupSets] = {};
    uint32_t             m_passBindGroupDynamicOffsetCounts[kMaxBindGroupSets] = {};
    bool            m_passBindGroupDirty[kMaxBindGroupSets] = {};

    // ダーティなパス BindGroup を現在の RenderPass へフラッシュする (setPipeline の後に呼ぶ)
    void flushPassBindGroups();

    Result<void> drawSubmesh(Mesh* mesh, Material* mat, const Transform& transform, const SubMesh& sub);
    Result<Mesh*> getScreenRectMesh();

    // ステンシルマスクの内部ヘルパー

    /** メッシュをステンシルバッファにのみ描画します。(カラー出力なし) */
    Result<void> drawStencilMaskMesh(Mesh* mesh, const Transform& transform, Material* material,
                                     rhi::CompareFunction compare, uint32_t stencilRef, rhi::StencilOp passOp);

    struct StencilMaskEntry {
        Mesh* mesh;
        Transform transform;
        Material* material;
    };
    std::vector<StencilMaskEntry> m_stencilMaskStack;
    uint32_t m_stencilRef = 0;

    // バッチレンダリング (内部)

    DrawCommandBuffer m_commandBuffer;
    std::unique_ptr<BatchProcessor> m_batchProcessor;

    /** beginRenderPass(camera, ...) が Camera::is2D() から設定する */
    bool m_currentCamera2D = false;

    /** 現在のパスのビュー行列 (深度ソート用, カメラ無しパスでは単位行列) */
    Matrix4x4 m_currentViewMatrix = Matrix4x4::identity();

    /** 現在のパスの二次ソート方法 (既定は Stable) */
    SortMode m_currentSortMode = SortMode::Stable;

    /** 蓄積したコマンドをフラッシュし、コマンドバッファをクリアします。 */
    Result<void> flushBatch();

    // マテリアル単位の BindGroup キャッシュ (Renderer が所有)

    /** Material ごとのキャッシュ済み GPU リソースです。(インフライトフレームごとに持つ) */
    struct CachedMaterialBind {
        // Material::bindingVersion() の追随値 (ずれたらテクスチャとサンプラーを解決し直す)
        uint64_t bindingVersion = 0;
        // バインディングごとのテクスチャ追跡 (binding index -> 最後のテクスチャポインタ)
        std::unordered_map<uint32_t, rhi::Texture*> lastTextures;
        std::unordered_map<uint32_t, Ref<rhi::TextureView>> textureViews;
        // Sampler バインディングごとのサンプラー (binding index -> Sampler)
        // 実体は m_samplerPool で共有される
        std::unordered_map<uint32_t, Ref<rhi::Sampler>> samplers;
        std::vector<Ref<rhi::Buffer>>    paramBuffers;
        // nullptr のスロットは BindGroup の作り直しが必要
        std::vector<Ref<rhi::BindGroup>> bindGroups;
        // スロットごとの、UBO へ書き込み済みの Material::paramVersion()
        std::vector<uint64_t> writtenParamVersion;
    };

    /** キャッシュのキーです。(BindGroup は Material と ShaderPass の両方に依存する) */
    struct MaterialBindKey {
        Material*   mat;
        ShaderPass* pass;
        bool operator==(const MaterialBindKey& o) const {
            return mat == o.mat && pass == o.pass;
        }
    };
    struct MaterialBindKeyHash {
        size_t operator()(const MaterialBindKey& k) const {
            return std::hash<Material*>()(k.mat) ^
                   (std::hash<ShaderPass*>()(k.pass) << 1);
        }
    };
    std::unordered_map<MaterialBindKey, CachedMaterialBind, MaterialBindKeyHash> m_materialCache;

    /**
     * 破棄コールバックを登録済みの Material の集合 (二重登録を避けるため)
     *
     * ShaderPass は、それを参照する Material より先に破棄されないため追跡しない。
     */
    std::unordered_set<Material*> m_trackedMaterials;

    /**
     * Renderer の生存フラグ
     * Renderer が先に破棄されたとき、Material 側に残ったコールバックがダングリングポインタを触らないようにする。
     */
    std::shared_ptr<bool> m_alive = std::make_shared<bool>(true);

    /** (material, pass) と現在のフレームスロットに対応する BindGroup を取得します。(無ければ作成) */
    Result<rhi::BindGroup*> getOrCreateMaterialBindGroup(Material* mat, ShaderPass* pass);

    /** mat を参照する m_materialCache のエントリをすべて削除します。 */
    void evictMaterialCache(Material* mat);

    // サンプラープール (Renderer が所有)
    //
    // SamplerState をパックしたキーで引き当て、同じ設定ならマテリアル間で共有する
    std::unordered_map<uint32_t, Ref<rhi::Sampler>> m_samplerPool;

    /** SamplerState に対応する Sampler を取得します。(無ければ作成) */
    Result<rhi::Sampler*> getOrCreateSampler(const SamplerState& state);

};

} // namespace ln
