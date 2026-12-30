/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Zero-SDK dynamic Vulkan 1.x loader probe for aos-wgpu Phase 2.
 * Zero Vulkan SDK headers required at compile or runtime.
 * Loads vulkan-1.dll (Windows) or libvulkan.so.1 (Linux/WSL2) dynamically.
 */

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if defined(_WIN32)
#  define WIN32_LEAN_AND_MEAN
#  include <windows.h>
typedef HMODULE aos_vk_lib_t;
static aos_vk_lib_t aos_vk_open(void) { return LoadLibraryA("vulkan-1.dll"); }
static void *aos_vk_sym(aos_vk_lib_t lib, const char *name) {
  return (void *)(uintptr_t)GetProcAddress(lib, name);
}
static void aos_vk_close(aos_vk_lib_t lib) {
  if (lib) FreeLibrary(lib);
}
#else
#  include <dlfcn.h>
typedef void *aos_vk_lib_t;
static aos_vk_lib_t aos_vk_open(void) { return dlopen("libvulkan.so.1", RTLD_LAZY | RTLD_LOCAL); }
static void *aos_vk_sym(aos_vk_lib_t lib, const char *name) { return dlsym(lib, name); }
static void aos_vk_close(aos_vk_lib_t lib) {
  if (lib) dlclose(lib);
}
#endif

typedef int32_t VkResult;
typedef void   *VkInstance;
typedef void   *VkPhysicalDevice;

#define VK_SUCCESS 0
#define VK_STRUCTURE_TYPE_APPLICATION_INFO       0
#define VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO   1
#define VK_API_VERSION_1_0 ((1u << 22) | (0u << 12) | 0u)

typedef struct VkApplicationInfo {
  int32_t     sType;
  const void *pNext;
  const char *pApplicationName;
  uint32_t    applicationVersion;
  const char *pEngineName;
  uint32_t    engineVersion;
  uint32_t    apiVersion;
} VkApplicationInfo;

typedef struct VkInstanceCreateInfo {
  int32_t                  sType;
  const void              *pNext;
  uint32_t                 flags;
  const VkApplicationInfo *pApplicationInfo;
  uint32_t                 enabledLayerCount;
  const char *const       *ppEnabledLayerNames;
  uint32_t                 enabledExtensionCount;
  const char *const       *ppEnabledExtensionNames;
} VkInstanceCreateInfo;

/* First 260 bytes match VkPhysicalDeviceProperties prefix (vendorID, deviceID, deviceType, deviceName). */
typedef struct VkPhysicalDevicePropertiesLite {
  uint32_t apiVersion;
  uint32_t driverVersion;
  uint32_t vendorID;
  uint32_t deviceID;
  uint32_t deviceType;
  char     deviceName[256];
  uint8_t  pad[1024]; /* headroom for limits/sparseProperties */
} VkPhysicalDevicePropertiesLite;

typedef void (*PFN_vkVoidFunction)(void);
typedef PFN_vkVoidFunction (*PFN_vkGetInstanceProcAddr)(VkInstance, const char *);
typedef VkResult (*PFN_vkCreateInstance)(const VkInstanceCreateInfo *, const void *, VkInstance *);
typedef void (*PFN_vkDestroyInstance)(VkInstance, const void *);
typedef VkResult (*PFN_vkEnumeratePhysicalDevices)(VkInstance, uint32_t *, VkPhysicalDevice *);
typedef void (*PFN_vkGetPhysicalDeviceProperties)(VkPhysicalDevice, VkPhysicalDevicePropertiesLite *);

int main(void) {
  aos_vk_lib_t lib = aos_vk_open();
  if (!lib) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-probe/v1\",\"vkLoaderFound\":false,"
           "\"deviceCount\":0,\"isNativeGpuVerified\":false}\n");
    return 0;
  }

  PFN_vkGetInstanceProcAddr get_ipa = NULL;
  {
    void *sym = aos_vk_sym(lib, "vkGetInstanceProcAddr");
    memcpy(&get_ipa, &sym, sizeof(get_ipa));
  }
  if (!get_ipa) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-probe/v1\",\"vkLoaderFound\":true,"
           "\"deviceCount\":0,\"error\":\"missing-vkGetInstanceProcAddr\",\"isNativeGpuVerified\":false}\n");
    aos_vk_close(lib);
    return 0;
  }

  PFN_vkCreateInstance create_inst = (PFN_vkCreateInstance)get_ipa(NULL, "vkCreateInstance");
  if (!create_inst) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-probe/v1\",\"vkLoaderFound\":true,"
           "\"deviceCount\":0,\"error\":\"missing-vkCreateInstance\",\"isNativeGpuVerified\":false}\n");
    aos_vk_close(lib);
    return 0;
  }

  VkApplicationInfo app = {
    .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
    .pNext = NULL,
    .pApplicationName = "aos-wgpu-probe",
    .applicationVersion = 1u,
    .pEngineName = "aos-wgpu",
    .engineVersion = 1u,
    .apiVersion = VK_API_VERSION_1_0
  };
  VkInstanceCreateInfo ci = {
    .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
    .pNext = NULL,
    .flags = 0u,
    .pApplicationInfo = &app,
    .enabledLayerCount = 0u,
    .ppEnabledLayerNames = NULL,
    .enabledExtensionCount = 0u,
    .ppEnabledExtensionNames = NULL
  };

  VkInstance inst = NULL;
  VkResult rc = create_inst(&ci, NULL, &inst);
  if (rc != VK_SUCCESS || !inst) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-probe/v1\",\"vkLoaderFound\":true,"
           "\"vkCreateInstance\":%d,\"deviceCount\":0,\"isNativeGpuVerified\":false}\n", rc);
    aos_vk_close(lib);
    return 0;
  }

  PFN_vkEnumeratePhysicalDevices enum_devs =
      (PFN_vkEnumeratePhysicalDevices)get_ipa(inst, "vkEnumeratePhysicalDevices");
  PFN_vkGetPhysicalDeviceProperties get_props =
      (PFN_vkGetPhysicalDeviceProperties)get_ipa(inst, "vkGetPhysicalDeviceProperties");
  PFN_vkDestroyInstance destroy_inst =
      (PFN_vkDestroyInstance)get_ipa(inst, "vkDestroyInstance");

  uint32_t count = 0u;
  VkPhysicalDevice devs[8] = {0};
  char first_name[256] = "";
  uint32_t api_major = 0u, api_minor = 0u, api_patch = 0u;
  uint32_t vendor_id = 0u, device_id = 0u;

  if (enum_devs && enum_devs(inst, &count, NULL) == VK_SUCCESS && count > 0u) {
    uint32_t cap = count > 8u ? 8u : count;
    if (enum_devs(inst, &cap, devs) == VK_SUCCESS && get_props && cap > 0u) {
      VkPhysicalDevicePropertiesLite props;
      memset(&props, 0, sizeof(props));
      get_props(devs[0], &props);
      memcpy(first_name, props.deviceName, sizeof(first_name) - 1u);
      api_major = (props.apiVersion >> 22u) & 0x7Fu;
      api_minor = (props.apiVersion >> 12u) & 0x3FFu;
      api_patch = props.apiVersion & 0xFFFu;
      vendor_id = props.vendorID;
      device_id = props.deviceID;
    }
  }

  if (destroy_inst) destroy_inst(inst, NULL);
  aos_vk_close(lib);

  printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-probe/v1\",\"vkLoaderFound\":true,"
         "\"deviceCount\":%u,\"deviceName\":\"%s\",\"vkApi\":\"%u.%u.%u\","
         "\"vendorId\":\"0x%04X\",\"deviceId\":\"0x%04X\",\"isNativeGpuVerified\":false}\n",
         count, first_name, api_major, api_minor, api_patch, vendor_id, device_id);
  return 0;
}
