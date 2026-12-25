/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Clear, read back and present a CPU Vulkan swapchain through the system loader
 * COPYRIGHT:   Copyright 2026 LiberNT
 */

#include <windows.h>
#include <wine/vulkan.h>
#include <wine/test.h>

#define FUNCTIONS \
    X(CreateInstance) X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) \
    X(GetPhysicalDeviceQueueFamilyProperties) X(GetPhysicalDeviceMemoryProperties) \
    X(CreateWin32SurfaceKHR) X(DestroySurfaceKHR) X(GetPhysicalDeviceSurfaceSupportKHR) \
    X(GetPhysicalDeviceSurfaceCapabilitiesKHR) X(GetPhysicalDeviceSurfaceFormatsKHR) \
    X(CreateDevice) X(DestroyDevice) X(GetDeviceQueue) X(CreateSwapchainKHR) X(DestroySwapchainKHR) \
    X(GetSwapchainImagesKHR) X(AcquireNextImageKHR) X(CreateFence) X(WaitForFences) X(DestroyFence) \
    X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(AllocateMemory) X(FreeMemory) \
    X(BindBufferMemory) X(MapMemory) X(UnmapMemory) X(CreateCommandPool) X(DestroyCommandPool) \
    X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(CmdPipelineBarrier) \
    X(CmdClearColorImage) X(CmdCopyImageToBuffer) X(QueueSubmit) X(QueueWaitIdle) X(QueuePresentKHR)

#define X(name) static PFN_vk##name p##name;
FUNCTIONS
#undef X

#define CHECK_VK(call) do { \
    VkResult result = (call); \
    ok(result == VK_SUCCESS, "%s returned %d\n", #call, result); \
    if (result != VK_SUCCESS) goto Cleanup; \
} while (0)

static void TestSwapchain(VkPhysicalDevice physical, VkSurfaceKHR surface)
{
    const char *extension = VK_KHR_SWAPCHAIN_EXTENSION_NAME;
    const float priority = 1.0f;
    const VkMemoryPropertyFlags flags = VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT;
    VkQueueFamilyProperties families[16];
    VkSurfaceFormatKHR formats[16];
    VkSurfaceCapabilitiesKHR caps;
    VkPhysicalDeviceMemoryProperties memory;
    VkMemoryRequirements requirements;
    VkDeviceQueueCreateInfo queue_info = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo device_info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkSwapchainCreateInfoKHR chain_info = { VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR };
    VkBufferCreateInfo buffer_info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryAllocateInfo allocation = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    VkCommandPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo cmd_info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkCommandBufferBeginInfo begin = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };
    VkFenceCreateInfo fence_info = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkImageMemoryBarrier barrier = { VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER };
    VkMemoryBarrier host = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    VkClearColorValue green = { { 0.0f, 1.0f, 0.0f, 1.0f } };
    VkBufferImageCopy copy = {0};
    VkSubmitInfo submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkPresentInfoKHR present = { VK_STRUCTURE_TYPE_PRESENT_INFO_KHR };
    VkDevice device = VK_NULL_HANDLE;
    VkSwapchainKHR chain = VK_NULL_HANDLE;
    VkCommandPool pool = VK_NULL_HANDLE;
    VkFence fence = VK_NULL_HANDLE;
    VkBuffer buffer = VK_NULL_HANDLE;
    VkDeviceMemory backing = VK_NULL_HANDLE;
    VkCommandBuffer cmd;
    VkImage images[16];
    VkQueue queue;
    VkBool32 supported;
    uint32_t count = ARRAYSIZE(families), i, index;
    void *pixel;

    pGetPhysicalDeviceQueueFamilyProperties(physical, &count, families);
    for (i = 0; i < count; ++i)
    {
        CHECK_VK(pGetPhysicalDeviceSurfaceSupportKHR(physical, i, surface, &supported));
        if (supported && (families[i].queueFlags & VK_QUEUE_GRAPHICS_BIT))
            break;
    }
    ok(i < count, "No graphics queue with present support\n");
    if (i == count)
        return;
    queue_info.queueFamilyIndex = pool_info.queueFamilyIndex = i;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;
    device_info.queueCreateInfoCount = 1;
    device_info.pQueueCreateInfos = &queue_info;
    device_info.enabledExtensionCount = 1;
    device_info.ppEnabledExtensionNames = &extension;
    CHECK_VK(pCreateDevice(physical, &device_info, NULL, &device));
    pGetDeviceQueue(device, i, 0, &queue);
    CHECK_VK(pGetPhysicalDeviceSurfaceCapabilitiesKHR(physical, surface, &caps));
    count = ARRAYSIZE(formats);
    CHECK_VK(pGetPhysicalDeviceSurfaceFormatsKHR(physical, surface, &count, formats));
    for (i = 0; i < count; ++i)
        if (formats[i].format == VK_FORMAT_B8G8R8A8_UNORM || formats[i].format == VK_FORMAT_R8G8B8A8_UNORM)
            break;
    chain_info.imageUsage = VK_IMAGE_USAGE_TRANSFER_SRC_BIT | VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    if (i == count || (caps.supportedUsageFlags & chain_info.imageUsage) != chain_info.imageUsage)
    {
        skip("No transferable 8-bit swapchain\n");
        goto Cleanup;
    }
    chain_info.surface = surface;
    chain_info.minImageCount = caps.minImageCount;
    chain_info.imageFormat = formats[i].format;
    chain_info.imageColorSpace = formats[i].colorSpace;
    chain_info.imageExtent = caps.currentExtent;
    chain_info.imageArrayLayers = 1;
    chain_info.preTransform = caps.currentTransform;
    chain_info.compositeAlpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    chain_info.presentMode = VK_PRESENT_MODE_FIFO_KHR;
    CHECK_VK(pCreateSwapchainKHR(device, &chain_info, NULL, &chain));
    count = ARRAYSIZE(images);
    CHECK_VK(pGetSwapchainImagesKHR(device, chain, &count, images));
    buffer_info.size = 4;
    buffer_info.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    CHECK_VK(pCreateBuffer(device, &buffer_info, NULL, &buffer));
    pGetBufferMemoryRequirements(device, buffer, &requirements);
    pGetPhysicalDeviceMemoryProperties(physical, &memory);
    for (i = 0; i < memory.memoryTypeCount; ++i)
        if ((requirements.memoryTypeBits & (1u << i)) && (memory.memoryTypes[i].propertyFlags & flags) == flags)
            break;
    ok(i < memory.memoryTypeCount, "No coherent readback memory\n");
    if (i == memory.memoryTypeCount)
        goto Cleanup;
    allocation.memoryTypeIndex = i;
    allocation.allocationSize = requirements.size;
    CHECK_VK(pAllocateMemory(device, &allocation, NULL, &backing));
    CHECK_VK(pBindBufferMemory(device, buffer, backing, 0));
    CHECK_VK(pCreateCommandPool(device, &pool_info, NULL, &pool));
    cmd_info.commandPool = pool;
    cmd_info.commandBufferCount = 1;
    CHECK_VK(pAllocateCommandBuffers(device, &cmd_info, &cmd));
    CHECK_VK(pCreateFence(device, &fence_info, NULL, &fence));
    CHECK_VK(pAcquireNextImageKHR(device, chain, UINT64_MAX, VK_NULL_HANDLE, fence, &index));
    CHECK_VK(pWaitForFences(device, 1, &fence, VK_TRUE, UINT64_MAX));
    ok(index < count, "Acquired image %u of %u\n", index, count);
    if (index >= count)
        goto Cleanup;
    CHECK_VK(pBeginCommandBuffer(cmd, &begin));
    barrier.srcQueueFamilyIndex = barrier.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    barrier.image = images[index];
    barrier.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    barrier.subresourceRange.levelCount = barrier.subresourceRange.layerCount = 1;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_DST_OPTIMAL;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                        0, NULL, 0, NULL, 1, &barrier);
    pCmdClearColorImage(cmd, barrier.image, barrier.newLayout, &green, 1, &barrier.subresourceRange);
    barrier.oldLayout = barrier.newLayout;
    barrier.newLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    barrier.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_TRANSFER_BIT, 0,
                        0, NULL, 0, NULL, 1, &barrier);
    copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    copy.imageSubresource.layerCount = 1;
    copy.imageExtent.width = copy.imageExtent.height = copy.imageExtent.depth = 1;
    pCmdCopyImageToBuffer(cmd, barrier.image, barrier.newLayout, buffer, 1, &copy);
    host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    barrier.oldLayout = barrier.newLayout;
    barrier.newLayout = VK_IMAGE_LAYOUT_PRESENT_SRC_KHR;
    barrier.srcAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    barrier.dstAccessMask = 0;
    pCmdPipelineBarrier(cmd, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT | VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT,
                        0, 1, &host, 0, NULL, 1, &barrier);
    CHECK_VK(pEndCommandBuffer(cmd));
    submit.commandBufferCount = 1;
    submit.pCommandBuffers = &cmd;
    CHECK_VK(pQueueSubmit(queue, 1, &submit, VK_NULL_HANDLE));
    CHECK_VK(pQueueWaitIdle(queue));
    CHECK_VK(pMapMemory(device, backing, 0, 4, 0, &pixel));
    ok(*(DWORD *)pixel == 0xff00ff00, "Read back %#lx instead of opaque green\n", *(DWORD *)pixel);
    pUnmapMemory(device, backing);
    present.swapchainCount = 1;
    present.pSwapchains = &chain;
    present.pImageIndices = &index;
    CHECK_VK(pQueuePresentKHR(queue, &present));
    CHECK_VK(pQueueWaitIdle(queue));

Cleanup:
    if (fence) pDestroyFence(device, fence, NULL);
    if (pool) pDestroyCommandPool(device, pool, NULL);
    if (buffer) pDestroyBuffer(device, buffer, NULL);
    if (backing) pFreeMemory(device, backing, NULL);
    if (chain) pDestroySwapchainKHR(device, chain, NULL);
    if (device) pDestroyDevice(device, NULL);
}

START_TEST(software_present)
{
    const char *extensions[] = { VK_KHR_SURFACE_EXTENSION_NAME, VK_KHR_WIN32_SURFACE_EXTENSION_NAME };
    VkInstanceCreateInfo info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkWin32SurfaceCreateInfoKHR window = { VK_STRUCTURE_TYPE_WIN32_SURFACE_CREATE_INFO_KHR };
    VkInstance instance = VK_NULL_HANDLE;
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VkPhysicalDevice devices[16];
    VkPhysicalDeviceProperties props;
    uint32_t count = ARRAYSIZE(devices), i;
    HMODULE loader = LoadLibraryW(L"vulkan-1.dll");

    if (!loader)
    {
        skip("No Vulkan loader\n");
        return;
    }
#define X(name) \
    p##name = (PFN_vk##name)GetProcAddress(loader, "vk" #name); \
    ok(p##name != NULL, "Missing vk%s\n", #name); \
    if (!p##name) goto Cleanup;
    FUNCTIONS
#undef X
    info.enabledExtensionCount = ARRAYSIZE(extensions);
    info.ppEnabledExtensionNames = extensions;
    CHECK_VK(pCreateInstance(&info, NULL, &instance));
    CHECK_VK(pEnumeratePhysicalDevices(instance, &count, devices));
    for (i = 0; i < count; ++i)
    {
        pGetPhysicalDeviceProperties(devices[i], &props);
        if (props.deviceType == VK_PHYSICAL_DEVICE_TYPE_CPU)
            break;
    }
    if (i == count)
    {
        skip("No CPU device\n");
        goto Cleanup;
    }
    trace("CPU device: %s\n", props.deviceName);
    window.hinstance = GetModuleHandleW(NULL);
    window.hwnd = CreateWindowW(L"static", L"Vulkan present", WS_POPUP | WS_VISIBLE,
                                0, 0, 128, 128, NULL, NULL, window.hinstance, NULL);
    ok(window.hwnd != NULL, "CreateWindow failed: %lu\n", GetLastError());
    if (window.hwnd)
    {
        CHECK_VK(pCreateWin32SurfaceKHR(instance, &window, NULL, &surface));
        TestSwapchain(devices[i], surface);
    }
Cleanup:
    if (surface) pDestroySurfaceKHR(instance, surface, NULL);
    if (window.hwnd) DestroyWindow(window.hwnd);
    if (instance) pDestroyInstance(instance, NULL);
    FreeLibrary(loader);
}
