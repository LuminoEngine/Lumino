#include <LuminoCore/Graphics/ForwardRenderer.hpp>
#include <LuminoCore/Graphics/GraphicsContext.hpp>
#include <LuminoCore/Graphics/GraphicsModule.hpp>

namespace ln {

Result<Ref<ForwardRenderer>> ForwardRenderer::create(GraphicsContext* ctx) {
    auto fw   = Ref<ForwardRenderer>::adopt(new ForwardRenderer());
    fw->m_ctx      = ctx;
    fw->m_renderer = ctx->renderer();
    return fw;
}

Result<void> ForwardRenderer::renderFrame(
    rhi::TextureView* colorTarget,
    rhi::TextureView* depthTarget,
    const Camera& camera,
    const RenderObject* objects,
    size_t objectCount,
    const Color& clearColor) {

    // ライトを各マテリアルに設定
    for (size_t i = 0; i < objectCount; ++i) {
        if (!objects[i].mesh) continue;
        for (auto& material : objects[i].mesh->materials()) {
            if (material) {
                material->setLight(m_light);
            }
        }
    }

    m_renderer->beginFrame();
    m_renderer->beginRenderPass(colorTarget, depthTarget, camera, clearColor);

    for (size_t i = 0; i < objectCount; ++i) {
        const RenderObject& obj = objects[i];
        auto result = m_renderer->drawMeshImmediate(obj.mesh.get(), obj.transform);
        if (!result) {
            return result;
        }
    }

    m_renderer->endRenderPass();
    m_renderer->endFrame();

    return {};
}

} // namespace ln
