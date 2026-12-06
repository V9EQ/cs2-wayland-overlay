#include <vulkan/vk_layer.h>
#include <vulkan/vulkan_wayland.h>

#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>

#define CHECK(expr) do { if (!(expr)) { std::fprintf(stderr, "line %d: %s\n", __LINE__, #expr); std::exit(1); } } while (false)

namespace {

int creations = 0, destructions = 0, wayland_creations = 0;
int instance_tokens[2];
VkLayerInstanceLink tail{};

VKAPI_ATTR VkResult VKAPI_CALL next_create(const VkInstanceCreateInfo* info, const VkAllocationCallbacks*, VkInstance* instance) {
    const auto* chain = static_cast<const VkLayerInstanceCreateInfo*>(info->pNext);
    CHECK(chain->u.pLayerInfo == &tail);
    CHECK(creations < 2);
    *instance = reinterpret_cast<VkInstance>(&instance_tokens[creations++]);
    return VK_SUCCESS;
}

VKAPI_ATTR void VKAPI_CALL next_destroy(VkInstance instance, const VkAllocationCallbacks*) {
    CHECK(instance == reinterpret_cast<VkInstance>(&instance_tokens[destructions++]));
}

VKAPI_ATTR VkResult VKAPI_CALL next_wayland(VkInstance instance, const VkWaylandSurfaceCreateInfoKHR* info,
                                           const VkAllocationCallbacks*, VkSurfaceKHR*) {
    CHECK(instance == reinterpret_cast<VkInstance>(&instance_tokens[1]));
    CHECK(info && info->display && info->surface);
    ++wayland_creations;
    return VK_ERROR_SURFACE_LOST_KHR;
}

VKAPI_ATTR PFN_vkVoidFunction VKAPI_CALL next_gipa(VkInstance instance, const char* name) {
    if (!std::strcmp(name, "vkCreateInstance")) return reinterpret_cast<PFN_vkVoidFunction>(next_create);
    if (!std::strcmp(name, "vkDestroyInstance")) return reinterpret_cast<PFN_vkVoidFunction>(next_destroy);
    if (!std::strcmp(name, "vkCreateWaylandSurfaceKHR") && instance == reinterpret_cast<VkInstance>(&instance_tokens[1]))
        return reinterpret_cast<PFN_vkVoidFunction>(next_wayland);
    return nullptr;
}

} // namespace

int main(int argc, char** argv) {
    CHECK(argc == 2);
    void* library = dlopen(argv[1], RTLD_NOW | RTLD_LOCAL);
    if (!library) std::fprintf(stderr, "%s\n", dlerror());
    CHECK(library);
    auto negotiate = reinterpret_cast<PFN_vkNegotiateLoaderLayerInterfaceVersion>(
        dlsym(library, "vkNegotiateLoaderLayerInterfaceVersion"));
    CHECK(negotiate);
    VkNegotiateLayerInterface iface{};
    iface.sType = LAYER_NEGOTIATE_INTERFACE_STRUCT;
    iface.loaderLayerInterfaceVersion = 2;
    CHECK(negotiate(&iface) == VK_SUCCESS);
    CHECK(iface.pfnGetDeviceProcAddr == nullptr);
    const auto gipa = iface.pfnGetInstanceProcAddr;
    CHECK(gipa);
    const auto create = reinterpret_cast<PFN_vkCreateInstance>(gipa(nullptr, "vkCreateInstance"));
    CHECK(create);
    VkLayerInstanceLink link{&tail, next_gipa, nullptr};
    VkLayerInstanceCreateInfo chain{};
    chain.sType = VK_STRUCTURE_TYPE_LOADER_INSTANCE_CREATE_INFO;
    chain.function = VK_LAYER_LINK_INFO;
    VkInstanceCreateInfo info{};
    info.sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO;
    info.pNext = &chain;
    VkInstance instances[2]{};
    for (auto& instance : instances) {
        chain.u.pLayerInfo = &link;
        CHECK(create(&info, nullptr, &instance) == VK_SUCCESS);
    }
    CHECK(gipa(instances[0], "vkCreateWaylandSurfaceKHR") == nullptr);
    const auto wayland = reinterpret_cast<PFN_vkCreateWaylandSurfaceKHR>(gipa(instances[1], "vkCreateWaylandSurfaceKHR"));
    CHECK(wayland);
    int token = 0;
    VkWaylandSurfaceCreateInfoKHR wsi{};
    wsi.sType = VK_STRUCTURE_TYPE_WAYLAND_SURFACE_CREATE_INFO_KHR;
    wsi.display = reinterpret_cast<wl_display*>(&token);
    wsi.surface = reinterpret_cast<wl_surface*>(&token);
    VkSurfaceKHR surface{};
    CHECK(wayland(instances[1], &wsi, nullptr, &surface) == VK_ERROR_SURFACE_LOST_KHR);
    CHECK(wayland_creations == 1);
    for (const auto instance : instances) {
        const auto destroy = reinterpret_cast<PFN_vkDestroyInstance>(gipa(instance, "vkDestroyInstance"));
        CHECK(destroy);
        destroy(instance, nullptr);
        CHECK(gipa(instance, "vkDestroyInstance") == nullptr);
    }
    CHECK(creations == 2 && destructions == 2);
    dlclose(library);
}
