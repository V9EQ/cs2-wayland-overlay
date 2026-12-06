#include <vulkan/vk_layer.h>
#include <vulkan/vulkan_wayland.h>

#include <cstring>
#include <mutex>
#include <new>

namespace waygate { void prepare_wayland_wsi(); }

namespace {

// This layer participates in the instance chain only. There is no device,
// swapchain, rendering, or per-present entry point in this layer.
struct Instance {
    VkInstance handle = VK_NULL_HANDLE;
    PFN_vkGetInstanceProcAddr next = nullptr;
    PFN_GetPhysicalDeviceProcAddr next_physical = nullptr;
    Instance* link = nullptr;
};

std::mutex instance_mutex;
Instance* instances = nullptr;

Instance dispatch(VkInstance handle) {
    std::lock_guard<std::mutex> lock(instance_mutex);
    for (auto* entry = instances; entry; entry = entry->link)
        if (entry->handle == handle) return *entry;
    return {};
}

VkLayerInstanceCreateInfo* loader_link(const VkInstanceCreateInfo* info) {
    for (auto* it = static_cast<const VkBaseInStructure*>(info->pNext); it; it = it->pNext) {
        if (it->sType != VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO) continue;
        auto* link = reinterpret_cast<const VkLayerInstanceCreateInfo*>(it);
        if (link->function == VK_LAYER_LINK_INFO) return const_cast<VkLayerInstanceCreateInfo*>(link);
    }
    return nullptr;
}

VKAPI_ATTR VkResult VKAPI_CALL create_instance(const VkInstanceCreateInfo* info,
                                               const VkAllocationCallbacks* allocator, VkInstance* result) {
    auto* chain = loader_link(info);
    if (!chain || !chain->u.pLayerInfo) return VK_ERROR_INITIALIZATION_FAILED;
    const auto* next = chain->u.pLayerInfo;
    const auto create = reinterpret_cast<PFN_vkCreateInstance>(next->pfnNextGetInstanceProcAddr(nullptr, "vkCreateInstance"));
    if (!create) return VK_ERROR_INITIALIZATION_FAILED;
    auto* entry = new (std::nothrow) Instance{};
    if (!entry) return VK_ERROR_OUT_OF_HOST_MEMORY;
    entry->next = next->pfnNextGetInstanceProcAddr;
    entry->next_physical = next->pfnNextGetPhysicalDeviceProcAddr;
    chain->u.pLayerInfo = next->pNext;
    const auto status = create(info, allocator, result);
    if (status != VK_SUCCESS) { delete entry; return status; }
    entry->handle = *result;
    std::lock_guard<std::mutex> lock(instance_mutex);
    entry->link = instances;
    instances = entry;
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL destroy_instance(VkInstance instance, const VkAllocationCallbacks* allocator) {
    if (instance == VK_NULL_HANDLE) return;
    const auto state = dispatch(instance);
    if (!state.next) return;
    const auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(state.next(instance, "vkDestroyInstance"));
    if (destroy) destroy(instance, allocator);
    std::lock_guard<std::mutex> lock(instance_mutex);
    for (auto** entry = &instances; *entry; entry = &(*entry)->link) {
        if ((*entry)->handle == instance) {
            auto* removed = *entry;
            *entry = removed->link;
            delete removed;
            return;
        }
    }
}

VKAPI_ATTR VkResult VKAPI_CALL create_wayland_surface(VkInstance instance, const VkWaylandSurfaceCreateInfoKHR* info,
                                                     const VkAllocationCallbacks* allocator, VkSurfaceKHR* surface) {
    const auto state = dispatch(instance);
    if (!state.next) return VK_ERROR_INITIALIZATION_FAILED;
    const auto create = reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(state.next(instance, "vkCreateWaylandSurfaceKHR"));
    if (!create) return VK_ERROR_EXTENSION_NOT_PRESENT;
    if (info && info->display && info->surface) waygate::prepare_wayland_wsi();
    return create(instance, info, allocator, surface);
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL get_instance_proc(VkInstance instance, const char* name) {
    if (!name) return nullptr;
    if (std::strcmp(name, "vkGetInstanceProcAddr") == 0) return reinterpret_cast<PFN_vkVoidFunction>(get_instance_proc);
    if (std::strcmp(name, "vkCreateInstance") == 0) return reinterpret_cast<PFN_vkVoidFunction>(create_instance);
    if (!instance) return nullptr;
    const auto state = dispatch(instance);
    if (!state.next) return nullptr;
    if (std::strcmp(name, "vkDestroyInstance") == 0) return reinterpret_cast<PFN_vkVoidFunction>(destroy_instance);
    const auto next = state.next(instance, name);
    if (next && std::strcmp(name, "vkCreateWaylandSurfaceKHR") == 0)
        return reinterpret_cast<PFN_vkVoidFunction>(create_wayland_surface);
    return next;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL get_physical_proc(VkInstance instance, const char* name) {
    const auto state = dispatch(instance);
    return state.next_physical ? state.next_physical(instance, name) : nullptr;
}

} // namespace

extern "C" __attribute__((visibility("default"))) VKAPI_ATTR VkResult VKAPI_CALL
vkNegotiateLoaderLayerInterfaceVersion(VkNegotiateLayerInterface* version) {
    if (!version || version->sType != LAYER_NEGOTIATE_INTERFACE_STRUCT || version->loaderLayerInterfaceVersion < 2)
        return VK_ERROR_INITIALIZATION_FAILED;
    version->loaderLayerInterfaceVersion = 2;
    version->pfnGetInstanceProcAddr = get_instance_proc;
    version->pfnGetDeviceProcAddr = nullptr;
    version->pfnGetPhysicalDeviceProcAddr = get_physical_proc;
    return VK_SUCCESS;
}
