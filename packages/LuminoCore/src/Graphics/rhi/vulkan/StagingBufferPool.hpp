#pragma once

/**
 * @file StagingBufferPool.hpp
 * CPU から GPU への同期アップロード用の、ホスト可視ステージングバッファプールです。
 *
 * HOST_VISIBLE | HOST_COHERENT なステージングバッファからワンタイムのコマンドバッファでコピーし、完了を待ちます。
 * 解放されたページはプールに戻して再利用します。
 * TODO: 現状は同期転送のみ
 */

#include <LuminoCore/Common.hpp>
#include "VulkanCommon.hpp"

namespace ln::rhi::vulkan {

class StagingBufferPool {
public:
    StagingBufferPool() = default;
    StagingBufferPool(const StagingBufferPool&) = delete;
    StagingBufferPool& operator=(const StagingBufferPool&) = delete;

    void init(VulkanDevice* device, VkPhysicalDevice physicalDevice);
    void destroy();

    /** data から size バイトを dstBuffer (デバイスローカル) へコピーし、完了を待ちます。 */
    void uploadImmediate(VkBuffer dstBuffer, const void* data, VkDeviceSize size,
                         VkDeviceSize dstOffset = 0);

    /**
     * data から size バイトを dstImage の矩形領域 (x, y, width, height) へコピーし、完了を待ちます。
     * レイアウトは oldLayout -> TRANSFER_DST_OPTIMAL -> SHADER_READ_ONLY_OPTIMAL と遷移します。
     * oldLayout に UNDEFINED を渡すと既存の内容は破棄されます。部分的な書き込みでは SHADER_READ_ONLY_OPTIMAL を渡してください。
     */
    void uploadTextureImmediate(VkImage dstImage, VkImageLayout oldLayout, const void* data, VkDeviceSize size,
                                uint32_t x, uint32_t y, uint32_t width, uint32_t height);

    /**
     * srcImage のピクセルデータを CPU 側のバッファへコピーします。
     * 転送用にレイアウトを遷移し、完了後に currentLayout へ戻します。
     */
    std::vector<uint8_t> downloadTextureImmediate(VkImage srcImage, VkImageLayout currentLayout,
                                                  uint32_t width, uint32_t height);

private:
    struct Page {
        VkBuffer buffer = VK_NULL_HANDLE;
        VkDeviceMemory memory = VK_NULL_HANDLE;
        VkDeviceSize capacity = 0;
    };

    Page acquirePage(VkDeviceSize size);
    void releasePage(Page page) { m_freePages.push_back(page); }
    Page createPage(VkDeviceSize size);
    void writePage(const Page& page, const void* data, VkDeviceSize size);

    VulkanDevice* m_device = nullptr; // 非所有 (親の VulkanDevice)
    VkDevice m_vkDevice = VK_NULL_HANDLE;
    VkPhysicalDevice m_physicalDevice = VK_NULL_HANDLE;
    std::vector<Page> m_freePages;
};

} // namespace ln::rhi::vulkan
