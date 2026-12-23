/*
 * PROJECT:     LiberNT API tests
 * LICENSE:     GPL-3.0-or-later (https://spdx.org/licenses/GPL-3.0-or-later)
 * PURPOSE:     A descriptor set costs memory for the count it was allocated with, and failing to back it is an error
 * COPYRIGHT:   Copyright 2026 Eitan Hadar <eitanhadar4@gmail.com>
 */

#include <windows.h>
#include <psapi.h>
#include <wine/vulkan.h>
#include <wine/test.h>

#define LAYOUT_MAX_DESCRIPTORS 1000000u
#define VARIABLE_DESCRIPTORS 8096u
#define SET_COUNT 4u
#define COMMIT_LIMIT (32u * 1024 * 1024)
#define JOB_HEADROOM (16u * 1024 * 1024)

#define VK_FUNCS \
    X(vkCreateInstance) X(vkDestroyInstance) X(vkEnumeratePhysicalDevices) X(vkGetPhysicalDeviceProperties2) \
    X(vkGetPhysicalDeviceFeatures2) X(vkCreateDevice) X(vkDestroyDevice) X(vkCreateDescriptorSetLayout) \
    X(vkDestroyDescriptorSetLayout) X(vkGetDescriptorSetLayoutSupport) X(vkCreateDescriptorPool) \
    X(vkDestroyDescriptorPool) X(vkAllocateDescriptorSets)

#define X(name) static PFN_##name p##name;
VK_FUNCS
#undef X

static UINT max_pool_descriptors;

typedef void (*DEVICE_TEST)(VkPhysicalDevice Physical, const char *Name, UINT MaxDescriptors);

static SIZE_T ProcessCommit(void)
{
    PROCESS_MEMORY_COUNTERS counters = { sizeof(counters) };

    GetProcessMemoryInfo(GetCurrentProcess(), &counters, sizeof(counters));
    return counters.PagefileUsage;
}

static VkDevice CreateDevice(VkPhysicalDevice physical, const char *name, BOOL variable)
{
    VkPhysicalDeviceDescriptorIndexingFeatures indexing = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES };
    VkPhysicalDeviceFeatures2 features = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_FEATURES_2, &indexing };
    VkDeviceQueueCreateInfo queue_info = { VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO };
    VkDeviceCreateInfo device_info = { VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO };
    VkDevice device = VK_NULL_HANDLE;
    float priority = 1.0f;
    VkResult vr;

    pvkGetPhysicalDeviceFeatures2(physical, &features);
    if (!indexing.descriptorBindingPartiallyBound || !indexing.descriptorBindingSampledImageUpdateAfterBind
            || (variable && !indexing.descriptorBindingVariableDescriptorCount))
    {
        skip("%s: no update-after-bind partially bound sampled images\n", name);
        return VK_NULL_HANDLE;
    }

    memset(&features.features, 0, sizeof(features.features));
    memset(&indexing, 0, sizeof(indexing));
    indexing.sType = VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_FEATURES;
    indexing.descriptorBindingVariableDescriptorCount = variable;
    indexing.descriptorBindingPartiallyBound = VK_TRUE;
    indexing.descriptorBindingSampledImageUpdateAfterBind = VK_TRUE;
    queue_info.queueCount = 1;
    queue_info.pQueuePriorities = &priority;
    device_info.pNext = &features;
    device_info.queueCreateInfoCount = 1;
    device_info.pQueueCreateInfos = &queue_info;
    vr = pvkCreateDevice(physical, &device_info, NULL, &device);
    ok(vr == VK_SUCCESS, "%s: vkCreateDevice %d\n", name, vr);
    return vr == VK_SUCCESS ? device : VK_NULL_HANDLE;
}

static VkDescriptorSetLayout CreateLayout(VkDevice device, const char *name, UINT count, BOOL variable)
{
    VkDescriptorSetVariableDescriptorCountLayoutSupport variable_support = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_LAYOUT_SUPPORT };
    VkDescriptorSetLayoutBindingFlagsCreateInfo flags_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_BINDING_FLAGS_CREATE_INFO };
    VkDescriptorSetLayoutSupport support = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_SUPPORT, &variable_support };
    VkDescriptorSetLayoutCreateInfo layout_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO };
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    VkDescriptorSetLayoutBinding binding = {0};
    VkDescriptorBindingFlags binding_flags;
    VkResult vr;

    binding_flags = VK_DESCRIPTOR_BINDING_UPDATE_AFTER_BIND_BIT | VK_DESCRIPTOR_BINDING_PARTIALLY_BOUND_BIT;
    if (variable)
        binding_flags |= VK_DESCRIPTOR_BINDING_VARIABLE_DESCRIPTOR_COUNT_BIT;
    flags_info.bindingCount = 1;
    flags_info.pBindingFlags = &binding_flags;
    binding.descriptorType = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    binding.descriptorCount = count;
    binding.stageFlags = VK_SHADER_STAGE_ALL;
    layout_info.pNext = &flags_info;
    layout_info.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_UPDATE_AFTER_BIND_POOL_BIT;
    layout_info.bindingCount = 1;
    layout_info.pBindings = &binding;
    pvkGetDescriptorSetLayoutSupport(device, &layout_info, &support);
    if (!support.supported || (variable && variable_support.maxVariableDescriptorCount < VARIABLE_DESCRIPTORS))
    {
        skip("%s: layout of %u sampled images unsupported\n", name, count);
        return VK_NULL_HANDLE;
    }
    vr = pvkCreateDescriptorSetLayout(device, &layout_info, NULL, &layout);
    ok(vr == VK_SUCCESS, "vkCreateDescriptorSetLayout %d\n", vr);
    return vr == VK_SUCCESS ? layout : VK_NULL_HANDLE;
}

static VkDescriptorPool CreatePool(VkDevice device, UINT sets, UINT descriptors)
{
    VkDescriptorPoolCreateInfo pool_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO };
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorPoolSize pool_size;
    VkResult vr;

    pool_size.type = VK_DESCRIPTOR_TYPE_SAMPLED_IMAGE;
    pool_size.descriptorCount = descriptors;
    pool_info.flags = VK_DESCRIPTOR_POOL_CREATE_UPDATE_AFTER_BIND_BIT;
    pool_info.maxSets = sets;
    pool_info.poolSizeCount = 1;
    pool_info.pPoolSizes = &pool_size;
    vr = pvkCreateDescriptorPool(device, &pool_info, NULL, &pool);
    ok(vr == VK_SUCCESS, "vkCreateDescriptorPool %d\n", vr);
    return vr == VK_SUCCESS ? pool : VK_NULL_HANDLE;
}

static void TestVariableCount(VkPhysicalDevice physical, const char *name, UINT max_descriptors)
{
    VkDescriptorSetVariableDescriptorCountAllocateInfo variable_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_VARIABLE_DESCRIPTOR_COUNT_ALLOCATE_INFO };
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorSetLayout layouts[SET_COUNT];
    VkDescriptorSet sets[SET_COUNT];
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    VkDevice device;
    uint32_t counts[SET_COUNT];
    SIZE_T before, after;
    VkResult vr;
    UINT i;

    if (max_descriptors <= VARIABLE_DESCRIPTORS * 16)
    {
        skip("%s: only %u sampled images per set\n", name, max_descriptors);
        return;
    }
    device = CreateDevice(physical, name, TRUE);
    if (!device)
        return;
    layout = CreateLayout(device, name, max_descriptors, TRUE);
    if (layout)
        pool = CreatePool(device, SET_COUNT, VARIABLE_DESCRIPTORS * SET_COUNT);
    if (pool)
    {
        for (i = 0; i < SET_COUNT; ++i)
        {
            layouts[i] = layout;
            counts[i] = VARIABLE_DESCRIPTORS;
            sets[i] = VK_NULL_HANDLE;
        }
        variable_info.descriptorSetCount = SET_COUNT;
        variable_info.pDescriptorCounts = counts;
        set_info.pNext = &variable_info;
        set_info.descriptorPool = pool;
        set_info.descriptorSetCount = SET_COUNT;
        set_info.pSetLayouts = layouts;
        before = ProcessCommit();
        vr = pvkAllocateDescriptorSets(device, &set_info, sets);
        after = ProcessCommit();
        ok(vr == VK_SUCCESS, "vkAllocateDescriptorSets %d\n", vr);
        for (i = 0; i < SET_COUNT; ++i)
            ok(sets[i] != VK_NULL_HANDLE, "set %u not allocated\n", i);
        ok(after < before + COMMIT_LIMIT, "%u sets of %u of %u descriptors committed %lu KB\n",
           SET_COUNT, VARIABLE_DESCRIPTORS, max_descriptors, (ULONG)((after - before) / 1024));
    }

    if (pool) pvkDestroyDescriptorPool(device, pool, NULL);
    if (layout) pvkDestroyDescriptorSetLayout(device, layout, NULL);
    pvkDestroyDevice(device, NULL);
}

static BOOL LimitProcessCommit(SIZE_T limit)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION info = {0};
    HANDLE job;

    job = CreateJobObjectW(NULL, NULL);
    ok(job != NULL, "CreateJobObject %lu\n", GetLastError());
    if (!job)
        return FALSE;
    info.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_PROCESS_MEMORY;
    info.ProcessMemoryLimit = limit;
    if (!SetInformationJobObject(job, JobObjectExtendedLimitInformation, &info, sizeof(info)))
    {
        skip("No job memory limit: %lu\n", GetLastError());
        return FALSE;
    }
    ok(AssignProcessToJobObject(job, GetCurrentProcess()), "AssignProcessToJobObject %lu\n", GetLastError());
    return TRUE;
}

static void TestOutOfMemory(VkPhysicalDevice physical, const char *name, UINT max_descriptors)
{
    VkDescriptorSetAllocateInfo set_info = { VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO };
    VkDescriptorSetLayout layouts[2];
    VkDescriptorSet sets[2];
    VkDescriptorPool pool = VK_NULL_HANDLE;
    VkDescriptorSetLayout layout = VK_NULL_HANDLE;
    VkDevice device;
    VkResult vr;

    if (max_descriptors < LAYOUT_MAX_DESCRIPTORS)
    {
        skip("%s: only %u sampled images per set\n", name, max_descriptors);
        return;
    }
    if (max_pool_descriptors < LAYOUT_MAX_DESCRIPTORS * 2)
    {
        skip("%s: only %u descriptors in all pools\n", name, max_pool_descriptors);
        return;
    }
    device = CreateDevice(physical, name, FALSE);
    if (!device)
        return;
    layout = CreateLayout(device, name, LAYOUT_MAX_DESCRIPTORS, FALSE);
    if (layout)
        pool = CreatePool(device, 2, LAYOUT_MAX_DESCRIPTORS * 2);
    if (pool && LimitProcessCommit(ProcessCommit() + JOB_HEADROOM))
    {
        layouts[0] = layouts[1] = layout;
        sets[0] = sets[1] = (VkDescriptorSet)(ULONG_PTR)0xdeadbeef;
        set_info.descriptorPool = pool;
        set_info.descriptorSetCount = 2;
        set_info.pSetLayouts = layouts;
        vr = pvkAllocateDescriptorSets(device, &set_info, sets);
        if (vr == VK_SUCCESS)
        {
            ok(sets[0] != VK_NULL_HANDLE && sets[0] != (VkDescriptorSet)(ULONG_PTR)0xdeadbeef, "set 0 not allocated\n");
            ok(sets[1] != VK_NULL_HANDLE && sets[1] != (VkDescriptorSet)(ULONG_PTR)0xdeadbeef, "set 1 not allocated\n");
        }
        else
        {
            ok(vr == VK_ERROR_OUT_OF_HOST_MEMORY || vr == VK_ERROR_OUT_OF_DEVICE_MEMORY
               || vr == VK_ERROR_OUT_OF_POOL_MEMORY || vr == VK_ERROR_FRAGMENTED_POOL,
               "%u descriptors over a %u KB limit: vkAllocateDescriptorSets %d\n",
               LAYOUT_MAX_DESCRIPTORS, JOB_HEADROOM / 1024, vr);
            ok(sets[0] == VK_NULL_HANDLE, "set 0 %#I64x\n", (ULONGLONG)sets[0]);
            ok(sets[1] == VK_NULL_HANDLE, "set 1 %#I64x\n", (ULONGLONG)sets[1]);
        }
        trace("%s: vkAllocateDescriptorSets %d\n", name, vr);
    }

    if (pool) pvkDestroyDescriptorPool(device, pool, NULL);
    if (layout) pvkDestroyDescriptorSetLayout(device, layout, NULL);
    pvkDestroyDevice(device, NULL);
}

static void ForEachDevice(DEVICE_TEST test)
{
    VkPhysicalDeviceDescriptorIndexingProperties indexing_props = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_DESCRIPTOR_INDEXING_PROPERTIES };
    VkPhysicalDeviceProperties2 props = { VK_STRUCTURE_TYPE_PHYSICAL_DEVICE_PROPERTIES_2, &indexing_props };
    VkApplicationInfo app = { VK_STRUCTURE_TYPE_APPLICATION_INFO };
    VkInstanceCreateInfo instance_info = { VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO };
    VkPhysicalDevice physical[8];
    VkInstance instance;
    uint32_t count = ARRAYSIZE(physical), i;
    HMODULE vulkan;
    VkResult vr;

    vulkan = LoadLibraryA("vulkan-1.dll");
    if (!vulkan)
    {
        skip("No Vulkan loader\n");
        return;
    }
#define X(name) p##name = (PFN_##name)GetProcAddress(vulkan, #name); ok(p##name != NULL, "no %s\n", #name); if (!p##name) return;
    VK_FUNCS
#undef X

    app.apiVersion = VK_API_VERSION_1_2;
    instance_info.pApplicationInfo = &app;
    vr = pvkCreateInstance(&instance_info, NULL, &instance);
    if (vr != VK_SUCCESS)
    {
        skip("vkCreateInstance %d\n", vr);
        return;
    }
    vr = pvkEnumeratePhysicalDevices(instance, &count, physical);
    ok(vr == VK_SUCCESS || vr == VK_INCOMPLETE, "vkEnumeratePhysicalDevices %d\n", vr);
    if (vr < 0)
        count = 0;
    if (!count)
        skip("No Vulkan device\n");
    for (i = 0; i < count; ++i)
    {
        pvkGetPhysicalDeviceProperties2(physical[i], &props);
        max_pool_descriptors = indexing_props.maxUpdateAfterBindDescriptorsInAllPools;
        test(physical[i], props.properties.deviceName,
             min(LAYOUT_MAX_DESCRIPTORS, indexing_props.maxDescriptorSetUpdateAfterBindSampledImages));
    }
    pvkDestroyInstance(instance, NULL);
}

START_TEST(descriptor_variable_count)
{
    ForEachDevice(TestVariableCount);
}

START_TEST(descriptor_set_out_of_memory)
{
    ForEachDevice(TestOutOfMemory);
}
