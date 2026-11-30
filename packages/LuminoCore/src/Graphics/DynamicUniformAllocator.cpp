#include <LuminoCore/Graphics/DynamicUniformAllocator.hpp>
#include <cstring>

namespace ln {

Result<std::unique_ptr<DynamicUniformAllocator>> DynamicUniformAllocator::create(
    rhi::Device* device,
    rhi::PipelineLayout* pipelineLayout,
    uint32_t setIndex,
    uint32_t binding,
    uint32_t elementSize,
    uint32_t framesInFlight) {

    auto alloc = std::unique_ptr<DynamicUniformAllocator>(new DynamicUniformAllocator());
    alloc->m_device = device;
    alloc->m_pipelineLayout = pipelineLayout;
    alloc->m_setIndex = setIndex;
    alloc->m_binding = binding;
    alloc->m_elementSize = elementSize;
    alloc->m_framesInFlight = framesInFlight;

    // アライメント取得
    auto limits = device->deviceLimits();
    uint32_t alignment = limits.minUniformBufferOffsetAlignment;
    alloc->m_alignedElementSize = ((elementSize + alignment - 1) / alignment) * alignment;
    alloc->m_maxElementsPerPage = limits.maxUniformBufferRange / alloc->m_alignedElementSize;
    alloc->m_pageByteSize = alloc->m_maxElementsPerPage * alloc->m_alignedElementSize;

    // インフライトフレーム数に合わせてリサイズ
    alloc->m_frames.resize(framesInFlight);

    // フレームスロットごとにページを 1 つ作成
    for (uint32_t f = 0; f < framesInFlight; ++f) {
        auto pageResult = alloc->createPage();
        if (!pageResult) return LN_FORWARD_ERROR(pageResult);
        alloc->m_frames[f].pages.push_back(std::move(*pageResult));
    }

    return alloc;
}

void DynamicUniformAllocator::beginFrame(uint32_t frameIndex) {
    m_currentFrameSlot = frameIndex % m_framesInFlight;
    auto& frame = m_frames[m_currentFrameSlot];
    // 全ページをリセット
    for (auto& page : frame.pages) {
        page.usedElements = 0;
    }
    frame.currentPage = 0;
}

DynamicUniformAllocation DynamicUniformAllocator::allocate() {
    auto& frame = m_frames[m_currentFrameSlot];

    // 現在のページが満杯なら次のページへ進む
    while (frame.currentPage < frame.pages.size() &&
           frame.pages[frame.currentPage].usedElements >= m_maxElementsPerPage) {
        ++frame.currentPage;
    }

    // 必要なら新しいページを作成
    if (frame.currentPage >= frame.pages.size()) {
        auto pageResult = createPage();
        // 失敗時は null のアロケーションを返す
        if (!pageResult) {
            return {nullptr, nullptr, 0};
        }
        frame.pages.push_back(std::move(*pageResult));
    }

    auto& page = frame.pages[frame.currentPage];
    uint32_t offset = page.usedElements * m_alignedElementSize;
    void* ptr = page.cpuShadow.data() + offset;
    ++page.usedElements;

    return {ptr, page.bindGroup.get(), offset};
}

VoidResult DynamicUniformAllocator::flushFrame() {
    auto& frame = m_frames[m_currentFrameSlot];
    for (auto& page : frame.pages) {
        if (page.usedElements > 0) {
            uint64_t usedBytes = static_cast<uint64_t>(page.usedElements) * m_alignedElementSize;
            auto result = m_device->writeBuffer(page.buffer.get(), 0, page.cpuShadow.data(), usedBytes);
            if (!result) {
                return result;
            }
        }
    }
    return LN_MAKE_SUCCESS();
}

Result<DynamicUniformAllocator::Page> DynamicUniformAllocator::createPage() {
    Page page;

    // ユニフォームバッファ作成
    rhi::BufferDesc bufDesc;
    bufDesc.size = m_pageByteSize;
    bufDesc.usage = rhi::BufferUsage::Uniform;
    auto bufResult = m_device->createBuffer(bufDesc);
    if (!bufResult) {
        return LN_FORWARD_ERROR(bufResult);
    }
    page.buffer = std::move(*bufResult);

    // シャドウバッファ確保
    page.cpuShadow.resize(m_pageByteSize);

    // このページ用の BindGroup を作成する
    // ディスクリプタの範囲は要素 1 つ分で、オフセットは動的に指定する
    const rhi::BindGroupEntry entry{m_binding, page.buffer.get(), 0, m_alignedElementSize, nullptr, nullptr};
    auto bgResult = m_pipelineLayout->createBindGroup(m_setIndex, &entry, 1);
    if (!bgResult) {
        return LN_FORWARD_ERROR(bgResult);
    }
    page.bindGroup = std::move(*bgResult);

    return page;
}

} // namespace ln
