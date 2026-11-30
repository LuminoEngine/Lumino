#pragma once
#include "../Common.hpp"
#include "Camera.hpp"
#include "Material.hpp"
#include "Mesh.hpp"
#include "Renderer.hpp"
#include "Transform.hpp"

namespace ln {

class GraphicsContext;

/** 描画対象のオブジェクトです。 */
struct RenderObject {
    Ref<Mesh> mesh;
    Transform transform;
};

/** フォワードレンダラーのライティングパラメータです。 */
struct DirectionalLight {
    Vector3 direction = Vector3{0.0f, -1.0f, 0.5f};
    Color color       = Color::white();
    Color ambient     = Color{0.15f, 0.15f, 0.15f, 1.0f};
};


/**
 * Renderer をベースにしたシングルパスのフォワードレンダラーです。
 *
 * ライティングデータ (Scene UBO, set=1 BindGroup) を管理し、フレーム全体を 1 回の呼び出しで描画します。
 * カメラデータ (set=0) は Renderer が管理します。
 * カスタムのマルチパスレンダリングには renderer() を使用してください。
 */
class ForwardRenderer : public RefObject {
public:
    static Result<Ref<ForwardRenderer>> create(GraphicsContext* ctx);

    // 下層の Renderer へのアクセス

    /** Renderer を取得します。 */
    Renderer* renderer() const { return m_renderer; }

    // Renderer API の転送

    rhi::TextureFormat      colorFormat()           const { return m_renderer->colorFormat(); }
    rhi::TextureFormat      depthFormat()           const { return m_renderer->depthFormat(); }

    void beginFrame() { m_renderer->beginFrame(); }
    void endFrame() { m_renderer->endFrame(); }
    void beginRenderPass(rhi::TextureView* c, rhi::TextureView* d,
                         const Camera& camera, const Color& clear = Color{0,0,0,1})                    { m_renderer->beginRenderPass(c, d, camera, clear); }
    void beginRenderPass(rhi::TextureView* c, rhi::TextureView* d,
                         const Color& clear = Color{0,0,0,1})                                          { m_renderer->beginRenderPass(c, d, clear); }
    void endRenderPass()                                                                                { m_renderer->endRenderPass(); }
    void setPassBindGroup(uint32_t set, rhi::BindGroup* bg,
                          uint32_t dynOffset = 0, uint32_t dynOffsetCount = 0)                                   { m_renderer->setPassBindGroup(set, bg, dynOffset, dynOffsetCount); }
    Result<void> drawMesh(Mesh* mesh, const Transform& t)                                              { return m_renderer->drawMeshImmediate(mesh, t); }
    Result<void> drawScreenRect(Material* mat)                                                         { return m_renderer->drawScreenRect(mat); }

    // ForwardRenderer 固有の API

    /** renderFrame() が使用する平行光源を設定します。 */
    void setLight(const DirectionalLight& light) { m_light = light; }

    /**
     * シングルパスのフレームを描画します。
     *
     * 次のコードと等価です。
     * @code
     *   updateViewUBO(camera);
     *   renderer()->beginFrame();
     *   renderer()->beginRenderPass(colorTarget, depthTarget, clearColor);
     *   renderer()->setPassBindGroup(0, viewBindGroup());
     *   for (auto& obj : objects) renderer()->drawMesh(obj.mesh.get(), obj.transform);
     *   renderer()->endRenderPass();
     *   renderer()->endFrame();
     * @endcode
     */
    /// @param objects  描画対象の配列
    Result<void> renderFrame(
        rhi::TextureView* colorTarget,
        rhi::TextureView* depthTarget,
        const Camera& camera,
        const RenderObject* objects,
        size_t objectCount,
        const Color& clearColor = Color{0.1f, 0.1f, 0.1f, 1.0f});


private:
    ForwardRenderer() = default;

    Renderer* m_renderer = nullptr;  // 非所有 (GraphicsContext が所有する)

    // フレームごとのシーンデータ (ライティング) アロケータ
    std::unique_ptr<DynamicUniformAllocator> m_sceneAllocator;

    // リフレクションから得たシーンセットのインデックス
    int16_t m_sceneSetIndex = -1;

    DirectionalLight m_light;

    GraphicsContext* m_ctx = nullptr;
};

} // namespace ln
