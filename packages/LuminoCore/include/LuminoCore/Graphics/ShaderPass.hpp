#pragma once
#include "../Common.hpp"
#include "rhi/Rhi.hpp"

namespace ln {
namespace shader { class UnifiedShader2; }

/** マテリアル定数バッファ内のメンバ情報です。(シェーダリフレクションから取得) */
struct MaterialMemberInfo {
    std::string name;       // 例: "u_time"
    int16_t offset;         // CB 内のバイトオフセット
    int16_t size;           // バイトサイズ
};

/**
 * シェーダモジュールと PipelineLayout をまとめて保持します。
 *
 * セットインデックスはシェーダのリフレクション情報から決まります。
 * - $Material (bare uniform) → Set N (通常 0)
 * - viewData  (ParameterBlock) → Set ?N
 * - frameData (ParameterBlock) → Set ?N
 * - objectData(ParameterBlock) → Set ?N
 */
class ShaderPass : public RefObject {
public:
    inline static const char* kViewDataParameterBlockName = "viewData";

    ~ShaderPass() override;

    /**
     * .lcsh バイナリから指定インデックスのパスのシェーダモジュールと PipelineLayout を構築します。
     * view/frame/object の BindGroupLayoutDesc は共有のものを受け取り、リフレクションに基づくセットインデックスに配置します。
     *
     * @param passIndex UnifiedShader2 内の GlobalShaderPass インデックス (デフォルト 0)
     */
    static Result<Ref<ShaderPass>> createFromCompiledShader(
        const void* data, size_t size,
        rhi::Device* device,
        size_t passIndex = 0,
        const std::string& shaderName = std::string());

#ifdef LUMINO_USE_SLANG
    /**
     * コンパイル済み UnifiedShader2 から指定インデックスのパスを構築します。
     * シリアライズを省略できます。(LUMINO_USE_SLANG が有効な場合のみ)
     * @param passIndex UnifiedShader2 内の GlobalShaderPass インデックス (デフォルト 0)
     */
    static Result<Ref<ShaderPass>> createFromUnifiedShader(
        shader::UnifiedShader2* unifiedShader,
        rhi::Device* device,
        size_t passIndex = 0,
        const std::string& shaderName = std::string());
#endif // LUMINO_USE_SLANG

    // アクセサ

    /** このパスの名前 (例: "Forward", "GBuffer") を取得します。 */
    const std::string& passName() const { return m_passName; }

    /**
     * このパスの元になったシェーダの識別名 (例: "Unlit.slang") を取得します。
     *
     * .lcsh に記録されたソースファイル名、または生成時に指定された名前です。
     * パイプライン生成が失敗したときのエラーメッセージに使います。
     */
    const std::string& shaderName() const { return m_shaderName; }

    /** エラーメッセージ用の識別子 ("<シェーダ名>:<パス名>") を取得します。 */
    std::string debugLabel() const {
        return (m_shaderName.empty() ? std::string("(unnamed shader)") : m_shaderName) + ":" + m_passName;
    }

    rhi::ShaderModule* vertexShader() const { return m_vertShader.get(); }
    rhi::ShaderModule* fragmentShader() const { return m_fragShader.get(); }
    const std::string& vertexEntry() const { return m_vertEntry; }
    const std::string& fragmentEntry() const { return m_fragEntry; }
    rhi::PipelineLayout* pipelineLayout() const { return m_pipelineLayout.get(); }
    uint64_t materialParamBufferSize() const { return m_materialParamBufferSize; }

    /** $Material BindGroup のディスクリプタセットインデックスを取得します。 */
    int16_t materialSetIndex() const { return m_materialSetIndex; }

    /** $Global CB のメンバレイアウトを取得します。 */
    const std::vector<MaterialMemberInfo>& materialMembers() const { return m_materialMembers; }

    /** $Material セットの BindGroupLayoutDesc を取得します。 */
    const rhi::BindGroupLayoutDesc& materialLayoutDesc() const { return m_materialLayoutDesc; }

    /** マテリアルセット内のバインディング名を取得します。(materialLayoutDesc().entries と対応) */
    const std::vector<std::string>& materialBindingNames() const { return m_materialBindingNames; }

    /**
     * 各 Sampler バインディングに対応するテクスチャのバインディング名を取得します。
     *
     * materialLayoutDesc().entries と対応します。
     * Sampler 以外のエントリと、対応先を特定できなかった Sampler は空文字列です。
     * Material::setNamedSamplerState はテクスチャ名をキーにするため、パス構築時に逆引きしておきます。
     */
    const std::vector<std::string>& materialSamplerTextureNames() const { return m_materialSamplerTextureNames; }

    /** ビューデータのディスクリプタセットインデックスを取得します。 */
    int16_t viewSetIndex() const { return m_viewSetIndex; }

    /** フレームデータのディスクリプタセットインデックスを取得します。 */
    int16_t frameSetIndex() const { return m_frameSetIndex; }

    /** オブジェクトデータのディスクリプタセットインデックスを取得します。 */
    int16_t objectSetIndex() const { return m_objectSetIndex; }

    /** ビューデータの共有 BindGroupLayoutDesc を取得します。 */
    const rhi::BindGroupLayoutDesc& viewLayoutDesc() const { return m_viewLayoutDesc; }

    /** フレームデータの共有 BindGroupLayoutDesc を取得します。 */
    const rhi::BindGroupLayoutDesc& frameLayoutDesc() const { return m_frameLayoutDesc; }

    /** オブジェクトデータの共有 BindGroupLayoutDesc を取得します。 */
    const rhi::BindGroupLayoutDesc& objectLayoutDesc() const { return m_objectLayoutDesc; }

    /** オブジェクト単位の UBO サイズを取得します。 */
    uint64_t objectUBOSize() const { return m_objectUBOSize; }

    /**
     * 生存している ShaderPass の数 (プロセス全体) を取得します。
     *
     * 1 つの ShaderPass は GPU シェーダモジュール 2 個とパイプラインレイアウト 1 個を所有します。
     * Shader を共有して Material を作ったときに、シェーダモジュールが増えていないことの確認に使います。
     * @see LNGraphicsProfiler::shaderPassCount
     */
    static int32_t liveCount() { return s_liveCount; }

private:
    ShaderPass();

    // Shader は 1 度デシリアライズした UnifiedShader2 から全パスを構築するため、buildFromUnifiedShader を直接呼ぶ
    friend class Shader;

    /**
     * createFromCompiledShader と createFromUnifiedShader が共有する実装です。
     * @param shaderName 空の場合は UnifiedShader2::sourceName() を使う
     */
    static Result<Ref<ShaderPass>> buildFromUnifiedShader(
        shader::UnifiedShader2* unifiedShader, rhi::Device* device, size_t passIndex,
        const std::string& shaderName = std::string());

    std::string m_shaderName;
    std::string m_passName;
    Ref<rhi::ShaderModule> m_vertShader;
    Ref<rhi::ShaderModule> m_fragShader;
    std::string m_vertEntry;
    std::string m_fragEntry;
    Ref<rhi::PipelineLayout> m_pipelineLayout;
    uint64_t m_materialParamBufferSize = 0;
    int16_t m_materialSetIndex = -1;
    std::vector<MaterialMemberInfo> m_materialMembers;

    // シェーダリフレクションから取得したディスクリプタセットインデックス
    int16_t m_viewSetIndex = -1;
    int16_t m_frameSetIndex = -1;
    int16_t m_objectSetIndex = -1;

    // リフレクションから取得したマテリアルセットレイアウト
    rhi::BindGroupLayoutDesc m_materialLayoutDesc;
    std::vector<std::string> m_materialBindingNames;
    std::vector<std::string> m_materialSamplerTextureNames;

    // 共有 BindGroupLayoutDesc (値型、GPU オブジェクトは持たない)
    rhi::BindGroupLayoutDesc m_viewLayoutDesc;
    rhi::BindGroupLayoutDesc m_frameLayoutDesc;
    rhi::BindGroupLayoutDesc m_objectLayoutDesc;
    uint64_t m_objectUBOSize = 0;

    /** 生存インスタンス数 */
    static int32_t s_liveCount;
};

} // namespace ln
