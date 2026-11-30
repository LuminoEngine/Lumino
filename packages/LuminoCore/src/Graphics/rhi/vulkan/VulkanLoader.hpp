#pragma once

/**
 * @file VulkanLoader.hpp
 * Vulkan ローダーの動的ロード
 *
 * vulkan-1.lib / libvulkan.so をリンクせず、volk を通じて実行時にローダーを dlopen します。
 * - Vulkan が使えない環境でもプロセスが起動できます。
 * - ビルドに Vulkan SDK が不要になり、vulkan-headers だけで完結します。
 * - デバイスレベルの関数を vkGetDeviceProcAddr で直接取得し、ローダーのディスパッチを 1 段省けます。
 *
 * 注意: volk が宣言する関数ポインタの集合は VK_USE_PLATFORM_* の定義有無で変化します。
 * サーフェス生成は GLFW に任せておりこれらを定義しないため、volk.c も同じ条件でビルドする必要があります。
 * (CMakeLists.txt の volk::volk_headers を参照)
 */

#include <volk.h>

namespace ln::rhi::vulkan {

/**
 * Vulkan ローダー (Windows: vulkan-1.dll, Linux: libvulkan.so.1) をロードし、インスタンス生成前に必要なグローバル関数を取得します。
 *
 * 2 回目以降は最初の結果をそのまま返します。
 * ローダーが見つからない環境では false を返します。
 */
bool loadVulkanLoader();

} // namespace ln::rhi::vulkan
