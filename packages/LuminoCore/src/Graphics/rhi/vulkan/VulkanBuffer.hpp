#pragma once
#include "VulkanCommon.hpp"

namespace ln::rhi::vulkan {

class VulkanBuffer final : public Buffer {
public:
    VulkanBuffer();
    /**
     * @param deviceLocal  true なら DEVICE_LOCAL メモリ (CPU からマップ不可) を確保する
     *                     初期データは StagingBufferPool::uploadImmediate() 経由でアップロードします。
     */
    VoidResult init(VulkanDevice* device, VkPhysicalDevice physicalDevice, const BufferDesc& desc,
                    bool deviceLocal = false);

    uint64_t size() const override { return m_size; }
    /**
     * 書き込み用のホストポインタを返します。(device-local バッファでは nullptr)
     * 初回呼び出しでマップし、以後はバッファの寿命が尽きるまでマップを保持します。
     */
    void* mappedMemory();

    VkBuffer handle() const { return m_buffer; }
    bool isDeviceLocal() const { return m_deviceLocal; }

protected:
    void finalize() override;

private:
    VulkanDevice* m_device = nullptr;
    VkBuffer m_buffer = VK_NULL_HANDLE;
    VkDeviceMemory m_memory = VK_NULL_HANDLE;
    uint64_t m_size = 0;
    bool m_deviceLocal = false;
    void* m_mapped = nullptr;
};

} // namespace ln::rhi::vulkan
