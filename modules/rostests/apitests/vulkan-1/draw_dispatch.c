/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
 * PURPOSE:     Draw a triangle and run compute shaders on every Vulkan device, and check every result
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <stdlib.h>
#include <windows.h>
#include <wine/vulkan.h>
#include <wine/test.h>
#include "draw_dispatch_shaders.h"

#define SIZE 64u
#define GROUP_SIZE 16u
#define GROUPS 64u
#define VALUES (GROUP_SIZE * GROUPS)
#define GUARDS 16u
#define GUARD 0xdeadbeefu

#define FUNCTIONS \
    X(CreateInstance) X(DestroyInstance) X(EnumeratePhysicalDevices) X(GetPhysicalDeviceProperties) \
    X(GetPhysicalDeviceQueueFamilyProperties) X(GetPhysicalDeviceMemoryProperties) X(CreateDevice) X(DestroyDevice) \
    X(GetDeviceQueue) X(CreateBuffer) X(DestroyBuffer) X(GetBufferMemoryRequirements) X(BindBufferMemory) \
    X(CreateImage) X(DestroyImage) X(GetImageMemoryRequirements) X(BindImageMemory) X(CreateImageView) \
    X(DestroyImageView) X(AllocateMemory) X(FreeMemory) X(MapMemory) X(CreateShaderModule) X(DestroyShaderModule) \
    X(CreatePipelineLayout) X(DestroyPipelineLayout) X(CreateRenderPass) X(DestroyRenderPass) X(CreateFramebuffer) \
    X(DestroyFramebuffer) X(CreateGraphicsPipelines) X(CreateComputePipelines) X(DestroyPipeline) \
    X(CreateDescriptorSetLayout) X(DestroyDescriptorSetLayout) X(CreateDescriptorPool) X(DestroyDescriptorPool) \
    X(AllocateDescriptorSets) X(UpdateDescriptorSets) X(CreateCommandPool) X(DestroyCommandPool) \
    X(AllocateCommandBuffers) X(BeginCommandBuffer) X(EndCommandBuffer) X(CreateFence) X(DestroyFence) \
    X(WaitForFences) X(QueueSubmit) X(CmdBeginRenderPass) X(CmdEndRenderPass) X(CmdBindPipeline) \
    X(CmdBindVertexBuffers) X(CmdBindIndexBuffer) X(CmdPushConstants) X(CmdDrawIndexed) X(CmdBindDescriptorSets) \
    X(CmdDispatch) X(CmdPipelineBarrier) X(CmdCopyImageToBuffer)

#define X(name) static PFN_vk##name p##name;
FUNCTIONS
#undef X

#define CHECK_VK(call) do { \
    VkResult result = (call); \
    ok(result == VK_SUCCESS, "%s: %s returned %d\n", Gpu->Name, #call, result); \
    if (result != VK_SUCCESS) goto Cleanup; \
} while (0)

typedef struct
{
    char Name[VK_MAX_PHYSICAL_DEVICE_NAME_SIZE];
    VkPhysicalDeviceMemoryProperties Memory;
    VkDevice Device;
    VkQueue Queue;
    VkCommandPool Pool;
    VkCommandBuffer Commands;
    VkFence Fence;
} GPU;

typedef struct
{
    VkBuffer Buffer;
    VkDeviceMemory Memory;
    void *Data;
} BUFFER;

typedef void (*GPU_TEST)(GPU *Gpu);

static VkResult
Allocate(GPU *Gpu, const VkMemoryRequirements *Needs, VkMemoryPropertyFlags Flags, VkDeviceMemory *Memory)
{
    VkMemoryAllocateInfo Info = { VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO };
    uint32_t Type;

    for (Type = 0; Type < Gpu->Memory.memoryTypeCount; ++Type)
        if ((Needs->memoryTypeBits & (1u << Type)) && (Gpu->Memory.memoryTypes[Type].propertyFlags & Flags) == Flags)
            break;
    ok(Type < Gpu->Memory.memoryTypeCount, "%s: no memory type with the flags %#x\n", Gpu->Name, Flags);
    if (Type == Gpu->Memory.memoryTypeCount)
        return VK_ERROR_FEATURE_NOT_PRESENT;
    Info.allocationSize = Needs->size;
    Info.memoryTypeIndex = Type;
    return pAllocateMemory(Gpu->Device, &Info, NULL, Memory);
}

static VkResult
CreateBuffer(GPU *Gpu, VkDeviceSize Size, VkBufferUsageFlags Usage, BUFFER *Out)
{
    VkBufferCreateInfo Info = { VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO };
    VkMemoryRequirements Needs;
    VkResult Result;

    Info.size = Size;
    Info.usage = Usage;
    Result = pCreateBuffer(Gpu->Device, &Info, NULL, &Out->Buffer);
    if (Result != VK_SUCCESS)
        return Result;
    pGetBufferMemoryRequirements(Gpu->Device, Out->Buffer, &Needs);
    Result = Allocate(Gpu, &Needs, VK_MEMORY_PROPERTY_HOST_VISIBLE_BIT | VK_MEMORY_PROPERTY_HOST_COHERENT_BIT, &Out->Memory);
    if (Result == VK_SUCCESS)
        Result = pBindBufferMemory(Gpu->Device, Out->Buffer, Out->Memory, 0);
    if (Result == VK_SUCCESS)
        Result = pMapMemory(Gpu->Device, Out->Memory, 0, VK_WHOLE_SIZE, 0, &Out->Data);
    return Result;
}

static void
DestroyBuffer(GPU *Gpu, BUFFER *Old)
{
    pDestroyBuffer(Gpu->Device, Old->Buffer, NULL);
    pFreeMemory(Gpu->Device, Old->Memory, NULL);
}

static VkResult
CreateShader(GPU *Gpu, const uint32_t *Code, size_t Size, VkShaderModule *Shader)
{
    VkShaderModuleCreateInfo Info = { VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO };

    Info.codeSize = Size;
    Info.pCode = Code;
    return pCreateShaderModule(Gpu->Device, &Info, NULL, Shader);
}

static VkResult
Begin(GPU *Gpu)
{
    VkCommandBufferBeginInfo Info = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO };

    Info.flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT;
    return pBeginCommandBuffer(Gpu->Commands, &Info);
}

static VkResult
Run(GPU *Gpu)
{
    VkSubmitInfo Submit = { VK_STRUCTURE_TYPE_SUBMIT_INFO };
    VkResult Result = pEndCommandBuffer(Gpu->Commands);

    if (Result != VK_SUCCESS)
        return Result;
    Submit.commandBufferCount = 1;
    Submit.pCommandBuffers = &Gpu->Commands;
    Result = pQueueSubmit(Gpu->Queue, 1, &Submit, Gpu->Fence);
    if (Result != VK_SUCCESS)
        return Result;
    return pWaitForFences(Gpu->Device, 1, &Gpu->Fence, VK_TRUE, ~(uint64_t)0);
}

static BOOL
Near(DWORD Pixel, UINT Shift, UINT Expected)
{
    return abs((int)((Pixel >> Shift) & 0xff) - (int)Expected) <= 1;
}

static void
CheckTriangle(GPU *Gpu, const DWORD *Pixels)
{
    UINT X, Y, Inside = 0, Outside = 0, Skipped = 0;

    for (Y = 0; Y < SIZE; ++Y)
    {
        for (X = 0; X < SIZE; ++X)
        {
            DWORD Pixel = Pixels[Y * SIZE + X];

            /* The centers of these pixels are on the edge, and Vulkan does not say which side owns them */
            if (X == Y)
            {
                ++Skipped;
                continue;
            }
            if (X > Y)
            {
                if (Pixel != 0xff00ff00 && !Outside++)
                    trace("%s: (%u,%u) outside the triangle is %08lx\n", Gpu->Name, X, Y, Pixel);
                continue;
            }
            if ((!Near(Pixel, 0, (255 * (2 * X + 1) + SIZE) / (2 * SIZE)) || !Near(Pixel, 8, (255 * (2 * Y + 1) + SIZE) / (2 * SIZE)) ||
                 !Near(Pixel, 16, 255) || !Near(Pixel, 24, 255)) && !Inside++)
                trace("%s: (%u,%u) inside the triangle is %08lx\n", Gpu->Name, X, Y, Pixel);
        }
    }
    ok(Skipped == SIZE, "%u pixels were skipped\n", Skipped);
    ok(Inside == 0, "%s: %u pixels inside the triangle are wrong\n", Gpu->Name, Inside);
    ok(Outside == 0, "%s: %u pixels outside the triangle are wrong\n", Gpu->Name, Outside);
}

static void
TestTriangle(GPU *Gpu)
{
    static const float Corners[] = { 0.0f, 0.0f, 0.0f, 1.0f, 1.0f, 1.0f };
    static const uint16_t Indices[] = { 2, 0, 1 };
    static const float Blue = 1.0f;
    VkImageCreateInfo ImageInfo = { VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO };
    VkImageViewCreateInfo ViewInfo = { VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO };
    VkAttachmentDescription Attachment = {0};
    VkAttachmentReference Reference = { 0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL };
    VkSubpassDescription Subpass = {0};
    VkSubpassDependency Dependency = {0};
    VkRenderPassCreateInfo PassInfo = { VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO };
    VkFramebufferCreateInfo FrameInfo = { VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO };
    VkPushConstantRange Constants = { VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Blue) };
    VkPipelineLayoutCreateInfo LayoutInfo = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkPipelineShaderStageCreateInfo Stages[2] = { { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO },
                                                  { VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO } };
    VkVertexInputBindingDescription Binding = { 0, 2 * sizeof(float), VK_VERTEX_INPUT_RATE_VERTEX };
    VkVertexInputAttributeDescription Attribute = { 0, 0, VK_FORMAT_R32G32_SFLOAT, 0 };
    VkPipelineVertexInputStateCreateInfo Input = { VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO };
    VkPipelineInputAssemblyStateCreateInfo Assembly = { VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO };
    VkViewport Viewport = { 0.0f, 0.0f, SIZE, SIZE, 0.0f, 1.0f };
    VkRect2D Area = { { 0, 0 }, { SIZE, SIZE } };
    VkPipelineViewportStateCreateInfo ViewportState = { VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO };
    VkPipelineRasterizationStateCreateInfo Raster = { VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO };
    VkPipelineMultisampleStateCreateInfo Samples = { VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO };
    VkPipelineColorBlendAttachmentState Channels = {0};
    VkPipelineColorBlendStateCreateInfo Blend = { VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO };
    VkGraphicsPipelineCreateInfo PipelineInfo = { VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO };
    VkRenderPassBeginInfo PassBegin = { VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO };
    VkClearValue Clear = { { { 0.0f, 1.0f, 0.0f, 1.0f } } };
    VkBufferMemoryBarrier Host = { VK_STRUCTURE_TYPE_BUFFER_MEMORY_BARRIER };
    VkBufferImageCopy Copy = {0};
    VkDeviceSize Offset = 0;
    VkMemoryRequirements Needs;
    VkImage Image = VK_NULL_HANDLE;
    VkDeviceMemory ImageMemory = VK_NULL_HANDLE;
    VkImageView View = VK_NULL_HANDLE;
    VkRenderPass Pass = VK_NULL_HANDLE;
    VkFramebuffer Frame = VK_NULL_HANDLE;
    VkPipelineLayout Layout = VK_NULL_HANDLE;
    VkShaderModule Vertex = VK_NULL_HANDLE, Fragment = VK_NULL_HANDLE;
    VkPipeline Pipeline = VK_NULL_HANDLE;
    BUFFER Corner = {0}, Index = {0}, Readback = {0};

    CHECK_VK(CreateBuffer(Gpu, sizeof(Corners), VK_BUFFER_USAGE_VERTEX_BUFFER_BIT, &Corner));
    CHECK_VK(CreateBuffer(Gpu, sizeof(Indices), VK_BUFFER_USAGE_INDEX_BUFFER_BIT, &Index));
    CHECK_VK(CreateBuffer(Gpu, SIZE * SIZE * sizeof(DWORD), VK_BUFFER_USAGE_TRANSFER_DST_BIT, &Readback));
    memcpy(Corner.Data, Corners, sizeof(Corners));
    memcpy(Index.Data, Indices, sizeof(Indices));
    memset(Readback.Data, 0xcc, SIZE * SIZE * sizeof(DWORD));

    ImageInfo.imageType = VK_IMAGE_TYPE_2D;
    ImageInfo.format = VK_FORMAT_R8G8B8A8_UNORM;
    ImageInfo.extent.width = ImageInfo.extent.height = SIZE;
    ImageInfo.extent.depth = 1;
    ImageInfo.mipLevels = 1;
    ImageInfo.arrayLayers = 1;
    ImageInfo.samples = VK_SAMPLE_COUNT_1_BIT;
    ImageInfo.tiling = VK_IMAGE_TILING_OPTIMAL;
    ImageInfo.usage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT;
    CHECK_VK(pCreateImage(Gpu->Device, &ImageInfo, NULL, &Image));
    pGetImageMemoryRequirements(Gpu->Device, Image, &Needs);
    CHECK_VK(Allocate(Gpu, &Needs, 0, &ImageMemory));
    CHECK_VK(pBindImageMemory(Gpu->Device, Image, ImageMemory, 0));
    ViewInfo.image = Image;
    ViewInfo.viewType = VK_IMAGE_VIEW_TYPE_2D;
    ViewInfo.format = ImageInfo.format;
    ViewInfo.subresourceRange.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    ViewInfo.subresourceRange.levelCount = 1;
    ViewInfo.subresourceRange.layerCount = 1;
    CHECK_VK(pCreateImageView(Gpu->Device, &ViewInfo, NULL, &View));

    Attachment.format = ImageInfo.format;
    Attachment.samples = VK_SAMPLE_COUNT_1_BIT;
    Attachment.loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR;
    Attachment.storeOp = VK_ATTACHMENT_STORE_OP_STORE;
    Attachment.stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE;
    Attachment.stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE;
    Attachment.initialLayout = VK_IMAGE_LAYOUT_UNDEFINED;
    Attachment.finalLayout = VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL;
    Subpass.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS;
    Subpass.colorAttachmentCount = 1;
    Subpass.pColorAttachments = &Reference;
    Dependency.srcSubpass = 0;
    Dependency.dstSubpass = VK_SUBPASS_EXTERNAL;
    Dependency.srcStageMask = VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT;
    Dependency.dstStageMask = VK_PIPELINE_STAGE_TRANSFER_BIT;
    Dependency.srcAccessMask = VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT;
    Dependency.dstAccessMask = VK_ACCESS_TRANSFER_READ_BIT;
    PassInfo.attachmentCount = 1;
    PassInfo.pAttachments = &Attachment;
    PassInfo.subpassCount = 1;
    PassInfo.pSubpasses = &Subpass;
    PassInfo.dependencyCount = 1;
    PassInfo.pDependencies = &Dependency;
    CHECK_VK(pCreateRenderPass(Gpu->Device, &PassInfo, NULL, &Pass));
    FrameInfo.renderPass = Pass;
    FrameInfo.attachmentCount = 1;
    FrameInfo.pAttachments = &View;
    FrameInfo.width = FrameInfo.height = SIZE;
    FrameInfo.layers = 1;
    CHECK_VK(pCreateFramebuffer(Gpu->Device, &FrameInfo, NULL, &Frame));

    LayoutInfo.pushConstantRangeCount = 1;
    LayoutInfo.pPushConstantRanges = &Constants;
    CHECK_VK(pCreatePipelineLayout(Gpu->Device, &LayoutInfo, NULL, &Layout));
    CHECK_VK(CreateShader(Gpu, TriangleVertex, sizeof(TriangleVertex), &Vertex));
    CHECK_VK(CreateShader(Gpu, TriangleFragment, sizeof(TriangleFragment), &Fragment));
    Stages[0].stage = VK_SHADER_STAGE_VERTEX_BIT;
    Stages[0].module = Vertex;
    Stages[1].stage = VK_SHADER_STAGE_FRAGMENT_BIT;
    Stages[1].module = Fragment;
    Stages[0].pName = Stages[1].pName = "main";
    Input.vertexBindingDescriptionCount = 1;
    Input.pVertexBindingDescriptions = &Binding;
    Input.vertexAttributeDescriptionCount = 1;
    Input.pVertexAttributeDescriptions = &Attribute;
    Assembly.topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST;
    ViewportState.viewportCount = ViewportState.scissorCount = 1;
    ViewportState.pViewports = &Viewport;
    ViewportState.pScissors = &Area;
    Raster.polygonMode = VK_POLYGON_MODE_FILL;
    Raster.cullMode = VK_CULL_MODE_NONE;
    Raster.lineWidth = 1.0f;
    Samples.rasterizationSamples = VK_SAMPLE_COUNT_1_BIT;
    Channels.colorWriteMask = VK_COLOR_COMPONENT_R_BIT | VK_COLOR_COMPONENT_G_BIT | VK_COLOR_COMPONENT_B_BIT | VK_COLOR_COMPONENT_A_BIT;
    Blend.attachmentCount = 1;
    Blend.pAttachments = &Channels;
    PipelineInfo.stageCount = ARRAYSIZE(Stages);
    PipelineInfo.pStages = Stages;
    PipelineInfo.pVertexInputState = &Input;
    PipelineInfo.pInputAssemblyState = &Assembly;
    PipelineInfo.pViewportState = &ViewportState;
    PipelineInfo.pRasterizationState = &Raster;
    PipelineInfo.pMultisampleState = &Samples;
    PipelineInfo.pColorBlendState = &Blend;
    PipelineInfo.layout = Layout;
    PipelineInfo.renderPass = Pass;
    CHECK_VK(pCreateGraphicsPipelines(Gpu->Device, VK_NULL_HANDLE, 1, &PipelineInfo, NULL, &Pipeline));

    CHECK_VK(Begin(Gpu));
    PassBegin.renderPass = Pass;
    PassBegin.framebuffer = Frame;
    PassBegin.renderArea = Area;
    PassBegin.clearValueCount = 1;
    PassBegin.pClearValues = &Clear;
    pCmdBeginRenderPass(Gpu->Commands, &PassBegin, VK_SUBPASS_CONTENTS_INLINE);
    pCmdBindPipeline(Gpu->Commands, VK_PIPELINE_BIND_POINT_GRAPHICS, Pipeline);
    pCmdBindVertexBuffers(Gpu->Commands, 0, 1, &Corner.Buffer, &Offset);
    pCmdBindIndexBuffer(Gpu->Commands, Index.Buffer, 0, VK_INDEX_TYPE_UINT16);
    pCmdPushConstants(Gpu->Commands, Layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Blue), &Blue);
    pCmdDrawIndexed(Gpu->Commands, ARRAYSIZE(Indices), 1, 0, 0, 0);
    pCmdEndRenderPass(Gpu->Commands);
    Copy.imageSubresource.aspectMask = VK_IMAGE_ASPECT_COLOR_BIT;
    Copy.imageSubresource.layerCount = 1;
    Copy.imageExtent = ImageInfo.extent;
    pCmdCopyImageToBuffer(Gpu->Commands, Image, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, Readback.Buffer, 1, &Copy);
    Host.srcAccessMask = VK_ACCESS_TRANSFER_WRITE_BIT;
    Host.dstAccessMask = VK_ACCESS_HOST_READ_BIT;
    Host.srcQueueFamilyIndex = Host.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    Host.buffer = Readback.Buffer;
    Host.size = VK_WHOLE_SIZE;
    pCmdPipelineBarrier(Gpu->Commands, VK_PIPELINE_STAGE_TRANSFER_BIT, VK_PIPELINE_STAGE_HOST_BIT, 0, 0, NULL, 1, &Host, 0, NULL);
    CHECK_VK(Run(Gpu));
    CheckTriangle(Gpu, Readback.Data);

Cleanup:
    pDestroyPipeline(Gpu->Device, Pipeline, NULL);
    pDestroyShaderModule(Gpu->Device, Fragment, NULL);
    pDestroyShaderModule(Gpu->Device, Vertex, NULL);
    pDestroyPipelineLayout(Gpu->Device, Layout, NULL);
    pDestroyFramebuffer(Gpu->Device, Frame, NULL);
    pDestroyRenderPass(Gpu->Device, Pass, NULL);
    pDestroyImageView(Gpu->Device, View, NULL);
    pDestroyImage(Gpu->Device, Image, NULL);
    pFreeMemory(Gpu->Device, ImageMemory, NULL);
    DestroyBuffer(Gpu, &Readback);
    DestroyBuffer(Gpu, &Index);
    DestroyBuffer(Gpu, &Corner);
}

static void
Compute(const uint32_t *Source, uint32_t *Target, uint32_t Factor)
{
    uint32_t Group, Local, Total;

    for (Group = 0; Group < GROUPS; ++Group)
    {
        for (Local = Total = 0; Local < GROUP_SIZE; ++Local)
            Total += Source[Group * GROUP_SIZE + Local];
        for (Local = 0; Local < GROUP_SIZE; ++Local)
            Target[Group * GROUP_SIZE + Local] = Source[Group * GROUP_SIZE + Local] * Factor + Total + Group;
    }
}

static void
CheckValues(GPU *Gpu, const char *Name, const uint32_t *Values, const uint32_t *Expected)
{
    UINT i, Wrong = 0, Guards = 0;

    for (i = 0; i < VALUES; ++i)
        if (Values[i] != Expected[i] && !Wrong++)
            trace("%s: %s value %u is %#x, expected %#x\n", Gpu->Name, Name, i, Values[i], Expected[i]);
    for (; i < VALUES + GUARDS; ++i)
        Guards += Values[i] != GUARD;
    ok(Wrong == 0, "%s: %u of the %s values are wrong\n", Gpu->Name, Wrong, Name);
    ok(Guards == 0, "%s: %u values after the %s ones were changed\n", Gpu->Name, Guards, Name);
}

/* The second dispatch reads what the first one wrote and writes over the input of the first one */
static void
TestCompute(GPU *Gpu)
{
    static const uint32_t Factors[2] = { 3, 0x10001 };
    static uint32_t Start[VALUES], Middle[VALUES], Last[VALUES];
    VkDescriptorSetLayoutBinding Bindings[2] = { { 0, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT },
                                                 { 1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_COMPUTE_BIT } };
    VkDescriptorSetLayoutCreateInfo SetLayoutInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkDescriptorPoolSize PoolSize = { VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 4 };
    VkDescriptorPoolCreateInfo PoolInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorSetAllocateInfo SetInfo = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkPushConstantRange Constants = { VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(uint32_t) };
    VkPipelineLayoutCreateInfo LayoutInfo = { VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO };
    VkComputePipelineCreateInfo PipelineInfo = { VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO };
    VkMemoryBarrier Barrier = { VK_STRUCTURE_TYPE_MEMORY_BARRIER };
    VkDescriptorBufferInfo Buffers[4];
    VkWriteDescriptorSet Writes[4];
    VkDescriptorSetLayout SetLayouts[2] = { VK_NULL_HANDLE, VK_NULL_HANDLE };
    VkDescriptorPool Pool = VK_NULL_HANDLE;
    VkPipelineLayout Layout = VK_NULL_HANDLE;
    VkShaderModule Shader = VK_NULL_HANDLE;
    VkPipeline Pipeline = VK_NULL_HANDLE;
    VkDescriptorSet Sets[2];
    BUFFER Data[2] = { {0}, {0} };
    UINT i;

    for (i = 0; i < ARRAYSIZE(Data); ++i)
        CHECK_VK(CreateBuffer(Gpu, (VALUES + GUARDS) * sizeof(uint32_t), VK_BUFFER_USAGE_STORAGE_BUFFER_BIT, &Data[i]));
    for (i = 0; i < VALUES + GUARDS; ++i)
        ((uint32_t *)Data[0].Data)[i] = ((uint32_t *)Data[1].Data)[i] = GUARD;
    for (i = 0; i < VALUES; ++i)
        Start[i] = i * 2654435761u;
    memcpy(Data[0].Data, Start, sizeof(Start));
    Compute(Start, Middle, Factors[0]);
    Compute(Middle, Last, Factors[1]);

    SetLayoutInfo.bindingCount = ARRAYSIZE(Bindings);
    SetLayoutInfo.pBindings = Bindings;
    CHECK_VK(pCreateDescriptorSetLayout(Gpu->Device, &SetLayoutInfo, NULL, &SetLayouts[0]));
    SetLayouts[1] = SetLayouts[0];
    PoolInfo.maxSets = ARRAYSIZE(Sets);
    PoolInfo.poolSizeCount = 1;
    PoolInfo.pPoolSizes = &PoolSize;
    CHECK_VK(pCreateDescriptorPool(Gpu->Device, &PoolInfo, NULL, &Pool));
    SetInfo.descriptorPool = Pool;
    SetInfo.descriptorSetCount = ARRAYSIZE(Sets);
    SetInfo.pSetLayouts = SetLayouts;
    CHECK_VK(pAllocateDescriptorSets(Gpu->Device, &SetInfo, Sets));
    memset(Writes, 0, sizeof(Writes));
    for (i = 0; i < ARRAYSIZE(Writes); ++i)
    {
        Buffers[i].buffer = Data[(i / 2) ^ (i % 2)].Buffer;
        Buffers[i].offset = 0;
        Buffers[i].range = VK_WHOLE_SIZE;
        Writes[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET;
        Writes[i].dstSet = Sets[i / 2];
        Writes[i].dstBinding = i % 2;
        Writes[i].descriptorCount = 1;
        Writes[i].descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER;
        Writes[i].pBufferInfo = &Buffers[i];
    }
    pUpdateDescriptorSets(Gpu->Device, ARRAYSIZE(Writes), Writes, 0, NULL);

    LayoutInfo.setLayoutCount = 1;
    LayoutInfo.pSetLayouts = SetLayouts;
    LayoutInfo.pushConstantRangeCount = 1;
    LayoutInfo.pPushConstantRanges = &Constants;
    CHECK_VK(pCreatePipelineLayout(Gpu->Device, &LayoutInfo, NULL, &Layout));
    CHECK_VK(CreateShader(Gpu, GroupsCompute, sizeof(GroupsCompute), &Shader));
    PipelineInfo.stage.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO;
    PipelineInfo.stage.stage = VK_SHADER_STAGE_COMPUTE_BIT;
    PipelineInfo.stage.module = Shader;
    PipelineInfo.stage.pName = "main";
    PipelineInfo.layout = Layout;
    CHECK_VK(pCreateComputePipelines(Gpu->Device, VK_NULL_HANDLE, 1, &PipelineInfo, NULL, &Pipeline));

    CHECK_VK(Begin(Gpu));
    pCmdBindPipeline(Gpu->Commands, VK_PIPELINE_BIND_POINT_COMPUTE, Pipeline);
    for (i = 0; i < ARRAYSIZE(Sets); ++i)
    {
        pCmdBindDescriptorSets(Gpu->Commands, VK_PIPELINE_BIND_POINT_COMPUTE, Layout, 0, 1, &Sets[i], 0, NULL);
        pCmdPushConstants(Gpu->Commands, Layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, sizeof(Factors[i]), &Factors[i]);
        pCmdDispatch(Gpu->Commands, GROUPS, 1, 1);
        Barrier.srcAccessMask = VK_ACCESS_SHADER_WRITE_BIT;
        Barrier.dstAccessMask = i ? VK_ACCESS_HOST_READ_BIT : VK_ACCESS_SHADER_READ_BIT | VK_ACCESS_HOST_READ_BIT;
        pCmdPipelineBarrier(Gpu->Commands, VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT,
                            VK_PIPELINE_STAGE_COMPUTE_SHADER_BIT | VK_PIPELINE_STAGE_HOST_BIT, 0, 1, &Barrier, 0, NULL, 0, NULL);
    }
    CHECK_VK(Run(Gpu));
    CheckValues(Gpu, "first", Data[1].Data, Middle);
    CheckValues(Gpu, "second", Data[0].Data, Last);

Cleanup:
    pDestroyPipeline(Gpu->Device, Pipeline, NULL);
    pDestroyShaderModule(Gpu->Device, Shader, NULL);
    pDestroyPipelineLayout(Gpu->Device, Layout, NULL);
    pDestroyDescriptorPool(Gpu->Device, Pool, NULL);
    pDestroyDescriptorSetLayout(Gpu->Device, SetLayouts[0], NULL);
    DestroyBuffer(Gpu, &Data[1]);
    DestroyBuffer(Gpu, &Data[0]);
}

static void
TestDevice(VkPhysicalDevice Physical, VkQueueFlags Kind, GPU_TEST Test)
{
    static const float Priority = 1.0f;
    VkDeviceQueueCreateInfo QueueInfo = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo DeviceInfo = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkCommandPoolCreateInfo PoolInfo = { VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO };
    VkCommandBufferAllocateInfo CommandInfo = { VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO };
    VkFenceCreateInfo FenceInfo = { VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
    VkQueueFamilyProperties *Families;
    VkPhysicalDeviceProperties Properties;
    uint32_t Count = 0, Family;
    GPU Storage = {{0}}, *Gpu = &Storage;

    pGetPhysicalDeviceProperties(Physical, &Properties);
    memcpy(Gpu->Name, Properties.deviceName, sizeof(Gpu->Name));
    pGetPhysicalDeviceMemoryProperties(Physical, &Gpu->Memory);
    pGetPhysicalDeviceQueueFamilyProperties(Physical, &Count, NULL);
    Families = calloc(Count, sizeof(*Families));
    ok(Families != NULL, "%s: no memory for %u queue families\n", Gpu->Name, Count);
    if (!Families)
        return;
    pGetPhysicalDeviceQueueFamilyProperties(Physical, &Count, Families);
    for (Family = 0; Family < Count && !(Families[Family].queueFlags & Kind); ++Family);
    free(Families);
    if (Family == Count)
    {
        skip("%s: no queue with the flags %#x\n", Gpu->Name, Kind);
        return;
    }
    trace("testing %s\n", Gpu->Name);
    QueueInfo.queueFamilyIndex = PoolInfo.queueFamilyIndex = Family;
    QueueInfo.queueCount = 1;
    QueueInfo.pQueuePriorities = &Priority;
    DeviceInfo.queueCreateInfoCount = 1;
    DeviceInfo.pQueueCreateInfos = &QueueInfo;
    CHECK_VK(pCreateDevice(Physical, &DeviceInfo, NULL, &Gpu->Device));
    pGetDeviceQueue(Gpu->Device, Family, 0, &Gpu->Queue);
    CHECK_VK(pCreateCommandPool(Gpu->Device, &PoolInfo, NULL, &Gpu->Pool));
    CommandInfo.commandPool = Gpu->Pool;
    CommandInfo.level = VK_COMMAND_BUFFER_LEVEL_PRIMARY;
    CommandInfo.commandBufferCount = 1;
    CHECK_VK(pAllocateCommandBuffers(Gpu->Device, &CommandInfo, &Gpu->Commands));
    CHECK_VK(pCreateFence(Gpu->Device, &FenceInfo, NULL, &Gpu->Fence));
    Test(Gpu);

Cleanup:
    if (!Gpu->Device)
        return;
    pDestroyFence(Gpu->Device, Gpu->Fence, NULL);
    pDestroyCommandPool(Gpu->Device, Gpu->Pool, NULL);
    pDestroyDevice(Gpu->Device, NULL);
}

static void
ForEachDevice(VkQueueFlags Kind, GPU_TEST Test)
{
    VkApplicationInfo App = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo Info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    HMODULE Loader = LoadLibraryA("vulkan-1.dll");
    VkPhysicalDevice *Physical = NULL;
    uint32_t Count = 0, i;
    VkInstance Instance;
    VkResult Result;

    if (!Loader)
    {
        skip("No Vulkan loader\n");
        return;
    }
#define X(name) p##name = (PFN_vk##name)GetProcAddress(Loader, "vk" #name); ok(p##name != NULL, "no vk%s\n", #name); if (!p##name) return;
    FUNCTIONS
#undef X
    App.apiVersion = VK_API_VERSION_1_0;
    Info.pApplicationInfo = &App;
    Result = pCreateInstance(&Info, NULL, &Instance);
    if (Result == VK_ERROR_INCOMPATIBLE_DRIVER)
    {
        skip("No Vulkan driver\n");
        return;
    }
    ok(Result == VK_SUCCESS, "vkCreateInstance returned %d\n", Result);
    if (Result != VK_SUCCESS)
        return;
    Result = pEnumeratePhysicalDevices(Instance, &Count, NULL);
    ok(Result == VK_SUCCESS, "vkEnumeratePhysicalDevices returned %d\n", Result);
    if (Result != VK_SUCCESS)
        goto Cleanup;
    if (!Count)
    {
        skip("No Vulkan device\n");
        goto Cleanup;
    }
    Physical = calloc(Count, sizeof(*Physical));
    ok(Physical != NULL, "No memory for %u devices\n", Count);
    if (!Physical)
        goto Cleanup;
    Result = pEnumeratePhysicalDevices(Instance, &Count, Physical);
    ok(Result == VK_SUCCESS, "vkEnumeratePhysicalDevices returned %d\n", Result);
    if (Result != VK_SUCCESS)
        goto Cleanup;
    for (i = 0; i < Count; ++i)
        TestDevice(Physical[i], Kind, Test);

Cleanup:
    free(Physical);
    pDestroyInstance(Instance, NULL);
}

START_TEST(triangle)
{
    ForEachDevice(VK_QUEUE_GRAPHICS_BIT, TestTriangle);
}

START_TEST(compute)
{
    ForEachDevice(VK_QUEUE_COMPUTE_BIT, TestCompute);
}
