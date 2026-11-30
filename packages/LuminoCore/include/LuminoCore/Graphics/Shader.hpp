#pragma once
#include "../Common.hpp"
#include "../Object.hpp"
#include "ShaderPass.hpp"

namespace ln {

class GraphicsContext;
class GraphicsModule;

/**
 * コンパイル済みシェーダ (.lcsh) から構築した ShaderPass 群を保持する共有オブジェクトです。
 *
 * GPU シェーダモジュールとパイプラインレイアウトは作成時に 1 度だけ生成されます。
 * ここから作られた Material はすべて同じ ShaderPass を共有します。
 * Material の数に比例して GPU リソースが増えることはありません。
 *
 * ```cpp
 * auto shader = *Shader::createFromCompiledShader(ctx, data, size);
 * auto mat1 = *MaterialFactory::createFromShader(ctx, shader);
 * auto mat2 = *MaterialFactory::createFromShader(ctx, shader);  // モジュールは共有される
 * ```
 *
 * 共有されているかどうかは ShaderPass::liveCount() (C-API では LNGraphicsProfiler::shaderPassCount) で確認できます。
 *
 * @see MaterialFactory::createFromShader
 */
class Shader : public Object {
public:
    ~Shader() override = default;

    /**
     * コンパイル済みシェーダ (.lcsh) のバイナリデータから作成します。
     * @param shaderName エラーメッセージやデバッグラベルに使う識別名
     *                   空の場合は .lcsh に記録されたソースファイル名を使います。
     */
    static Result<Ref<Shader>> createFromCompiledShader(
        GraphicsModule* module, const void* data, size_t size,
        const std::string& shaderName = std::string());

    /** コンパイル済みシェーダ (.lcsh) のバイナリデータから作成します。 */
    static Result<Ref<Shader>> createFromCompiledShader(
        GraphicsContext* ctx, const void* data, size_t size,
        const std::string& shaderName = std::string());

    /**
     * .slang ソースファイルを実行時コンパイルして作成します。
     * LUMINO_USE_SLANG が有効なデスクトップビルドでのみ動作します。
     * @param ctx            GraphicsContext
     * @param shaderFilePath コンパイルする .slang ファイルのパス
     * @param searchPath     lumino.slang を含むディレクトリのパス (空文字列で無効)
     */
    static Result<Ref<Shader>> createFromShaderSourceFile(
        GraphicsContext* ctx,
        std::string_view shaderFilePath,
        std::string_view searchPath);

    /** 全パスを取得します。(シェーダ内の宣言順) */
    const std::vector<Ref<ShaderPass>>& passes() const { return m_passes; }

    /** 既定 (先頭) のパスを取得します。(通常は "Forward") */
    ShaderPass* defaultPass() const { return m_passes.empty() ? nullptr : m_passes.front().get(); }

    /** 名前でパスを検索します。(見つからない場合は nullptr) */
    ShaderPass* findPass(const std::string& name) const;

private:
    Shader() = default;

    /** デシリアライズ済みの UnifiedShader2 から全パスを構築します。 */
    static Result<Ref<Shader>> buildFromUnifiedShader(
        shader::UnifiedShader2* unifiedShader, rhi::Device* device,
        const std::string& shaderName = std::string());

    std::vector<Ref<ShaderPass>> m_passes;
};

} // namespace ln
