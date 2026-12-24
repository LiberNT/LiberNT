#!/usr/bin/env python3
#
# PROJECT:     ReactOS Vulkan loader
# LICENSE:     GPL-2.0-or-later (https://spdx.org/licenses/GPL-2.0-or-later)
# PURPOSE:     Generate the vulkan-1 export spec and dispatch trampolines
# COPYRIGHT:   Copyright 2026 Ahmed ARIF <arif.ing@outlook.com>
#

import pathlib
import re
import sys

GLOBAL = {
    "vkCreateInstance", "vkEnumerateInstanceExtensionProperties", "vkEnumerateInstanceLayerProperties",
    "vkEnumerateInstanceVersion",
}
SPECIAL = GLOBAL | {
    "vkDestroyInstance", "vkGetInstanceProcAddr", "vkGetDeviceProcAddr", "vkCreateDevice", "vkDestroyDevice",
    "vkGetDeviceQueue", "vkGetDeviceQueue2", "vkAllocateCommandBuffers", "vkEnumerateDeviceLayerProperties",
    "vkEnumerateDeviceExtensionProperties",
}
TERMINATORS = {
    "vkDestroyInstance", "vkEnumeratePhysicalDevices", "vkEnumeratePhysicalDeviceGroups", "vkCreateDevice",
    "vkEnumerateDeviceExtensionProperties", "vkEnumerateDeviceLayerProperties",
    "vkDestroySurfaceKHR", "vkCreateWin32SurfaceKHR", "vkCreateDisplayPlaneSurfaceKHR", "vkCreateHeadlessSurfaceEXT",
    "vkGetPhysicalDeviceSurfaceCapabilities2KHR", "vkGetPhysicalDeviceSurfaceFormats2KHR",
    "vkGetPhysicalDeviceSurfacePresentModes2EXT",
    "vkCreateDebugReportCallbackEXT", "vkDestroyDebugReportCallbackEXT", "vkDebugReportMessageEXT",
    "vkCreateDebugUtilsMessengerEXT", "vkDestroyDebugUtilsMessengerEXT", "vkSubmitDebugUtilsMessageEXT",
    "vkGetPhysicalDeviceFeatures2", "vkGetPhysicalDeviceProperties2", "vkGetPhysicalDeviceFormatProperties2",
    "vkGetPhysicalDeviceImageFormatProperties2", "vkGetPhysicalDeviceQueueFamilyProperties2",
    "vkGetPhysicalDeviceMemoryProperties2", "vkGetPhysicalDeviceSparseImageFormatProperties2",
    "vkGetPhysicalDeviceExternalBufferProperties", "vkGetPhysicalDeviceExternalSemaphoreProperties",
    "vkGetPhysicalDeviceExternalFenceProperties", "vkGetPhysicalDeviceToolProperties",
}
EXTENSIONS = {
    "VK_KHR_surface": [
        "vkDestroySurfaceKHR", "vkGetPhysicalDeviceSurfaceSupportKHR", "vkGetPhysicalDeviceSurfaceCapabilitiesKHR",
        "vkGetPhysicalDeviceSurfaceFormatsKHR", "vkGetPhysicalDeviceSurfacePresentModesKHR",
        "vkGetDeviceGroupPresentCapabilitiesKHR", "vkGetDeviceGroupSurfacePresentModesKHR",
        "vkGetPhysicalDevicePresentRectanglesKHR", "vkGetPhysicalDeviceSurfaceCapabilities2KHR",
        "vkGetPhysicalDeviceSurfaceFormats2KHR"],
    "VK_KHR_win32_surface": ["vkCreateWin32SurfaceKHR", "vkGetPhysicalDeviceWin32PresentationSupportKHR"],
    "VK_KHR_display": [
        "vkGetPhysicalDeviceDisplayPropertiesKHR", "vkGetPhysicalDeviceDisplayPlanePropertiesKHR",
        "vkGetDisplayPlaneSupportedDisplaysKHR", "vkGetDisplayModePropertiesKHR", "vkCreateDisplayModeKHR",
        "vkGetDisplayPlaneCapabilitiesKHR", "vkCreateDisplayPlaneSurfaceKHR"],
    "VK_KHR_get_display_properties2": [
        "vkGetPhysicalDeviceDisplayProperties2KHR", "vkGetPhysicalDeviceDisplayPlaneProperties2KHR",
        "vkGetDisplayModeProperties2KHR", "vkGetDisplayPlaneCapabilities2KHR"],
    "VK_KHR_get_physical_device_properties2": [
        "vkGetPhysicalDeviceFeatures2KHR", "vkGetPhysicalDeviceProperties2KHR", "vkGetPhysicalDeviceFormatProperties2KHR",
        "vkGetPhysicalDeviceImageFormatProperties2KHR", "vkGetPhysicalDeviceQueueFamilyProperties2KHR",
        "vkGetPhysicalDeviceMemoryProperties2KHR", "vkGetPhysicalDeviceSparseImageFormatProperties2KHR"],
    "VK_KHR_device_group_creation": ["vkEnumeratePhysicalDeviceGroupsKHR"],
    "VK_KHR_external_memory_capabilities": ["vkGetPhysicalDeviceExternalBufferPropertiesKHR"],
    "VK_KHR_external_semaphore_capabilities": ["vkGetPhysicalDeviceExternalSemaphorePropertiesKHR"],
    "VK_KHR_external_fence_capabilities": ["vkGetPhysicalDeviceExternalFencePropertiesKHR"],
    "VK_NV_external_memory_capabilities": ["vkGetPhysicalDeviceExternalImageFormatPropertiesNV"],
    "VK_EXT_direct_mode_display": ["vkReleaseDisplayEXT"],
    "VK_EXT_acquire_drm_display": ["vkAcquireDrmDisplayEXT", "vkGetDrmDisplayEXT"],
    "VK_EXT_display_surface_counter": ["vkGetPhysicalDeviceSurfaceCapabilities2EXT"],
    "VK_EXT_headless_surface": ["vkCreateHeadlessSurfaceEXT"],
    "VK_EXT_debug_report": [
        "vkCreateDebugReportCallbackEXT", "vkDestroyDebugReportCallbackEXT", "vkDebugReportMessageEXT"],
    "VK_EXT_debug_utils": [
        "vkSetDebugUtilsObjectNameEXT", "vkSetDebugUtilsObjectTagEXT", "vkQueueBeginDebugUtilsLabelEXT",
        "vkQueueEndDebugUtilsLabelEXT", "vkQueueInsertDebugUtilsLabelEXT", "vkCmdBeginDebugUtilsLabelEXT",
        "vkCmdEndDebugUtilsLabelEXT", "vkCmdInsertDebugUtilsLabelEXT", "vkCreateDebugUtilsMessengerEXT",
        "vkDestroyDebugUtilsMessengerEXT", "vkSubmitDebugUtilsMessageEXT"],
    "VK_KHR_get_surface_capabilities2": [],
    "VK_KHR_surface_protected_capabilities": [],
    "VK_KHR_surface_maintenance1": [],
    "VK_KHR_portability_enumeration": [],
    "VK_EXT_validation_flags": [],
    "VK_EXT_swapchain_colorspace": [],
    "VK_EXT_validation_features": [],
    "VK_EXT_surface_maintenance1": [],
    "VK_GOOGLE_surfaceless_query": [],
    "VK_LUNARG_direct_driver_loading": [],
    "VK_EXT_layer_settings": [],
}
DEVICE_TERMINATORS = [
    "vkCreateSwapchainKHR", "vkCreateSharedSwapchainsKHR", "vkGetDeviceGroupSurfacePresentModesKHR",
    "vkGetDeviceGroupSurfacePresentModes2EXT", "vkDebugMarkerSetObjectTagEXT", "vkDebugMarkerSetObjectNameEXT",
    "vkSetDebugUtilsObjectNameEXT", "vkSetDebugUtilsObjectTagEXT", "vkQueueBeginDebugUtilsLabelEXT",
    "vkQueueEndDebugUtilsLabelEXT", "vkQueueInsertDebugUtilsLabelEXT", "vkCmdBeginDebugUtilsLabelEXT",
    "vkCmdEndDebugUtilsLabelEXT", "vkCmdInsertDebugUtilsLabelEXT",
]
INSTANCE_HANDLES = {"VkInstance", "VkPhysicalDevice"}
DEVICE_HANDLES = {"VkDevice", "VkQueue", "VkCommandBuffer", "VkExternalComputeQueueNV"}
FAILURES = {"VkResult": "VK_ERROR_EXTENSION_NOT_PRESENT", "VkBool32": "VK_FALSE", "VkDeviceSize": "0"}


def read_exports(spec_path):
    exports = []
    for line in spec_path.read_text().splitlines():
        m = re.match(r"@\s+stdcall\s+(vk\w+)\(([^)]*)\)", line)
        if m:
            exports.append((m.group(1), m.group(2).split()))
            continue
        m = re.match(r"@\s+stub\s+(vk\w+)", line)
        if m:
            exports.append((m.group(1), None))
    return exports


def spec_args(params, handles):
    args = []
    for t, _, a in params:
        base = t.replace("const", "").replace("struct", "").strip()
        if "*" in t or a or base in INSTANCE_HANDLES or base in DEVICE_HANDLES:
            args.append("ptr")
        elif base in ("uint64_t", "int64_t", "VkDeviceSize", "VkDeviceAddress") or base in handles:
            args.append("int64")
        elif base == "float":
            args.append("float")
        elif base == "double":
            args.append("double")
        else:
            args.append("long")
    return args


def read_prototypes(headers):
    protos = {}
    pattern = re.compile(r"VKAPI_ATTR\s+([\w\s\*]+?)\s+VKAPI_CALL\s+(vk\w+)\s*\(([^;]*?)\)\s*;", re.S)
    for header in headers:
        for m in pattern.finditer(header.read_text()):
            params = []
            body = " ".join(m.group(3).split())
            if body and body != "void":
                for p in body.split(","):
                    p = p.strip()
                    nm = re.match(r"(.*?)(\w+)\s*(\[[^\]]*\])?$", p)
                    params.append((nm.group(1).strip(), nm.group(2), nm.group(3) or ""))
            protos[m.group(2)] = (" ".join(m.group(1).split()), params)
    return protos


def main():
    spec_in, core_h, win32_h, out_dir = map(pathlib.Path, sys.argv[1:5])
    exports = read_exports(spec_in)
    protos = read_prototypes([core_h, win32_h])
    handles = set(re.findall(r"VK_DEFINE_NON_DISPATCHABLE_HANDLE\((\w+)\)", core_h.read_text()))
    stubs = [name for name, args in exports if args is None and name not in protos]
    exports = [(name, args if args is not None else spec_args(protos[name][1], handles))
               for name, args in exports if name not in stubs]
    missing = [name for name, _ in exports if name not in protos]
    if missing:
        sys.exit("no prototype for: " + ", ".join(missing))

    spec = ["@ stdcall %s(%s)" % (name, " ".join(args)) for name, args in exports]
    spec += ["@ stub %s" % name for name in stubs]
    (out_dir / "vulkan-1.spec").write_text("\n".join(spec) + "\n")

    exported = {name for name, _ in exports}
    extension_of = {name: index for index, names in enumerate(EXTENSIONS.values()) for name in names}
    inst, dev = [], []
    for name in sorted(protos):
        if name in GLOBAL or name == "vkGetInstanceProcAddr":
            continue
        first = protos[name][1][0][0] if protos[name][1] else ""
        if first in INSTANCE_HANDLES:
            inst.append(name)
        elif first in DEVICE_HANDLES:
            dev.append(name)
        elif name in exported:
            sys.exit("unclassified export: " + name)

    def alias(name, names):
        core = re.sub(r"(KHR|EXT)$", "", name)
        if core != name and core in names:
            return core
        return next((name + suffix for suffix in ("KHR", "EXT") if name + suffix in names), name)

    h = ["#pragma once", "", "enum vk_instance_function", "{"]
    h += ["    VKI_%s," % n for n in inst] + ["    VKI_COUNT", "};", "", "enum vk_device_function", "{"]
    h += ["    VKD_%s," % n for n in dev] + ["    VKD_COUNT", "};", "", "enum vk_instance_extension", "{"]
    h += ["    VKE_%s," % n[3:] for n in EXTENSIONS] + ["    VKE_COUNT,", "    VKE_NONE = VKE_COUNT", "};", ""]
    h += ["extern const struct vk_function vk_instance_functions[VKI_COUNT];",
          "extern const struct vk_function vk_device_functions[VKD_COUNT];",
          "extern const char *const vk_instance_extensions[VKE_COUNT];", ""]

    def declaration(prefix, name, storage=""):
        ret, params = protos[name]
        return "%sVKAPI_ATTR %s VKAPI_CALL %s%s(%s)" % (storage, ret, prefix, name, ", ".join("%s %s%s" % p for p in params))

    h += [declaration("terminator_", n) + ";" for n in sorted(TERMINATORS) + DEVICE_TERMINATORS] + [""]
    (out_dir / "loader_gen.h").write_text("\n".join(h))

    c = ['#include "vulkan_private.h"', ""]
    for name in inst + dev:
        if name in SPECIAL:
            continue
        ret, params = protos[name]
        args = ", ".join(n for _, n, _ in params)
        table, index = ("vk_instance_table", "VKI_") if name in inst else ("vk_device_table", "VKD_")
        call = "((PFN_%s)%s(%s)->Functions[%s%s])(%s);" % (name, table, params[0][1], index, name, args)
        c += [declaration("", name) if name in exported else declaration("trampoline_", name, "static "), "{"]
        c += ["    %s%s" % ("" if ret == "void" else "return ", call), "}", ""]

    def terminator(name):
        core = alias(name, TERMINATORS)
        return name if name in TERMINATORS else core if core in TERMINATORS else None

    for name in inst:
        if terminator(name) or name in SPECIAL:
            continue
        ret, params = protos[name]
        if params[0][0] != "VkPhysicalDevice":
            sys.exit("no terminator for: " + name)
        args = ["Object->Handle"]
        for t, n, _ in params[1:]:
            args.append("vk_driver_surface(Object->Driver, %s)" % n if t == "VkSurfaceKHR" else n)
        c += [declaration("terminator_", name, "static "), "{"]
        c += ["    struct vk_physical_device *Object = vk_physical_device(%s);" % params[0][1]]
        c += ["    PFN_%s Function = (PFN_%s)Object->Driver->Functions[VKI_%s];" % (name, name, name), ""]
        if ret == "void":
            c += ["    if (Function)", "        Function(%s);" % ", ".join(args)]
        else:
            c += ["    return Function ? Function(%s) : %s;" % (", ".join(args), FAILURES[ret])]
        c += ["}", ""]

    def rows(names, kind, end):
        for name in names:
            extension = list(EXTENSIONS)[extension_of[name]][3:] if name in extension_of else "NONE"
            other = alias(name, names) if kind == "VKI_" else name
            yield '    { "%s", (PFN_vkVoidFunction)%s%s, %s, %s%s, VKE_%s },' % (
                name, "" if name in exported else "trampoline_", name, end(name), kind, other, extension)

    def instance_end(name):
        end = terminator(name)
        return "NULL" if name in SPECIAL and not end else "(PFN_vkVoidFunction)terminator_%s" % (end or name)

    def device_end(name):
        return "(PFN_vkVoidFunction)terminator_%s" % name if name in DEVICE_TERMINATORS else "NULL"

    c += ["const struct vk_function vk_instance_functions[VKI_COUNT] =", "{"] + list(rows(inst, "VKI_", instance_end)) + ["};", ""]
    c += ["const struct vk_function vk_device_functions[VKD_COUNT] =", "{"] + list(rows(dev, "VKD_", device_end)) + ["};", ""]
    c += ["const char *const vk_instance_extensions[VKE_COUNT] =", "{"]
    c += ['    "%s",' % n for n in EXTENSIONS] + ["};", ""]
    (out_dir / "loader_gen.c").write_text("\n".join(c))


if __name__ == "__main__":
    main()
