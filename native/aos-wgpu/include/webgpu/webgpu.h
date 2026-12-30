/* SPDX-License-Identifier: BSD-3-Clause */
#ifndef AOS_WEBGPU_H_
#define AOS_WEBGPU_H_

#include <stddef.h>
#include <stdint.h>

#if defined(_WIN32)
#  if defined(AOS_WGPU_BUILDING_DLL)
#    define WGPU_EXPORT __declspec(dllexport)
#  else
#    define WGPU_EXPORT
#  endif
#elif defined(__GNUC__) || defined(__clang__)
#  define WGPU_EXPORT __attribute__((visibility("default")))
#else
#  define WGPU_EXPORT
#endif

#ifdef __cplusplus
extern "C" {
#endif

#define AOS_WGPU_UNIFORM_ALIGN 256u
#define AOS_WGPU_COPY_ALIGN    256u
#define AOS_WGPU_MAX_HANDLES   4096u

typedef uint32_t WGPUBool;
typedef uint64_t WGPUFlags;

typedef struct WGPUInstanceImpl        *WGPUInstance;
typedef struct WGPUAdapterImpl         *WGPUAdapter;
typedef struct WGPUDeviceImpl          *WGPUDevice;
typedef struct WGPUQueueImpl           *WGPUQueue;
typedef struct WGPUBufferImpl          *WGPUBuffer;
typedef struct WGPUTextureImpl         *WGPUTexture;
typedef struct WGPUTextureViewImpl     *WGPUTextureView;
typedef struct WGPUSamplerImpl         *WGPUSampler;
typedef struct WGPUShaderModuleImpl    *WGPUShaderModule;
typedef struct WGPUBindGroupLayoutImpl *WGPUBindGroupLayout;
typedef struct WGPUBindGroupImpl       *WGPUBindGroup;
typedef struct WGPUPipelineLayoutImpl  *WGPUPipelineLayout;
typedef struct WGPUComputePipelineImpl *WGPUComputePipeline;
typedef struct WGPURenderPipelineImpl  *WGPURenderPipeline;
typedef struct WGPUCommandEncoderImpl  *WGPUCommandEncoder;
typedef struct WGPUCommandBufferImpl   *WGPUCommandBuffer;
typedef struct WGPUSurfaceImpl         *WGPUSurface;

typedef enum WGPUStatus {
  WGPUStatus_Success = 0x00000001,
  WGPUStatus_Error   = 0x00000002
} WGPUStatus;

typedef enum WGPUBufferUsage {
  WGPUBufferUsage_None         = 0x0000,
  WGPUBufferUsage_MapRead      = 0x0001,
  WGPUBufferUsage_MapWrite     = 0x0002,
  WGPUBufferUsage_CopySrc      = 0x0004,
  WGPUBufferUsage_CopyDst      = 0x0008,
  WGPUBufferUsage_Index        = 0x0010,
  WGPUBufferUsage_Vertex       = 0x0020,
  WGPUBufferUsage_Uniform      = 0x0040,
  WGPUBufferUsage_Storage      = 0x0080,
  WGPUBufferUsage_Indirect     = 0x0100,
  WGPUBufferUsage_QueryResolve = 0x0200
} WGPUBufferUsage;

typedef enum WGPUTextureFormat {
  WGPUTextureFormat_Undefined = 0,
  WGPUTextureFormat_RGBA8Unorm = 1,
  WGPUTextureFormat_BGRA8Unorm = 2,
  WGPUTextureFormat_RGBA16Float = 3,
  WGPUTextureFormat_RGBA32Float = 4
} WGPUTextureFormat;

typedef enum AosWgpuBackend {
  AosWgpuBackend_None   = 0,
  AosWgpuBackend_Vulkan = 1,
  AosWgpuBackend_D3D12  = 2,
  AosWgpuBackend_Metal  = 3
} AosWgpuBackend;

typedef struct WGPUInstanceDescriptor {
  const char *label;
} WGPUInstanceDescriptor;

typedef struct WGPUBufferDescriptor {
  const char *label;
  WGPUFlags   usage;
  uint64_t    size;
  WGPUBool    mappedAtCreation;
} WGPUBufferDescriptor;

typedef struct WGPUTextureDescriptor {
  const char       *label;
  uint32_t          width;
  uint32_t          height;
  uint32_t          depthOrArrayLayers;
  uint32_t          mipLevelCount;
  WGPUTextureFormat format;
} WGPUTextureDescriptor;

typedef struct WGPUCommandEncoderDescriptor {
  const char *label;
} WGPUCommandEncoderDescriptor;

typedef struct WGPUCommandBufferDescriptor {
  const char *label;
} WGPUCommandBufferDescriptor;

typedef struct AosWgpuStatus {
  uint32_t abiVersion;
  uint32_t activeBackend;
  uint32_t liveHandles;
  uint32_t totalAllocations;
  uint32_t totalReleases;
  uint32_t validationErrors;
  uint32_t webgpuFunctionsImplemented;
  uint32_t webgpuFunctionsTotal;
  uint32_t isNativeGpuVerified;
  uint32_t shaderRoundTripVerified;
} AosWgpuStatus;

/* Core Instance / Adapter / Device / Queue lifecycle */
WGPU_EXPORT WGPUInstance wgpuCreateInstance(const WGPUInstanceDescriptor *descriptor);
WGPU_EXPORT void         wgpuInstanceAddRef(WGPUInstance instance);
WGPU_EXPORT void         wgpuInstanceRelease(WGPUInstance instance);

WGPU_EXPORT WGPUAdapter  wgpuInstanceRequestAdapterSync(WGPUInstance instance);
WGPU_EXPORT void         wgpuAdapterRelease(WGPUAdapter adapter);

WGPU_EXPORT WGPUDevice   wgpuAdapterRequestDeviceSync(WGPUAdapter adapter);
WGPU_EXPORT void         wgpuDeviceRelease(WGPUDevice device);
WGPU_EXPORT WGPUQueue    wgpuDeviceGetQueue(WGPUDevice device);
WGPU_EXPORT void         wgpuQueueRelease(WGPUQueue queue);

/* Buffer lifecycle & validation */
WGPU_EXPORT WGPUBuffer   wgpuDeviceCreateBuffer(WGPUDevice device, const WGPUBufferDescriptor *descriptor);
WGPU_EXPORT uint64_t     wgpuBufferGetSize(WGPUBuffer buffer);
WGPU_EXPORT WGPUFlags    wgpuBufferGetUsage(WGPUBuffer buffer);
WGPU_EXPORT WGPUStatus   wgpuQueueWriteBuffer(WGPUQueue queue, WGPUBuffer buffer, uint64_t offset, const void *data, size_t size);
WGPU_EXPORT void         wgpuBufferDestroy(WGPUBuffer buffer);
WGPU_EXPORT void         wgpuBufferRelease(WGPUBuffer buffer);

/* Texture & View lifecycle */
WGPU_EXPORT WGPUTexture     wgpuDeviceCreateTexture(WGPUDevice device, const WGPUTextureDescriptor *descriptor);
WGPU_EXPORT WGPUTextureView wgpuTextureCreateView(WGPUTexture texture);
WGPU_EXPORT void            wgpuTextureViewRelease(WGPUTextureView view);
WGPU_EXPORT void            wgpuTextureRelease(WGPUTexture texture);

/* Command Encoder & Buffer state machine */
WGPU_EXPORT WGPUCommandEncoder wgpuDeviceCreateCommandEncoder(WGPUDevice device, const WGPUCommandEncoderDescriptor *descriptor);
WGPU_EXPORT WGPUCommandBuffer  wgpuCommandEncoderFinish(WGPUCommandEncoder encoder, const WGPUCommandBufferDescriptor *descriptor);
WGPU_EXPORT void               wgpuCommandEncoderRelease(WGPUCommandEncoder encoder);
WGPU_EXPORT WGPUStatus         wgpuQueueSubmit(WGPUQueue queue, size_t commandCount, const WGPUCommandBuffer *commands);
WGPU_EXPORT void               wgpuCommandBufferRelease(WGPUCommandBuffer commandBuffer);

/* Honesty & telemetry introspection */
WGPU_EXPORT void aos_wgpu_get_status(AosWgpuStatus *out);
WGPU_EXPORT void aos_wgpu_reset_counters(void);

#ifdef __cplusplus
}
#endif

#endif /* AOS_WEBGPU_H_ */
