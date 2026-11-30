#pragma once
#include "../Common.hpp"
#include "../Object.hpp"
#include "Mesh.hpp"
#include "Material.hpp"

namespace ln {

class GraphicsContext;
class Renderer;

/**
 * 画面左上にビットマップフォントでデバッグ文字列を描画します。
 *
 * - ASCII 文字のみ使用できます。
 * - 1 フレームあたり最大 512 文字 (改行含む) まで蓄積できます。
 * - GraphicsContext が所有し、EndFrame 内で render() が呼び出されます。
 */
class DebugPrint : public Object {
public:
    static Result<Ref<DebugPrint>> create(GraphicsContext* ctx);

    /**
     * デバッグ文字列をバッファに蓄積します。(末尾に改行が付加される)
     */
    void print(std::string_view text);

    /**
     * 蓄積された文字列を描画し、バッファをクリアします。
     */
    Result<void> render(GraphicsContext* ctx);

private:
    DebugPrint() = default;

    // 最大文字数 (改行含む)
    static constexpr uint32_t kMaxChars = 512;
    // 1 文字あたりの頂点数 (2 三角形 = 6 頂点)
    static constexpr uint32_t kVertsPerChar = 4;
    static constexpr uint32_t kIndicesPerChar = 6;

    Ref<rhi::Texture>  m_fontTexture;
    Ref<Material>      m_material;
    Ref<Mesh>          m_mesh;

    // CPU 側のステージングバッファ
    std::vector<Vertex>   m_vertexStaging;
    std::vector<uint32_t> m_indexStaging;

    std::array<char, kMaxChars> m_textBuffer = {};
    uint32_t m_textBufferUsed = 0;
};

} // namespace ln
