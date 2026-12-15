#pragma once
#include "../Common.hpp"
#include "../Object.hpp"
#include "rhi/Rhi.hpp"
#include "Vertex.hpp"
#include "ShaderPass.hpp"
#include <optional>

namespace ln {

/**
 * サンプラー設定 (テクスチャのフィルタリングとアドレッシング) です。
 *
 * mag/min フィルタと U/V/W アドレッシングは、それぞれ 1 つの値で全軸をまとめて指定します。
 * TODO: 細かい制御が必要になったら rhi::SamplerDesc へフィールドを追加する
 * @see LNTextureFilterMode, LNTextureAddressMode
 */
struct SamplerState {
    /** 拡大/縮小フィルタ (既定は Linear) */
    rhi::FilterMode filter = rhi::FilterMode::Linear;
    /**
     * UV が 0..1 の範囲外に出たときの回り込み方法 (既定は ClampToEdge)
     *
     * Repeat を既定にすると、ポストエフェクトで反対側の端から色が漏れるなどの気付きにくい不具合を生む。
     */
    rhi::AddressMode address = rhi::AddressMode::ClampToEdge;

    bool operator==(const SamplerState& o) const {
        return filter == o.filter && address == o.address;
    }
    bool operator!=(const SamplerState& o) const { return !(*this == o); }

    /** rhi レイヤの SamplerDesc へ変換します。 */
    rhi::SamplerDesc toSamplerDesc() const {
        rhi::SamplerDesc desc;
        desc.magFilter = filter;
        desc.minFilter = filter;
        desc.addressU = address;
        desc.addressV = address;
        desc.addressW = address;
        return desc;
    }
};

/** @see LNBlendMode */
enum class BlendMode {
    Normal = 0,
    Alpha = 1,
    Add = 2,
    Subtract = 3,
    Multiply = 4,
    PremultipliedAlpha = 5,
    Min = 6,
    Max = 7,
};

/** BasicLit 系シェーダの平行光源です。 */
struct DirectionalLight {
    Vector3 direction = Vector3{0.0f, -1.0f, 0.5f};  // ライトへ向かう向き
    Color color       = Color::white();
    Color ambient     = Color{0.15f, 0.15f, 0.15f, 1.0f};
};

/** GPU アライメント済みのビューパラメータです。(シェーダの ViewParams 構造体と一致させる) */
struct ViewParamsUBO {
    float viewProj[16];
    float cameraPos[4];
    float view[16];         // ビュー行列 (ワールド -> ビュー)
    float proj[16];         // 射影行列 (ビュー -> クリップ)
    float invViewProj[16]; // viewProj の逆行列 (クリップ -> ワールド)
    float invProj[16];     // proj の逆行列 (クリップ -> ビュー)
    float screenSize[4];   // (width, height, 1/width, 1/height)
};

/** GPU アライメント済みのフレームパラメータです。(シェーダの FrameParams 構造体と一致させる) */
struct FrameParamsUBO {
    float time;          // Renderer 作成からの経過秒数
    float deltaTime;     // 前フレームからの経過秒数
    uint32_t frameIndex;
    float _pad0;
};

/** GPU アライメント済みのオブジェクトパラメータです。(シェーダの ObjectParams 構造体と一致させる) */
struct ObjectParamsUBO {
    float world[16];
    float worldIT[16]; // world の逆転置 (法線の変換用)
};

/**
 * シェーダ、パラメータ、レンダーステート、テクスチャをまとめたマテリアルです。
 *
 * パラメータの格納はシェーダリフレクションに基づきます。
 * - $Global CB のメンバはバイトバッファ (m_paramBuffer) に格納されます。
 * - Texture/Sampler スロットは m_baseTexture に格納されます。
 */
class Material : public Object {
public:
    ~Material() override = default;

    /** マテリアルの $Global 定数バッファ内の名前付き float4 パラメータを設定します。 */
    void setFloat4(const std::string& name, const float* values);

    /** マテリアルの $Global 定数バッファ内の名前付き float パラメータを設定します。 */
    void setFloat(const std::string& name, float value);

    /**
     * マテリアルの $Global 定数バッファ内の名前付き float4x4 パラメータを設定します。
     *
     * values は Matrix4x4::m と同じ列優先の 16 要素です。(values[12..14] が平行移動)
     * 並べ替えずに 64 バイトそのまま書き込むので、ln_ViewProjection などと同じ解釈になります。
     * シェーダで uniform float4x4 M と宣言した場合:
     * - mul(M, v) は数学の A * v です。
     * - M[i] は i 行目 (values[i], values[4 + i], values[8 + i], values[12 + i]) です。
     * - M[i][j] は values[j * 4 + i] です。
     * 名前が無い、またはバッファの範囲に収まらない場合は何もしません。
     */
    void setMatrix(const std::string& name, const float* values);

    /** "u_params" という名前の CB の "color" フィールドを設定します。 */
    void setColor(const Color& color);

    /** BasicLit 系シェーダ向けに色とスペキュラを設定します。 */
    void setSpecular(const Color& color, float shininess);

    /** BasicLit 系シェーダ向けに平行光源を設定します。 TODO: 廃止予定（setFloat4 等で直接設定する） */
    void setLight(const DirectionalLight& light);

    void setTexture(rhi::Texture* texture);

    /** シェーダのバインディング名 (例: "u_sceneColor") でテクスチャを設定します。 */
    void setNamedTexture(const std::string& name, rhi::Texture* texture);

    // サンプラー設定

    /**
     * このマテリアルの全テクスチャに適用される既定のサンプラー設定を設定します。
     * setNamedSamplerState による上書きがあるスロットはそちらが優先されます。
     */
    void setSamplerState(const SamplerState& state);

    /**
     * 名前付きテクスチャ 1 スロットだけのサンプラー設定を設定します。
     * マテリアル単位の設定 (setSamplerState) を上書きします。
     *
     * @param name  シェーダ内の Texture2D のバインディング名 (例: "u_sceneColor")
     *              SamplerState ではなくテクスチャ側の名前を指定します。
     */
    void setNamedSamplerState(const std::string& name, const SamplerState& state);

    // レンダーステート
    void setBlendMode(BlendMode mode);
    void setCullMode(rhi::CullMode mode);
    void setDepthTestEnabled(bool enabled);

    /**
     * 深度書き込みの有効/無効を設定します。
     * 設定しない場合は、ブレンドモードが Normal のときだけ深度を書き込みます。(depthWriteEnabled() を参照)
     */
    void setDepthWriteEnabled(bool enabled);

    /**
     * 深度テストの比較関数を設定します。(既定は Less)
     * 深度テストが無効のときは無視されます。
     */
    void setDepthCompareFunction(rhi::CompareFunction func);

    // ShaderPass のアクセサ
    /** 既定の ShaderPass を取得します。(最初に登録されたパスで、通常は "Forward") */
    ShaderPass* shaderPass() const { return m_defaultShaderPass.get(); }

    /** 名前 (例: "Forward", "GBuffer") で ShaderPass を検索します。(無ければ nullptr) */
    ShaderPass* findPass(const std::string& name) const {
        for (const auto& pass : m_shaderPasses) {
            if (pass->passName() == name) return pass.get();
        }
        return nullptr;
    }

    /** 指定した名前の ShaderPass を持つかどうかを判定します。 */
    bool hasPass(const std::string& name) const { return findPass(name) != nullptr; }

    /** 全パスを取得します。(登録順) */
    const std::vector<Ref<ShaderPass>>& shaderPasses() const { return m_shaderPasses; }

    // シェーダとレンダーステートのアクセサ (PipelineCache のキー構築用)
    rhi::ShaderModule* vertexShader() const { return m_defaultShaderPass->vertexShader(); }
    rhi::ShaderModule* fragmentShader() const { return m_defaultShaderPass->fragmentShader(); }
    const std::string& vertexEntry() const { return m_defaultShaderPass->vertexEntry(); }
    const std::string& fragmentEntry() const { return m_defaultShaderPass->fragmentEntry(); }
    rhi::CullMode cullMode() const { return m_cullMode; }
    BlendMode blendMode() const { return m_blendMode; }
    bool depthTestEnabled() const { return m_depthTestEnabled; }
    rhi::CompareFunction depthCompareFunction() const { return m_depthCompareFunction; }
    /**
     * 深度書き込みの有効/無効を取得します。
     * setDepthWriteEnabled() で設定した値があればそれを返します。
     * 設定していなければ、ブレンドモードが Normal のときだけ true を返します。
     * 半透明の矩形が深度を書くと、後続のスプライトが矩形の輪郭で見切れるためです。
     */
    bool depthWriteEnabled() const { return m_depthWriteEnabled.value_or(m_blendMode == BlendMode::Normal); }

    /** $Material 定数バッファの内容のバージョンを取得します。(setFloat/setColor などで進む) */
    uint64_t paramVersion() const { return m_paramVersion; }

    /**
     * BindGroup の構成 (テクスチャ/サンプラー) のバージョンを取得します。(setTexture/setSamplerState などで進む)
     * paramVersion() と分けることで、パラメータの更新だけでは BindGroup を再生成しません。
     * 初期値は 1 です。(Renderer 側の 0 は未解決を表す)
     */
    uint64_t bindingVersion() const { return m_bindingVersion; }

    // Renderer 側で BindGroup を構築するためのアクセサ
    rhi::Texture* baseTexture() const { return m_baseTexture.get(); }
    uint64_t materialParamBufferSize() const { return m_defaultShaderPass->materialParamBufferSize(); }
    const Color& baseColor() const { return m_baseColor; }

    /** 名前付きテクスチャのマップを取得します。 */
    const std::unordered_map<std::string, Ref<rhi::Texture>>& namedTextures() const { return m_namedTextures; }

    /** マテリアル単位の既定サンプラー設定を取得します。 */
    const SamplerState& samplerState() const { return m_samplerState; }

    /** 名前付きサンプラー設定の上書きマップを取得します。(キーはテクスチャのバインディング名) */
    const std::unordered_map<std::string, SamplerState>& namedSamplerStates() const { return m_namedSamplerStates; }

    /**
     * 指定したテクスチャバインディング名に適用されるサンプラー設定を取得します。
     * 名前付きの上書きが無ければマテリアル単位の設定を返します。
     * @param textureName テクスチャのバインディング名 (空文字列ならマテリアル単位の設定)
     */
    const SamplerState& resolveSamplerState(const std::string& textureName) const {
        if (!textureName.empty()) {
            auto it = m_namedSamplerStates.find(textureName);
            if (it != m_namedSamplerStates.end()) return it->second;
        }
        return m_samplerState;
    }

    /** マテリアルの UBO データを、指定したマップ済みポインタへ書き込みます。 */
    void writeMaterialUBO(void* dst) const;

    // 破棄通知

    /** Material が破棄される直前に呼び出されるコールバックです。 */
    using DestroyCallback = std::function<void(Material*)>;

    /** この Material の破棄を通知するコールバックを登録します。(解除はできない) */
    void addDestroyCallback(DestroyCallback callback);

protected:
    void finalize() override;

private:
    Material();
    friend class MaterialFactory;

    std::vector<DestroyCallback> m_destroyCallbacks;

    // 登録順に並べた ShaderPass 群
    // パス数は通常 1-3 なので、findPass() はハッシュマップではなく線形走査にしている
    // パスが 10 個を超えるシェーダが出てきたらこの前提を見直す
    // 同一マテリアル内の全パスは $Material の layout を共有する前提
    std::vector<Ref<ShaderPass>> m_shaderPasses;

    // 既定のパス (最初に登録されたもの)
    // ホットパスのアクセサで検索しなくて済むよう、別に保持する
    Ref<ShaderPass> m_defaultShaderPass;

    uint64_t m_paramVersion;
    uint64_t m_bindingVersion;

    // マテリアルパラメータバッファ ($Global CB のレイアウトに一致)
    std::vector<uint8_t> m_paramBuffer;

    // ベースカラーのキャッシュ
    Color m_baseColor;

    // テクスチャ
    Ref<rhi::Texture> m_baseTexture;

    // 名前付きテクスチャスロット (キーはシェーダのバインディング名)
    std::unordered_map<std::string, Ref<rhi::Texture>> m_namedTextures;

    // サンプラー設定 (マテリアル単位の既定と、テクスチャごとの上書き)
    SamplerState m_samplerState;
    std::unordered_map<std::string, SamplerState> m_namedSamplerStates;

    // レンダーステート
    rhi::CullMode m_cullMode;
    BlendMode m_blendMode;
    bool m_depthTestEnabled;
    rhi::CompareFunction m_depthCompareFunction;
    std::optional<bool> m_depthWriteEnabled; // 未指定ならブレンドモードから決める

    void markParamDirty() { ++m_paramVersion; }
    void markBindingDirty() { ++m_bindingVersion; }

    /** $Global CB 内の名前付きメンバのオフセットを検索します。(見つからなければ -1) */
    int findMemberOffset(const std::string& name) const;
};

class GraphicsContext;
class GraphicsModule;
class Shader;
enum class BuiltinShader;

/** プリコンパイル済みシェーダから組み込みマテリアルを作成するファクトリです。 */
class MaterialFactory {
public:
    /** Unlit マテリアルを作成します (テクスチャ * 色、ライティングなし)。 */
    static Result<Ref<Material>> createUnlit(GraphicsModule* module);

    /** GraphicsContext から Unlit マテリアルを作成します。 */
    static Result<Ref<Material>> createUnlit(GraphicsContext* ctx);

    /** BasicLit マテリアルを作成します (Blinn-Phong、平行光源 1 つ)。 */
    static Result<Ref<Material>> createBasicLit(GraphicsModule* module);

    /** GraphicsContext から BasicLit マテリアルを作成します。 */
    static Result<Ref<Material>> createBasicLit(GraphicsContext* ctx);

    /** StencilMask マテリアルを作成します (アルファテスト付きステンシル書き込み、カラー出力なし)。 */
    static Result<Ref<Material>> createStencilMask(GraphicsModule* module);

    /** GraphicsContext から StencilMask マテリアルを作成します。 */
    static Result<Ref<Material>> createStencilMask(GraphicsContext* ctx);

    /**
     * 生成済みの Shader からマテリアルを作成します。
     *
     * GPU シェーダモジュールとパイプラインレイアウトは Shader のものを共有します。
     * 同一 Shader から Material を何個作っても GPU リソースは増えません。
     * @see Shader::createFromCompiledShader
     */
    static Result<Ref<Material>> createFromShader(GraphicsModule* module, Shader* shader);

    /** 生成済みの Shader からマテリアルを作成します。 */
    static Result<Ref<Material>> createFromShader(GraphicsContext* ctx, Shader* shader);

    /**
     * コンパイル済みシェーダバイナリ (.lcsh) からマテリアルを作成します。
     *
     * 呼び出しごとに GPU シェーダモジュールとパイプラインレイアウトを新規作成します。
     * 同一シェーダから複数の Material を作る場合は Shader::createFromCompiledShader と createFromShader を使用してください。
     */
    static Result<Ref<Material>> createFromCompiledShader(
        GraphicsModule* module, const void* data, size_t size);

    /** GraphicsContext 経由でコンパイル済みシェーダバイナリ (.lcsh) からマテリアルを作成します。 */
    static Result<Ref<Material>> createFromCompiledShader(
        GraphicsContext* ctx, const void* data, size_t size);

    /**
     * .slang ソースファイルを実行時コンパイルしてマテリアルを作成します。
     * LUMINO_USE_SLANG が有効なデスクトップビルドでのみ動作します。
     * @param ctx            GraphicsContext
     * @param shaderFilePath コンパイルする .slang ファイルのパス
     * @param searchPath     lumino.slang を含むディレクトリのパス (空文字列で無効)
     */
    static Result<Ref<Material>> createFromShaderSourceFile(
        GraphicsContext* ctx,
        std::string_view shaderFilePath,
        std::string_view searchPath);

private:
    static Result<Ref<Material>> createMaterialFromBuiltin(
        GraphicsModule* module, BuiltinShader shader);

    // 共通ヘルパー (friend 権限で Material の内部にアクセスする)
    static void registerPass(Material* mat, Ref<ShaderPass> pass);
    static void initParamBufferFromDefaultPass(Material* mat);
};

} // namespace ln
