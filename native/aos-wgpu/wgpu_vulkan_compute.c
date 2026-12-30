/* SPDX-License-Identifier: BSD-3-Clause */
/*
 * Zero-SDK Vulkan 1.0 compute verification probe for aos-wgpu Phase 2b.
 * Pure strict ISO C11: zero Vulkan SDK headers, zero external shader compiler.
 *
 * Emits a minimal SPIR-V 1.0 compute shader in-memory that doubles float32[1024]
 * in-place (`buf.data[gid.x] = buf.data[gid.x] + buf.data[gid.x]`), dispatches
 * 16 workgroups x 64 threads on the real GPU, reads back, and asserts exact
 * IEEE-754 bit-for-bit equality for all 1024 elements.
 */

#include <math.h>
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

/* --- Minimal Vulkan 1.0 ABI types & constants (zero SDK headers) --- */

typedef int32_t  VkResult;
typedef uint32_t VkFlags;
typedef uint32_t VkBool32;
typedef uint64_t VkDeviceSize;

/* Dispatchable handles */
typedef void *VkInstance;
typedef void *VkPhysicalDevice;
typedef void *VkDevice;
typedef void *VkQueue;
typedef void *VkCommandBuffer;

/* Non-dispatchable handles (64-bit on both LP64 and LLP64) */
typedef uint64_t VkDeviceMemory;
typedef uint64_t VkBuffer;
typedef uint64_t VkShaderModule;
typedef uint64_t VkDescriptorSetLayout;
typedef uint64_t VkPipelineLayout;
typedef uint64_t VkPipelineCache;
typedef uint64_t VkPipeline;
typedef uint64_t VkDescriptorPool;
typedef uint64_t VkDescriptorSet;
typedef uint64_t VkCommandPool;
typedef uint64_t VkFence;
typedef uint64_t VkSemaphore;

#define VK_SUCCESS 0
#define VK_NULL_HANDLE 0u
#define VK_API_VERSION_1_0 ((1u << 22) | (0u << 12) | 0u)

#define VK_STRUCTURE_TYPE_APPLICATION_INFO               0
#define VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO           1
#define VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO       2
#define VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO             3
#define VK_STRUCTURE_TYPE_SUBMIT_INFO                    4
#define VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO           5
#define VK_STRUCTURE_TYPE_FENCE_CREATE_INFO              8
#define VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO            12
#define VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO     16
#define VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CI      18
#define VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO  29
#define VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO   30
#define VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CI      32
#define VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO   33
#define VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO  34
#define VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET          35
#define VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO      39
#define VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO  40
#define VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO     42

#define VK_QUEUE_COMPUTE_BIT              0x00000002u
#define VK_PHYSICAL_DEVICE_TYPE_DISCRETE  2u
#define VK_MEMORY_PROPERTY_HOST_VISIBLE   0x00000002u
#define VK_MEMORY_PROPERTY_HOST_COHERENT  0x00000004u
#define VK_BUFFER_USAGE_STORAGE_BUFFER    0x00000020u
#define VK_SHARING_MODE_EXCLUSIVE         0
#define VK_DESCRIPTOR_TYPE_STORAGE_BUFFER 7
#define VK_SHADER_STAGE_COMPUTE_BIT       0x00000020u
#define VK_PIPELINE_BIND_POINT_COMPUTE    1
#define VK_COMMAND_BUFFER_LEVEL_PRIMARY   0
#define VK_COMMAND_BUFFER_USAGE_ONE_TIME  0x00000001u
#define VK_WHOLE_SIZE                     (~(VkDeviceSize)0u)
#define VK_MAX_MEMORY_TYPES               32
#define VK_MAX_MEMORY_HEAPS               16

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
  VkFlags                  flags;
  const VkApplicationInfo *pApplicationInfo;
  uint32_t                 enabledLayerCount;
  const char *const       *ppEnabledLayerNames;
  uint32_t                 enabledExtensionCount;
  const char *const       *ppEnabledExtensionNames;
} VkInstanceCreateInfo;

typedef struct VkPhysicalDevicePropertiesLite {
  uint32_t apiVersion;
  uint32_t driverVersion;
  uint32_t vendorID;
  uint32_t deviceID;
  uint32_t deviceType;
  char     deviceName[256];
  uint8_t  pad[1024];
} VkPhysicalDevicePropertiesLite;

typedef struct VkExtent3D {
  uint32_t width;
  uint32_t height;
  uint32_t depth;
} VkExtent3D;

typedef struct VkQueueFamilyProperties {
  VkFlags    queueFlags;
  uint32_t   queueCount;
  uint32_t   timestampValidBits;
  VkExtent3D minImageTransferGranularity;
} VkQueueFamilyProperties;

typedef struct VkMemoryType {
  VkFlags  propertyFlags;
  uint32_t heapIndex;
} VkMemoryType;

typedef struct VkMemoryHeap {
  VkDeviceSize size;
  VkFlags      flags;
} VkMemoryHeap;

typedef struct VkPhysicalDeviceMemoryProperties {
  uint32_t     memoryTypeCount;
  VkMemoryType memoryTypes[VK_MAX_MEMORY_TYPES];
  uint32_t     memoryHeapCount;
  VkMemoryHeap memoryHeaps[VK_MAX_MEMORY_HEAPS];
} VkPhysicalDeviceMemoryProperties;

typedef struct VkDeviceQueueCreateInfo {
  int32_t      sType;
  const void  *pNext;
  VkFlags      flags;
  uint32_t     queueFamilyIndex;
  uint32_t     queueCount;
  const float *pQueuePriorities;
} VkDeviceQueueCreateInfo;

typedef struct VkDeviceCreateInfo {
  int32_t                        sType;
  const void                    *pNext;
  VkFlags                        flags;
  uint32_t                       queueCreateInfoCount;
  const VkDeviceQueueCreateInfo *pQueueCreateInfos;
  uint32_t                       enabledLayerCount;
  const char *const             *ppEnabledLayerNames;
  uint32_t                       enabledExtensionCount;
  const char *const             *ppEnabledExtensionNames;
  const void                    *pEnabledFeatures;
} VkDeviceCreateInfo;

typedef struct VkBufferCreateInfo {
  int32_t         sType;
  const void     *pNext;
  VkFlags         flags;
  VkDeviceSize    size;
  VkFlags         usage;
  int32_t         sharingMode;
  uint32_t        queueFamilyIndexCount;
  const uint32_t *pQueueFamilyIndices;
} VkBufferCreateInfo;

typedef struct VkMemoryRequirements {
  VkDeviceSize size;
  VkDeviceSize alignment;
  uint32_t     memoryTypeBits;
} VkMemoryRequirements;

typedef struct VkMemoryAllocateInfo {
  int32_t      sType;
  const void  *pNext;
  VkDeviceSize allocationSize;
  uint32_t     memoryTypeIndex;
} VkMemoryAllocateInfo;

typedef struct VkShaderModuleCreateInfo {
  int32_t         sType;
  const void     *pNext;
  VkFlags         flags;
  size_t          codeSize;
  const uint32_t *pCode;
} VkShaderModuleCreateInfo;

typedef struct VkDescriptorSetLayoutBinding {
  uint32_t    binding;
  int32_t     descriptorType;
  uint32_t    descriptorCount;
  VkFlags     stageFlags;
  const void *pImmutableSamplers;
} VkDescriptorSetLayoutBinding;

typedef struct VkDescriptorSetLayoutCreateInfo {
  int32_t                             sType;
  const void                         *pNext;
  VkFlags                             flags;
  uint32_t                            bindingCount;
  const VkDescriptorSetLayoutBinding *pBindings;
} VkDescriptorSetLayoutCreateInfo;

typedef struct VkPipelineLayoutCreateInfo {
  int32_t                      sType;
  const void                  *pNext;
  VkFlags                      flags;
  uint32_t                     setLayoutCount;
  const VkDescriptorSetLayout *pSetLayouts;
  uint32_t                     pushConstantRangeCount;
  const void                  *pPushConstantRanges;
} VkPipelineLayoutCreateInfo;

typedef struct VkPipelineShaderStageCreateInfo {
  int32_t        sType;
  const void    *pNext;
  VkFlags        flags;
  VkFlags        stage;
  VkShaderModule module;
  const char    *pName;
  const void    *pSpecializationInfo;
} VkPipelineShaderStageCreateInfo;

typedef struct VkComputePipelineCreateInfo {
  int32_t                         sType;
  const void                     *pNext;
  VkFlags                         flags;
  VkPipelineShaderStageCreateInfo stage;
  VkPipelineLayout                layout;
  VkPipeline                      basePipelineHandle;
  int32_t                         basePipelineIndex;
} VkComputePipelineCreateInfo;

typedef struct VkDescriptorPoolSize {
  int32_t  type;
  uint32_t descriptorCount;
} VkDescriptorPoolSize;

typedef struct VkDescriptorPoolCreateInfo {
  int32_t                     sType;
  const void                 *pNext;
  VkFlags                     flags;
  uint32_t                    maxSets;
  uint32_t                    poolSizeCount;
  const VkDescriptorPoolSize *pPoolSizes;
} VkDescriptorPoolCreateInfo;

typedef struct VkDescriptorSetAllocateInfo {
  int32_t                      sType;
  const void                  *pNext;
  VkDescriptorPool             descriptorPool;
  uint32_t                     descriptorSetCount;
  const VkDescriptorSetLayout *pSetLayouts;
} VkDescriptorSetAllocateInfo;

typedef struct VkDescriptorBufferInfo {
  VkBuffer     buffer;
  VkDeviceSize offset;
  VkDeviceSize range;
} VkDescriptorBufferInfo;

typedef struct VkWriteDescriptorSet {
  int32_t                       sType;
  const void                   *pNext;
  VkDescriptorSet               dstSet;
  uint32_t                      dstBinding;
  uint32_t                      dstArrayElement;
  uint32_t                      descriptorCount;
  int32_t                       descriptorType;
  const void                   *pImageInfo;
  const VkDescriptorBufferInfo *pBufferInfo;
  const void                   *pTexelBufferView;
} VkWriteDescriptorSet;

typedef struct VkCommandPoolCreateInfo {
  int32_t     sType;
  const void *pNext;
  VkFlags     flags;
  uint32_t    queueFamilyIndex;
} VkCommandPoolCreateInfo;

typedef struct VkCommandBufferAllocateInfo {
  int32_t       sType;
  const void   *pNext;
  VkCommandPool commandPool;
  int32_t       level;
  uint32_t      commandBufferCount;
} VkCommandBufferAllocateInfo;

typedef struct VkCommandBufferBeginInfo {
  int32_t     sType;
  const void *pNext;
  VkFlags     flags;
  const void *pInheritanceInfo;
} VkCommandBufferBeginInfo;

typedef struct VkFenceCreateInfo {
  int32_t     sType;
  const void *pNext;
  VkFlags     flags;
} VkFenceCreateInfo;

typedef struct VkSubmitInfo {
  int32_t                sType;
  const void            *pNext;
  uint32_t               waitSemaphoreCount;
  const VkSemaphore     *pWaitSemaphores;
  const VkFlags         *pWaitDstStageMask;
  uint32_t               commandBufferCount;
  const VkCommandBuffer *pCommandBuffers;
  uint32_t               signalSemaphoreCount;
  const VkSemaphore     *pSignalSemaphores;
} VkSubmitInfo;

/* Function pointer types */
typedef void (*PFN_vkVoidFunction)(void);
typedef PFN_vkVoidFunction (*PFN_vkGetInstanceProcAddr)(VkInstance, const char *);
typedef PFN_vkVoidFunction (*PFN_vkGetDeviceProcAddr)(VkDevice, const char *);
typedef VkResult (*PFN_vkCreateInstance)(const VkInstanceCreateInfo *, const void *, VkInstance *);
typedef void (*PFN_vkDestroyInstance)(VkInstance, const void *);
typedef VkResult (*PFN_vkEnumeratePhysicalDevices)(VkInstance, uint32_t *, VkPhysicalDevice *);
typedef void (*PFN_vkGetPhysicalDeviceProperties)(VkPhysicalDevice, VkPhysicalDevicePropertiesLite *);
typedef void (*PFN_vkGetPhysicalDeviceQueueFamilyProperties)(VkPhysicalDevice, uint32_t *, VkQueueFamilyProperties *);
typedef void (*PFN_vkGetPhysicalDeviceMemoryProperties)(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties *);
typedef VkResult (*PFN_vkCreateDevice)(VkPhysicalDevice, const VkDeviceCreateInfo *, const void *, VkDevice *);
typedef void (*PFN_vkDestroyDevice)(VkDevice, const void *);
typedef void (*PFN_vkGetDeviceQueue)(VkDevice, uint32_t, uint32_t, VkQueue *);
typedef VkResult (*PFN_vkCreateBuffer)(VkDevice, const VkBufferCreateInfo *, const void *, VkBuffer *);
typedef void (*PFN_vkDestroyBuffer)(VkDevice, VkBuffer, const void *);
typedef void (*PFN_vkGetBufferMemoryRequirements)(VkDevice, VkBuffer, VkMemoryRequirements *);
typedef VkResult (*PFN_vkAllocateMemory)(VkDevice, const VkMemoryAllocateInfo *, const void *, VkDeviceMemory *);
typedef void (*PFN_vkFreeMemory)(VkDevice, VkDeviceMemory, const void *);
typedef VkResult (*PFN_vkBindBufferMemory)(VkDevice, VkBuffer, VkDeviceMemory, VkDeviceSize);
typedef VkResult (*PFN_vkMapMemory)(VkDevice, VkDeviceMemory, VkDeviceSize, VkDeviceSize, VkFlags, void **);
typedef void (*PFN_vkUnmapMemory)(VkDevice, VkDeviceMemory);
typedef VkResult (*PFN_vkCreateShaderModule)(VkDevice, const VkShaderModuleCreateInfo *, const void *, VkShaderModule *);
typedef void (*PFN_vkDestroyShaderModule)(VkDevice, VkShaderModule, const void *);
typedef VkResult (*PFN_vkCreateDescriptorSetLayout)(VkDevice, const VkDescriptorSetLayoutCreateInfo *, const void *, VkDescriptorSetLayout *);
typedef void (*PFN_vkDestroyDescriptorSetLayout)(VkDevice, VkDescriptorSetLayout, const void *);
typedef VkResult (*PFN_vkCreatePipelineLayout)(VkDevice, const VkPipelineLayoutCreateInfo *, const void *, VkPipelineLayout *);
typedef void (*PFN_vkDestroyPipelineLayout)(VkDevice, VkPipelineLayout, const void *);
typedef VkResult (*PFN_vkCreateComputePipelines)(VkDevice, VkPipelineCache, uint32_t, const VkComputePipelineCreateInfo *, const void *, VkPipeline *);
typedef void (*PFN_vkDestroyPipeline)(VkDevice, VkPipeline, const void *);
typedef VkResult (*PFN_vkCreateDescriptorPool)(VkDevice, const VkDescriptorPoolCreateInfo *, const void *, VkDescriptorPool *);
typedef void (*PFN_vkDestroyDescriptorPool)(VkDevice, VkDescriptorPool, const void *);
typedef VkResult (*PFN_vkAllocateDescriptorSets)(VkDevice, const VkDescriptorSetAllocateInfo *, VkDescriptorSet *);
typedef void (*PFN_vkUpdateDescriptorSets)(VkDevice, uint32_t, const VkWriteDescriptorSet *, uint32_t, const void *);
typedef VkResult (*PFN_vkCreateCommandPool)(VkDevice, const VkCommandPoolCreateInfo *, const void *, VkCommandPool *);
typedef void (*PFN_vkDestroyCommandPool)(VkDevice, VkCommandPool, const void *);
typedef VkResult (*PFN_vkAllocateCommandBuffers)(VkDevice, const VkCommandBufferAllocateInfo *, VkCommandBuffer *);
typedef VkResult (*PFN_vkBeginCommandBuffer)(VkCommandBuffer, const VkCommandBufferBeginInfo *);
typedef VkResult (*PFN_vkEndCommandBuffer)(VkCommandBuffer);
typedef void (*PFN_vkCmdBindPipeline)(VkCommandBuffer, int32_t, VkPipeline);
typedef void (*PFN_vkCmdBindDescriptorSets)(VkCommandBuffer, int32_t, VkPipelineLayout, uint32_t, uint32_t, const VkDescriptorSet *, uint32_t, const uint32_t *);
typedef void (*PFN_vkCmdDispatch)(VkCommandBuffer, uint32_t, uint32_t, uint32_t);
typedef VkResult (*PFN_vkCreateFence)(VkDevice, const VkFenceCreateInfo *, const void *, VkFence *);
typedef void (*PFN_vkDestroyFence)(VkDevice, VkFence, const void *);
typedef VkResult (*PFN_vkQueueSubmit)(VkQueue, uint32_t, const VkSubmitInfo *, VkFence);
typedef VkResult (*PFN_vkWaitForFences)(VkDevice, uint32_t, const VkFence *, VkBool32, uint64_t);

/* --- Minimal in-memory SPIR-V 1.0 emitter for: buf.data[gid.x] += buf.data[gid.x] --- */

#define SPV_OP(wc, op) (((uint32_t)(wc) << 16u) | (uint32_t)(op))

typedef struct SpvBuf {
  uint32_t words[256];
  size_t   len;
} SpvBuf;

static void spv_emit(SpvBuf *b, uint32_t w) {
  if (b->len < 256u) b->words[b->len++] = w;
}

static size_t build_double_f32_spirv(SpvBuf *b) {
  /* IDs */
  enum {
    ID_MAIN      = 1,
    ID_GLSL450   = 2,
    ID_VOID      = 3,
    ID_FN_VOID   = 4,
    ID_F32       = 5,
    ID_U32       = 6,
    ID_I32       = 7,
    ID_VU3       = 8,
    ID_RT_F32    = 9,
    ID_BUF_ST    = 10,
    ID_PTR_BUF   = 11,
    ID_BUF_VAR   = 12,
    ID_PTR_IN_VU3 = 13,
    ID_GID_VAR   = 14,
    ID_PTR_IN_U32 = 15,
    ID_PTR_U_F32 = 16,
    ID_I32_0     = 17,
    ID_U32_0     = 18,
    ID_LABEL     = 19,
    ID_GID_X_PTR = 20,
    ID_GID_X     = 21,
    ID_ELEM_PTR  = 22,
    ID_VAL       = 23,
    ID_DOUBLED   = 24,
    ID_BOUND     = 25
  };

  b->len = 0;

  /* Header (SPIR-V 1.0, generator 0, bound, schema 0) */
  spv_emit(b, 0x07230203u);
  spv_emit(b, 0x00010000u);
  spv_emit(b, 0x00000000u);
  spv_emit(b, ID_BOUND);
  spv_emit(b, 0x00000000u);

  /* OpCapability Shader (17) */
  spv_emit(b, SPV_OP(2, 17));
  spv_emit(b, 1u); /* Shader */

  /* OpExtInstImport "GLSL.std.450" (11) - "GLSL" ".std" ".450" "\0\0\0\0" */
  spv_emit(b, SPV_OP(6, 11));
  spv_emit(b, ID_GLSL450);
  spv_emit(b, 0x4C534C47u); /* "GLSL" */
  spv_emit(b, 0x6474732Eu); /* ".std" */
  spv_emit(b, 0x3035342Eu); /* ".450" */
  spv_emit(b, 0x00000000u); /* "\0" */

  /* OpMemoryModel Logical GLSL450 (14) */
  spv_emit(b, SPV_OP(3, 14));
  spv_emit(b, 0u); /* Logical */
  spv_emit(b, 1u); /* GLSL450 */

  /* OpEntryPoint GLCompute %main "main" %gid (15) */
  spv_emit(b, SPV_OP(6, 15));
  spv_emit(b, 5u); /* GLCompute */
  spv_emit(b, ID_MAIN);
  spv_emit(b, 0x6E69616Du); /* "main" */
  spv_emit(b, 0x00000000u); /* "\0" */
  spv_emit(b, ID_GID_VAR);

  /* OpExecutionMode %main LocalSize 64 1 1 (16) */
  spv_emit(b, SPV_OP(6, 16));
  spv_emit(b, ID_MAIN);
  spv_emit(b, 17u); /* LocalSize */
  spv_emit(b, 64u);
  spv_emit(b, 1u);
  spv_emit(b, 1u);

  /* Decorations */
  /* OpDecorate %rt_f32 ArrayStride 4 (71) */
  spv_emit(b, SPV_OP(4, 71));
  spv_emit(b, ID_RT_F32);
  spv_emit(b, 6u); /* ArrayStride */
  spv_emit(b, 4u);

  /* OpMemberDecorate %buf_st 0 Offset 0 (72) */
  spv_emit(b, SPV_OP(5, 72));
  spv_emit(b, ID_BUF_ST);
  spv_emit(b, 0u);
  spv_emit(b, 35u); /* Offset */
  spv_emit(b, 0u);

  /* OpDecorate %buf_st BufferBlock (71) - SPIR-V 1.0 storage buffer */
  spv_emit(b, SPV_OP(3, 71));
  spv_emit(b, ID_BUF_ST);
  spv_emit(b, 3u); /* BufferBlock */

  /* OpDecorate %buf_var DescriptorSet 0 (71) */
  spv_emit(b, SPV_OP(4, 71));
  spv_emit(b, ID_BUF_VAR);
  spv_emit(b, 34u); /* DescriptorSet */
  spv_emit(b, 0u);

  /* OpDecorate %buf_var Binding 0 (71) */
  spv_emit(b, SPV_OP(4, 71));
  spv_emit(b, ID_BUF_VAR);
  spv_emit(b, 33u); /* Binding */
  spv_emit(b, 0u);

  /* OpDecorate %gid BuiltIn GlobalInvocationId (71) */
  spv_emit(b, SPV_OP(4, 71));
  spv_emit(b, ID_GID_VAR);
  spv_emit(b, 11u); /* BuiltIn */
  spv_emit(b, 28u); /* GlobalInvocationId */

  /* Types & Constants */
  spv_emit(b, SPV_OP(2, 19)); spv_emit(b, ID_VOID);                         /* OpTypeVoid */
  spv_emit(b, SPV_OP(3, 33)); spv_emit(b, ID_FN_VOID); spv_emit(b, ID_VOID); /* OpTypeFunction */
  spv_emit(b, SPV_OP(3, 22)); spv_emit(b, ID_F32); spv_emit(b, 32u);         /* OpTypeFloat 32 */
  spv_emit(b, SPV_OP(4, 21)); spv_emit(b, ID_U32); spv_emit(b, 32u); spv_emit(b, 0u); /* OpTypeInt 32 0 */
  spv_emit(b, SPV_OP(4, 21)); spv_emit(b, ID_I32); spv_emit(b, 32u); spv_emit(b, 1u); /* OpTypeInt 32 1 */
  spv_emit(b, SPV_OP(4, 23)); spv_emit(b, ID_VU3); spv_emit(b, ID_U32); spv_emit(b, 3u); /* OpTypeVector u32 3 */
  spv_emit(b, SPV_OP(3, 29)); spv_emit(b, ID_RT_F32); spv_emit(b, ID_F32);   /* OpTypeRuntimeArray f32 */
  spv_emit(b, SPV_OP(3, 30)); spv_emit(b, ID_BUF_ST); spv_emit(b, ID_RT_F32);/* OpTypeStruct { f32[] } */

  /* OpTypePointer Uniform(2) %buf_st */
  spv_emit(b, SPV_OP(4, 32)); spv_emit(b, ID_PTR_BUF); spv_emit(b, 2u); spv_emit(b, ID_BUF_ST);
  /* OpVariable %ptr_buf Uniform(2) */
  spv_emit(b, SPV_OP(4, 59)); spv_emit(b, ID_PTR_BUF); spv_emit(b, ID_BUF_VAR); spv_emit(b, 2u);

  /* OpTypePointer Input(1) %vu3 */
  spv_emit(b, SPV_OP(4, 32)); spv_emit(b, ID_PTR_IN_VU3); spv_emit(b, 1u); spv_emit(b, ID_VU3);
  /* OpVariable %ptr_in_vu3 Input(1) */
  spv_emit(b, SPV_OP(4, 59)); spv_emit(b, ID_PTR_IN_VU3); spv_emit(b, ID_GID_VAR); spv_emit(b, 1u);

  /* OpTypePointer Input(1) %u32 */
  spv_emit(b, SPV_OP(4, 32)); spv_emit(b, ID_PTR_IN_U32); spv_emit(b, 1u); spv_emit(b, ID_U32);
  /* OpTypePointer Uniform(2) %f32 */
  spv_emit(b, SPV_OP(4, 32)); spv_emit(b, ID_PTR_U_F32); spv_emit(b, 2u); spv_emit(b, ID_F32);

  /* Constants */
  spv_emit(b, SPV_OP(4, 43)); spv_emit(b, ID_I32); spv_emit(b, ID_I32_0); spv_emit(b, 0u);
  spv_emit(b, SPV_OP(4, 43)); spv_emit(b, ID_U32); spv_emit(b, ID_U32_0); spv_emit(b, 0u);

  /* Function main */
  spv_emit(b, SPV_OP(5, 54)); /* OpFunction */
  spv_emit(b, ID_VOID);
  spv_emit(b, ID_MAIN);
  spv_emit(b, 0u); /* None */
  spv_emit(b, ID_FN_VOID);

  spv_emit(b, SPV_OP(2, 248)); spv_emit(b, ID_LABEL); /* OpLabel */

  /* %gid_x_ptr = OpAccessChain %ptr_in_u32 %gid %u32_0 */
  spv_emit(b, SPV_OP(5, 65));
  spv_emit(b, ID_PTR_IN_U32);
  spv_emit(b, ID_GID_X_PTR);
  spv_emit(b, ID_GID_VAR);
  spv_emit(b, ID_U32_0);

  /* %gid_x = OpLoad %u32 %gid_x_ptr */
  spv_emit(b, SPV_OP(4, 61));
  spv_emit(b, ID_U32);
  spv_emit(b, ID_GID_X);
  spv_emit(b, ID_GID_X_PTR);

  /* %elem_ptr = OpAccessChain %ptr_u_f32 %buf_var %i32_0 %gid_x */
  spv_emit(b, SPV_OP(6, 65));
  spv_emit(b, ID_PTR_U_F32);
  spv_emit(b, ID_ELEM_PTR);
  spv_emit(b, ID_BUF_VAR);
  spv_emit(b, ID_I32_0);
  spv_emit(b, ID_GID_X);

  /* %val = OpLoad %f32 %elem_ptr */
  spv_emit(b, SPV_OP(4, 61));
  spv_emit(b, ID_F32);
  spv_emit(b, ID_VAL);
  spv_emit(b, ID_ELEM_PTR);

  /* %doubled = OpFAdd %f32 %val %val */
  spv_emit(b, SPV_OP(5, 129));
  spv_emit(b, ID_F32);
  spv_emit(b, ID_DOUBLED);
  spv_emit(b, ID_VAL);
  spv_emit(b, ID_VAL);

  /* OpStore %elem_ptr %doubled */
  spv_emit(b, SPV_OP(3, 62));
  spv_emit(b, ID_ELEM_PTR);
  spv_emit(b, ID_DOUBLED);

  spv_emit(b, SPV_OP(1, 253)); /* OpReturn */
  spv_emit(b, SPV_OP(1, 56));  /* OpFunctionEnd */

  return b->len * sizeof(uint32_t);
}

static uint32_t find_memory_type(const VkPhysicalDeviceMemoryProperties *mp,
                                 uint32_t type_bits,
                                 VkFlags required_props) {
  for (uint32_t i = 0; i < mp->memoryTypeCount; i++) {
    if ((type_bits & (1u << i)) != 0u &&
        (mp->memoryTypes[i].propertyFlags & required_props) == required_props) {
      return i;
    }
  }
  return UINT32_MAX;
}

#define LOAD_INST(fn, name) \
  PFN_##fn fn = (PFN_##fn)get_ipa(inst, name)
#define LOAD_DEV(fn, name) \
  PFN_##fn fn = (PFN_##fn)vkGetDeviceProcAddr(dev, name)

int main(void) {
  enum { N = 1024 };
  const VkDeviceSize buf_bytes = (VkDeviceSize)N * sizeof(float);

  aos_vk_lib_t lib = aos_vk_open();
  if (!lib) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-compute/v1\",\"vkLoaderFound\":false,"
           "\"isNativeGpuVerified\":false}\n");
    return 0;
  }

  PFN_vkGetInstanceProcAddr get_ipa = NULL;
  {
    void *sym = aos_vk_sym(lib, "vkGetInstanceProcAddr");
    memcpy(&get_ipa, &sym, sizeof(get_ipa));
  }
  if (!get_ipa) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-compute/v1\",\"vkLoaderFound\":true,"
           "\"error\":\"missing-vkGetInstanceProcAddr\",\"isNativeGpuVerified\":false}\n");
    aos_vk_close(lib);
    return 1;
  }

  PFN_vkCreateInstance create_inst = (PFN_vkCreateInstance)get_ipa(NULL, "vkCreateInstance");
  if (!create_inst) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-compute/v1\",\"vkLoaderFound\":true,"
           "\"error\":\"missing-vkCreateInstance\",\"isNativeGpuVerified\":false}\n");
    aos_vk_close(lib);
    return 1;
  }

  VkApplicationInfo app = {
    .sType = VK_STRUCTURE_TYPE_APPLICATION_INFO,
    .pApplicationName = "aos-wgpu-compute",
    .applicationVersion = 1u,
    .pEngineName = "aos-wgpu",
    .engineVersion = 1u,
    .apiVersion = VK_API_VERSION_1_0
  };
  VkInstanceCreateInfo ici = {
    .sType = VK_STRUCTURE_TYPE_INSTANCE_CREATE_INFO,
    .pApplicationInfo = &app
  };

  VkInstance inst = NULL;
  VkResult rc = create_inst(&ici, NULL, &inst);
  if (rc != VK_SUCCESS || !inst) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-compute/v1\",\"vkLoaderFound\":true,"
           "\"vkCreateInstance\":%d,\"isNativeGpuVerified\":false}\n", rc);
    aos_vk_close(lib);
    return 1;
  }

  LOAD_INST(vkDestroyInstance, "vkDestroyInstance");
  LOAD_INST(vkEnumeratePhysicalDevices, "vkEnumeratePhysicalDevices");
  LOAD_INST(vkGetPhysicalDeviceProperties, "vkGetPhysicalDeviceProperties");
  LOAD_INST(vkGetPhysicalDeviceQueueFamilyProperties, "vkGetPhysicalDeviceQueueFamilyProperties");
  LOAD_INST(vkGetPhysicalDeviceMemoryProperties, "vkGetPhysicalDeviceMemoryProperties");
  LOAD_INST(vkCreateDevice, "vkCreateDevice");
  LOAD_INST(vkGetDeviceProcAddr, "vkGetDeviceProcAddr");

  uint32_t dev_count = 0;
  VkPhysicalDevice pdevs[8] = {0};
  if (!vkEnumeratePhysicalDevices ||
      vkEnumeratePhysicalDevices(inst, &dev_count, NULL) != VK_SUCCESS ||
      dev_count == 0u) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-compute/v1\",\"vkLoaderFound\":true,"
           "\"deviceCount\":0,\"isNativeGpuVerified\":false}\n");
    if (vkDestroyInstance) vkDestroyInstance(inst, NULL);
    aos_vk_close(lib);
    return 0;
  }
  if (dev_count > 8u) dev_count = 8u;
  vkEnumeratePhysicalDevices(inst, &dev_count, pdevs);

  /* Prefer discrete GPU if available */
  VkPhysicalDevice pdev = pdevs[0];
  VkPhysicalDevicePropertiesLite props;
  memset(&props, 0, sizeof(props));
  for (uint32_t i = 0; i < dev_count; i++) {
    VkPhysicalDevicePropertiesLite p;
    memset(&p, 0, sizeof(p));
    vkGetPhysicalDeviceProperties(pdevs[i], &p);
    if (i == 0 || p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE) {
      pdev = pdevs[i];
      props = p;
      if (p.deviceType == VK_PHYSICAL_DEVICE_TYPE_DISCRETE) break;
    }
  }

  uint32_t qf_count = 0;
  VkQueueFamilyProperties qfs[16];
  vkGetPhysicalDeviceQueueFamilyProperties(pdev, &qf_count, NULL);
  if (qf_count > 16u) qf_count = 16u;
  vkGetPhysicalDeviceQueueFamilyProperties(pdev, &qf_count, qfs);

  uint32_t qf_idx = UINT32_MAX;
  for (uint32_t i = 0; i < qf_count; i++) {
    if (qfs[i].queueCount > 0u && (qfs[i].queueFlags & VK_QUEUE_COMPUTE_BIT) != 0u) {
      qf_idx = i;
      break;
    }
  }
  if (qf_idx == UINT32_MAX) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-compute/v1\",\"error\":\"no-compute-queue\","
           "\"deviceName\":\"%s\",\"isNativeGpuVerified\":false}\n", props.deviceName);
    vkDestroyInstance(inst, NULL);
    aos_vk_close(lib);
    return 1;
  }

  float q_prio = 1.0f;
  VkDeviceQueueCreateInfo qci = {
    .sType = VK_STRUCTURE_TYPE_DEVICE_QUEUE_CREATE_INFO,
    .queueFamilyIndex = qf_idx,
    .queueCount = 1u,
    .pQueuePriorities = &q_prio
  };
  VkDeviceCreateInfo dci = {
    .sType = VK_STRUCTURE_TYPE_DEVICE_CREATE_INFO,
    .queueCreateInfoCount = 1u,
    .pQueueCreateInfos = &qci
  };

  VkDevice dev = NULL;
  rc = vkCreateDevice(pdev, &dci, NULL, &dev);
  if (rc != VK_SUCCESS || !dev) {
    printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-compute/v1\",\"error\":\"vkCreateDevice\","
           "\"rc\":%d,\"isNativeGpuVerified\":false}\n", rc);
    vkDestroyInstance(inst, NULL);
    aos_vk_close(lib);
    return 1;
  }

  LOAD_DEV(vkDestroyDevice, "vkDestroyDevice");
  LOAD_DEV(vkGetDeviceQueue, "vkGetDeviceQueue");
  LOAD_DEV(vkCreateBuffer, "vkCreateBuffer");
  LOAD_DEV(vkDestroyBuffer, "vkDestroyBuffer");
  LOAD_DEV(vkGetBufferMemoryRequirements, "vkGetBufferMemoryRequirements");
  LOAD_DEV(vkAllocateMemory, "vkAllocateMemory");
  LOAD_DEV(vkFreeMemory, "vkFreeMemory");
  LOAD_DEV(vkBindBufferMemory, "vkBindBufferMemory");
  LOAD_DEV(vkMapMemory, "vkMapMemory");
  LOAD_DEV(vkUnmapMemory, "vkUnmapMemory");
  LOAD_DEV(vkCreateShaderModule, "vkCreateShaderModule");
  LOAD_DEV(vkDestroyShaderModule, "vkDestroyShaderModule");
  LOAD_DEV(vkCreateDescriptorSetLayout, "vkCreateDescriptorSetLayout");
  LOAD_DEV(vkDestroyDescriptorSetLayout, "vkDestroyDescriptorSetLayout");
  LOAD_DEV(vkCreatePipelineLayout, "vkCreatePipelineLayout");
  LOAD_DEV(vkDestroyPipelineLayout, "vkDestroyPipelineLayout");
  LOAD_DEV(vkCreateComputePipelines, "vkCreateComputePipelines");
  LOAD_DEV(vkDestroyPipeline, "vkDestroyPipeline");
  LOAD_DEV(vkCreateDescriptorPool, "vkCreateDescriptorPool");
  LOAD_DEV(vkDestroyDescriptorPool, "vkDestroyDescriptorPool");
  LOAD_DEV(vkAllocateDescriptorSets, "vkAllocateDescriptorSets");
  LOAD_DEV(vkUpdateDescriptorSets, "vkUpdateDescriptorSets");
  LOAD_DEV(vkCreateCommandPool, "vkCreateCommandPool");
  LOAD_DEV(vkDestroyCommandPool, "vkDestroyCommandPool");
  LOAD_DEV(vkAllocateCommandBuffers, "vkAllocateCommandBuffers");
  LOAD_DEV(vkBeginCommandBuffer, "vkBeginCommandBuffer");
  LOAD_DEV(vkEndCommandBuffer, "vkEndCommandBuffer");
  LOAD_DEV(vkCmdBindPipeline, "vkCmdBindPipeline");
  LOAD_DEV(vkCmdBindDescriptorSets, "vkCmdBindDescriptorSets");
  LOAD_DEV(vkCmdDispatch, "vkCmdDispatch");
  LOAD_DEV(vkCreateFence, "vkCreateFence");
  LOAD_DEV(vkDestroyFence, "vkDestroyFence");
  LOAD_DEV(vkQueueSubmit, "vkQueueSubmit");
  LOAD_DEV(vkWaitForFences, "vkWaitForFences");

  VkQueue queue = NULL;
  vkGetDeviceQueue(dev, qf_idx, 0u, &queue);

  /* Buffer + host-visible coherent memory */
  VkBuffer buffer = VK_NULL_HANDLE;
  VkDeviceMemory mem = VK_NULL_HANDLE;
  VkShaderModule shader = VK_NULL_HANDLE;
  VkDescriptorSetLayout dsl = VK_NULL_HANDLE;
  VkPipelineLayout pl = VK_NULL_HANDLE;
  VkPipeline pipe = VK_NULL_HANDLE;
  VkDescriptorPool dpool = VK_NULL_HANDLE;
  VkCommandPool cpool = VK_NULL_HANDLE;
  VkFence fence = VK_NULL_HANDLE;
  const char *err = NULL;
  uint32_t mismatches = N;
  double max_abs_err = -1.0;
  size_t spv_bytes = 0u;

  VkBufferCreateInfo bci = {
    .sType = VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO,
    .size = buf_bytes,
    .usage = VK_BUFFER_USAGE_STORAGE_BUFFER,
    .sharingMode = VK_SHARING_MODE_EXCLUSIVE
  };
  if ((rc = vkCreateBuffer(dev, &bci, NULL, &buffer)) != VK_SUCCESS) {
    err = "vkCreateBuffer";
    goto cleanup;
  }

  VkMemoryRequirements mr;
  vkGetBufferMemoryRequirements(dev, buffer, &mr);
  VkPhysicalDeviceMemoryProperties mp;
  vkGetPhysicalDeviceMemoryProperties(pdev, &mp);
  uint32_t mem_idx = find_memory_type(&mp, mr.memoryTypeBits,
      VK_MEMORY_PROPERTY_HOST_VISIBLE | VK_MEMORY_PROPERTY_HOST_COHERENT);
  if (mem_idx == UINT32_MAX) {
    err = "no-host-coherent-memory";
    rc = -1;
    goto cleanup;
  }

  VkMemoryAllocateInfo mai = {
    .sType = VK_STRUCTURE_TYPE_MEMORY_ALLOCATE_INFO,
    .allocationSize = mr.size,
    .memoryTypeIndex = mem_idx
  };
  if ((rc = vkAllocateMemory(dev, &mai, NULL, &mem)) != VK_SUCCESS) {
    err = "vkAllocateMemory";
    goto cleanup;
  }
  if ((rc = vkBindBufferMemory(dev, buffer, mem, 0u)) != VK_SUCCESS) {
    err = "vkBindBufferMemory";
    goto cleanup;
  }

  /* Upload inputs */
  void *mapped = NULL;
  if ((rc = vkMapMemory(dev, mem, 0u, VK_WHOLE_SIZE, 0u, &mapped)) != VK_SUCCESS || !mapped) {
    err = "vkMapMemory-write";
    goto cleanup;
  }
  float expected[N];
  float *gpu_ptr = (float *)mapped;
  for (uint32_t i = 0; i < N; i++) {
    float v = (float)i * 0.5f + 1.0f;
    gpu_ptr[i] = v;
    expected[i] = v + v;
  }
  vkUnmapMemory(dev, mem);

  /* SPIR-V shader module */
  SpvBuf spv;
  spv_bytes = build_double_f32_spirv(&spv);
  VkShaderModuleCreateInfo smci = {
    .sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO,
    .codeSize = spv_bytes,
    .pCode = spv.words
  };
  if ((rc = vkCreateShaderModule(dev, &smci, NULL, &shader)) != VK_SUCCESS) {
    err = "vkCreateShaderModule";
    goto cleanup;
  }

  /* Descriptor set layout + pipeline layout + compute pipeline */
  VkDescriptorSetLayoutBinding bind = {
    .binding = 0u,
    .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
    .descriptorCount = 1u,
    .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT
  };
  VkDescriptorSetLayoutCreateInfo dslci = {
    .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CI,
    .bindingCount = 1u,
    .pBindings = &bind
  };
  if ((rc = vkCreateDescriptorSetLayout(dev, &dslci, NULL, &dsl)) != VK_SUCCESS) {
    err = "vkCreateDescriptorSetLayout";
    goto cleanup;
  }

  VkPipelineLayoutCreateInfo plci = {
    .sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO,
    .setLayoutCount = 1u,
    .pSetLayouts = &dsl
  };
  if ((rc = vkCreatePipelineLayout(dev, &plci, NULL, &pl)) != VK_SUCCESS) {
    err = "vkCreatePipelineLayout";
    goto cleanup;
  }

  VkComputePipelineCreateInfo cpci = {
    .sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
    .stage = {
      .sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CI,
      .stage = VK_SHADER_STAGE_COMPUTE_BIT,
      .module = shader,
      .pName = "main"
    },
    .layout = pl
  };
  if ((rc = vkCreateComputePipelines(dev, VK_NULL_HANDLE, 1u, &cpci, NULL, &pipe)) != VK_SUCCESS) {
    err = "vkCreateComputePipelines";
    goto cleanup;
  }

  /* Descriptor pool + set */
  VkDescriptorPoolSize pool_sz = {
    .type = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
    .descriptorCount = 1u
  };
  VkDescriptorPoolCreateInfo dpci = {
    .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO,
    .maxSets = 1u,
    .poolSizeCount = 1u,
    .pPoolSizes = &pool_sz
  };
  if ((rc = vkCreateDescriptorPool(dev, &dpci, NULL, &dpool)) != VK_SUCCESS) {
    err = "vkCreateDescriptorPool";
    goto cleanup;
  }
  VkDescriptorSet dset = VK_NULL_HANDLE;
  VkDescriptorSetAllocateInfo dsai = {
    .sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO,
    .descriptorPool = dpool,
    .descriptorSetCount = 1u,
    .pSetLayouts = &dsl
  };
  if ((rc = vkAllocateDescriptorSets(dev, &dsai, &dset)) != VK_SUCCESS) {
    err = "vkAllocateDescriptorSets";
    goto cleanup;
  }
  VkDescriptorBufferInfo dbi = {
    .buffer = buffer,
    .offset = 0u,
    .range = buf_bytes
  };
  VkWriteDescriptorSet wds = {
    .sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET,
    .dstSet = dset,
    .dstBinding = 0u,
    .descriptorCount = 1u,
    .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER,
    .pBufferInfo = &dbi
  };
  vkUpdateDescriptorSets(dev, 1u, &wds, 0u, NULL);

  /* Command pool + buffer */
  VkCommandPoolCreateInfo cmd_pci = {
    .sType = VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO,
    .queueFamilyIndex = qf_idx
  };
  if ((rc = vkCreateCommandPool(dev, &cmd_pci, NULL, &cpool)) != VK_SUCCESS) {
    err = "vkCreateCommandPool";
    goto cleanup;
  }
  VkCommandBuffer cmd = NULL;
  VkCommandBufferAllocateInfo cbai = {
    .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO,
    .commandPool = cpool,
    .level = VK_COMMAND_BUFFER_LEVEL_PRIMARY,
    .commandBufferCount = 1u
  };
  if ((rc = vkAllocateCommandBuffers(dev, &cbai, &cmd)) != VK_SUCCESS) {
    err = "vkAllocateCommandBuffers";
    goto cleanup;
  }
  VkCommandBufferBeginInfo cbbi = {
    .sType = VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO,
    .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME
  };
  if ((rc = vkBeginCommandBuffer(cmd, &cbbi)) != VK_SUCCESS) {
    err = "vkBeginCommandBuffer";
    goto cleanup;
  }
  vkCmdBindPipeline(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pipe);
  vkCmdBindDescriptorSets(cmd, VK_PIPELINE_BIND_POINT_COMPUTE, pl, 0u, 1u, &dset, 0u, NULL);
  vkCmdDispatch(cmd, N / 64u, 1u, 1u);
  if ((rc = vkEndCommandBuffer(cmd)) != VK_SUCCESS) {
    err = "vkEndCommandBuffer";
    goto cleanup;
  }

  /* Submit + wait */
  VkFenceCreateInfo fci = { .sType = VK_STRUCTURE_TYPE_FENCE_CREATE_INFO };
  if ((rc = vkCreateFence(dev, &fci, NULL, &fence)) != VK_SUCCESS) {
    err = "vkCreateFence";
    goto cleanup;
  }
  VkSubmitInfo si = {
    .sType = VK_STRUCTURE_TYPE_SUBMIT_INFO,
    .commandBufferCount = 1u,
    .pCommandBuffers = &cmd
  };
  if ((rc = vkQueueSubmit(queue, 1u, &si, fence)) != VK_SUCCESS) {
    err = "vkQueueSubmit";
    goto cleanup;
  }
  if ((rc = vkWaitForFences(dev, 1u, &fence, 1u, 5000000000ull)) != VK_SUCCESS) {
    err = "vkWaitForFences";
    goto cleanup;
  }

  /* Read back and compare bit-for-bit */
  mapped = NULL;
  if ((rc = vkMapMemory(dev, mem, 0u, VK_WHOLE_SIZE, 0u, &mapped)) != VK_SUCCESS || !mapped) {
    err = "vkMapMemory-read";
    goto cleanup;
  }
  gpu_ptr = (float *)mapped;
  mismatches = 0u;
  max_abs_err = 0.0;
  for (uint32_t i = 0; i < N; i++) {
    uint32_t got_bits = 0u, exp_bits = 0u;
    memcpy(&got_bits, &gpu_ptr[i], sizeof(got_bits));
    memcpy(&exp_bits, &expected[i], sizeof(exp_bits));
    if (got_bits != exp_bits) {
      mismatches++;
    }
    double diff = fabs((double)gpu_ptr[i] - (double)expected[i]);
    if (diff > max_abs_err) max_abs_err = diff;
  }
  vkUnmapMemory(dev, mem);

cleanup:
  if (fence)  vkDestroyFence(dev, fence, NULL);
  if (cpool)  vkDestroyCommandPool(dev, cpool, NULL);
  if (dpool)  vkDestroyDescriptorPool(dev, dpool, NULL);
  if (pipe)   vkDestroyPipeline(dev, pipe, NULL);
  if (pl)     vkDestroyPipelineLayout(dev, pl, NULL);
  if (dsl)    vkDestroyDescriptorSetLayout(dev, dsl, NULL);
  if (shader) vkDestroyShaderModule(dev, shader, NULL);
  if (buffer) vkDestroyBuffer(dev, buffer, NULL);
  if (mem)    vkFreeMemory(dev, mem, NULL);
  vkDestroyDevice(dev, NULL);
  vkDestroyInstance(inst, NULL);
  aos_vk_close(lib);

  uint32_t api_maj = (props.apiVersion >> 22u) & 0x7Fu;
  uint32_t api_min = (props.apiVersion >> 12u) & 0x3FFu;
  uint32_t api_pat = props.apiVersion & 0xFFFu;
  int compute_ok = (err == NULL && rc == VK_SUCCESS && mismatches == 0u);
  int is_hw_gpu = (props.deviceType == 1u /* INTEGRATED */ ||
                   props.deviceType == 2u /* DISCRETE */ ||
                   props.deviceType == 3u /* VIRTUAL */);
  const char *dev_type_str =
      props.deviceType == 2u ? "discrete" :
      props.deviceType == 1u ? "integrated" :
      props.deviceType == 3u ? "virtual" :
      props.deviceType == 4u ? "cpu" : "other";
  int ok = compute_ok;

  printf("{\"schema\":\"awesome-os/aos-wgpu-vulkan-compute/v1\","
         "\"vkLoaderFound\":true,"
         "\"deviceName\":\"%s\","
         "\"deviceType\":\"%s\","
         "\"vkApi\":\"%u.%u.%u\","
         "\"vendorId\":\"0x%04X\","
         "\"deviceId\":\"0x%04X\","
         "\"elements\":%u,"
         "\"mismatches\":%u,"
         "\"maxAbsError\":%.6f,"
         "\"error\":\"%s\","
         "\"vkResult\":%d,"
         "\"spirvBytes\":%zu,"
         "\"isComputeVerified\":%s,"
         "\"isNativeGpuVerified\":%s}\n",
         props.deviceName, dev_type_str, api_maj, api_min, api_pat,
         props.vendorID, props.deviceID,
         (unsigned)N, mismatches, max_abs_err,
         err ? err : "", rc,
         spv_bytes,
         compute_ok ? "true" : "false",
         (compute_ok && is_hw_gpu) ? "true" : "false");
  return ok ? 0 : 1;
}
