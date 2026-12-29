// Whether Blood's renderer will find what it needs here: the same questions, in the same order, as `vk_load_global`,
// `vk_create_instance` and `vk_pick_physical_device` in android/host/vulkan_android.c, but for the window's surface.
// Without it Blood's host only writes a line in the log, and its window stays black.
#pragma once
#include <dlfcn.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#define VK_NO_PROTOTYPES
#include <vulkan/vulkan.h>

#ifndef VULKAN_SURFACE
#define VULKAN_SURFACE "VK_KHR_android_surface"
#define VULKAN_LIBRARY "libvulkan.so"
#endif

static bool vulkan_names(const VkExtensionProperties *all, uint32_t n, const char *name) {
    for (uint32_t i = 0; i < n; i++) if (!strncmp(all[i].extensionName, name, VK_MAX_EXTENSION_NAME_SIZE)) return true;
    return false;
}

static bool vulkan_device(VkPhysicalDevice d, PFN_vkGetPhysicalDeviceProperties properties, PFN_vkEnumerateDeviceExtensionProperties extensions, PFN_vkGetPhysicalDeviceQueueFamilyProperties families) {
    VkPhysicalDeviceProperties is;
    properties(d, &is);
    if (is.apiVersion < VK_API_VERSION_1_1) return false;
    uint32_t n = 0;
    if (extensions(d, NULL, &n, NULL) != VK_SUCCESS || !n) return false;
    VkExtensionProperties *all = calloc(n, sizeof *all);
    if (!all) return false;
    VkResult got = extensions(d, NULL, &n, all);
    bool fits = (got == VK_SUCCESS || got == VK_INCOMPLETE) && vulkan_names(all, n, "VK_KHR_swapchain");
    free(all);
    if (!fits) return false;
    n = 0;
    families(d, &n, NULL);
    VkQueueFamilyProperties *queues = calloc(n ? n : 1, sizeof *queues);
    if (!queues) return false;
    families(d, &n, queues);
    fits = false;
    for (uint32_t i = 0; i < n; i++) if (queues[i].queueCount && (queues[i].queueFlags & VK_QUEUE_GRAPHICS_BIT)) fits = true;
    free(queues);
    return fits;
}

static bool vulkan_instance(PFN_vkGetInstanceProcAddr find) {
    PFN_vkEnumerateInstanceVersion version = (PFN_vkEnumerateInstanceVersion)find(NULL, "vkEnumerateInstanceVersion");
    PFN_vkEnumerateInstanceExtensionProperties extensions = (PFN_vkEnumerateInstanceExtensionProperties)find(NULL, "vkEnumerateInstanceExtensionProperties");
    PFN_vkCreateInstance create = (PFN_vkCreateInstance)find(NULL, "vkCreateInstance");
    // Vulkan 1.0 has no such question.
    uint32_t v = 0, n = 0;
    if (!version || !extensions || !create || version(&v) != VK_SUCCESS || v < VK_API_VERSION_1_1) return false;
    if (extensions(NULL, &n, NULL) != VK_SUCCESS || !n) return false;
    VkExtensionProperties *all = calloc(n, sizeof *all);
    if (!all) return false;
    VkResult got = extensions(NULL, &n, all);
    bool fits = (got == VK_SUCCESS || got == VK_INCOMPLETE) && vulkan_names(all, n, "VK_KHR_surface") && vulkan_names(all, n, VULKAN_SURFACE);
    free(all);
    if (!fits) return false;
    const char *const wanted[] = {"VK_KHR_surface", VULKAN_SURFACE};
    const VkApplicationInfo app = {.sType = VK_STRUCTURE_TYPE_APPLICATION_INFO, .pApplicationName = "BitChord", .apiVersion = VK_API_VERSION_1_1};
    const VkInstanceCreateInfo info = {.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO, .pApplicationInfo = &app, .enabledExtensionCount = 2, .ppEnabledExtensionNames = wanted};
    VkInstance in = VK_NULL_HANDLE;
    if (create(&info, NULL, &in) != VK_SUCCESS) return false;
    PFN_vkDestroyInstance destroy = (PFN_vkDestroyInstance)find(in, "vkDestroyInstance");
    PFN_vkEnumeratePhysicalDevices devices = (PFN_vkEnumeratePhysicalDevices)find(in, "vkEnumeratePhysicalDevices");
    PFN_vkGetPhysicalDeviceProperties properties = (PFN_vkGetPhysicalDeviceProperties)find(in, "vkGetPhysicalDeviceProperties");
    PFN_vkEnumerateDeviceExtensionProperties theirs = (PFN_vkEnumerateDeviceExtensionProperties)find(in, "vkEnumerateDeviceExtensionProperties");
    PFN_vkGetPhysicalDeviceQueueFamilyProperties families = (PFN_vkGetPhysicalDeviceQueueFamilyProperties)find(in, "vkGetPhysicalDeviceQueueFamilyProperties");
    fits = false;
    VkPhysicalDevice some[8];
    n = 8;
    if (devices && properties && theirs && families) {
        got = devices(in, &n, some);
        if (got == VK_SUCCESS || got == VK_INCOMPLETE) for (uint32_t i = 0; i < n && !fits; i++) fits = vulkan_device(some[i], properties, theirs, families);
    }
    if (destroy) destroy(in, NULL);
    return fits;
}

static bool vulkan_fits(void) {
    // Not closed again: Blood loads the same one a moment later.
    void *lib = dlopen(VULKAN_LIBRARY, RTLD_NOW | RTLD_LOCAL);
    PFN_vkGetInstanceProcAddr find = lib ? (PFN_vkGetInstanceProcAddr)dlsym(lib, "vkGetInstanceProcAddr") : NULL;
    return find && vulkan_instance(find);
}
