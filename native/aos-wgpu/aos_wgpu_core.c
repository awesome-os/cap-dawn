/* SPDX-License-Identifier: BSD-3-Clause */
#define AOS_WGPU_BUILDING_DLL 1
#include "include/webgpu/webgpu.h"

#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

typedef enum AosHandleKind {
  AOS_KIND_FREE = 0,
  AOS_KIND_INSTANCE,
  AOS_KIND_ADAPTER,
  AOS_KIND_DEVICE,
  AOS_KIND_QUEUE,
  AOS_KIND_BUFFER,
  AOS_KIND_TEXTURE,
  AOS_KIND_TEXTURE_VIEW,
  AOS_KIND_COMMAND_ENCODER,
  AOS_KIND_COMMAND_BUFFER
} AosHandleKind;

typedef struct AosHandleSlot {
  _Atomic uint32_t kind;
  _Atomic uint32_t refcount;
  uint32_t         generation;
  uint32_t         flags;
  uint64_t         size;
  uint64_t         usage;
  uint32_t         width;
  uint32_t         height;
  uint32_t         depth;
  uint32_t         mip_levels;
  WGPUTextureFormat format;
  uint8_t          *cpu_bytes;
} AosHandleSlot;

/* Encode (index + 1) | (generation << 16) as opaque pointer for zero-malloc handle safety. */
static AosHandleSlot g_slots[AOS_WGPU_MAX_HANDLES];
static _Atomic uint32_t g_live_handles = 0;
static _Atomic uint32_t g_total_allocs = 0;
static _Atomic uint32_t g_total_releases = 0;
static _Atomic uint32_t g_validation_errors = 0;

static void *encode_handle(uint32_t index, uint32_t generation) {
  uintptr_t packed = ((uintptr_t)(generation & 0xFFFFu) << 16u) | (uintptr_t)(index + 1u);
  return (void *)packed;
}

static AosHandleSlot *decode_slot(const void *handle, AosHandleKind expected_kind) {
  if (!handle) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  uintptr_t packed = (uintptr_t)handle;
  uint32_t id = (uint32_t)(packed & 0xFFFFu);
  uint32_t gen = (uint32_t)((packed >> 16u) & 0xFFFFu);
  if (id == 0u || id > AOS_WGPU_MAX_HANDLES) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  AosHandleSlot *slot = &g_slots[id - 1u];
  uint32_t cur_kind = atomic_load_explicit(&slot->kind, memory_order_acquire);
  if (cur_kind != (uint32_t)expected_kind || slot->generation != gen) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  return slot;
}

static void *alloc_slot(AosHandleKind kind, AosHandleSlot **out_slot) {
  for (uint32_t i = 0; i < AOS_WGPU_MAX_HANDLES; i++) {
    uint32_t expected = (uint32_t)AOS_KIND_FREE;
    if (atomic_compare_exchange_strong_explicit(
            &g_slots[i].kind, &expected, (uint32_t)kind,
            memory_order_acq_rel, memory_order_acquire)) {
      AosHandleSlot *s = &g_slots[i];
      s->generation = (s->generation + 1u) & 0xFFFFu;
      if (s->generation == 0u) s->generation = 1u;
      s->flags = 0u;
      s->size = 0u;
      s->usage = 0u;
      s->width = 0u;
      s->height = 0u;
      s->depth = 0u;
      s->mip_levels = 0u;
      s->format = WGPUTextureFormat_Undefined;
      s->cpu_bytes = NULL;
      atomic_store_explicit(&s->refcount, 1u, memory_order_release);
      atomic_fetch_add(&g_live_handles, 1u);
      atomic_fetch_add(&g_total_allocs, 1u);
      if (out_slot) *out_slot = s;
      return encode_handle(i, s->generation);
    }
  }
  atomic_fetch_add(&g_validation_errors, 1u);
  return NULL;
}

static void addref_slot(void *handle, AosHandleKind kind) {
  AosHandleSlot *s = decode_slot(handle, kind);
  if (!s) return;
  atomic_fetch_add_explicit(&s->refcount, 1u, memory_order_relaxed);
}

static void release_slot(void *handle, AosHandleKind kind) {
  AosHandleSlot *s = decode_slot(handle, kind);
  if (!s) return;
  uint32_t prev = atomic_fetch_sub_explicit(&s->refcount, 1u, memory_order_acq_rel);
  if (prev == 1u) {
    if (s->cpu_bytes) {
      free(s->cpu_bytes);
      s->cpu_bytes = NULL;
    }
    atomic_store_explicit(&s->kind, (uint32_t)AOS_KIND_FREE, memory_order_release);
    atomic_fetch_sub(&g_live_handles, 1u);
    atomic_fetch_add(&g_total_releases, 1u);
  }
}

/* Instance / Adapter / Device / Queue */
WGPUInstance wgpuCreateInstance(const WGPUInstanceDescriptor *descriptor) {
  (void)descriptor;
  return (WGPUInstance)alloc_slot(AOS_KIND_INSTANCE, NULL);
}

void wgpuInstanceAddRef(WGPUInstance instance) {
  addref_slot(instance, AOS_KIND_INSTANCE);
}

void wgpuInstanceRelease(WGPUInstance instance) {
  release_slot(instance, AOS_KIND_INSTANCE);
}

WGPUAdapter wgpuInstanceRequestAdapterSync(WGPUInstance instance) {
  if (!decode_slot(instance, AOS_KIND_INSTANCE)) return NULL;
  return (WGPUAdapter)alloc_slot(AOS_KIND_ADAPTER, NULL);
}

void wgpuAdapterRelease(WGPUAdapter adapter) {
  release_slot(adapter, AOS_KIND_ADAPTER);
}

WGPUDevice wgpuAdapterRequestDeviceSync(WGPUAdapter adapter) {
  if (!decode_slot(adapter, AOS_KIND_ADAPTER)) return NULL;
  return (WGPUDevice)alloc_slot(AOS_KIND_DEVICE, NULL);
}

void wgpuDeviceRelease(WGPUDevice device) {
  release_slot(device, AOS_KIND_DEVICE);
}

WGPUQueue wgpuDeviceGetQueue(WGPUDevice device) {
  if (!decode_slot(device, AOS_KIND_DEVICE)) return NULL;
  return (WGPUQueue)alloc_slot(AOS_KIND_QUEUE, NULL);
}

void wgpuQueueRelease(WGPUQueue queue) {
  release_slot(queue, AOS_KIND_QUEUE);
}

/* Buffer */
WGPUBuffer wgpuDeviceCreateBuffer(WGPUDevice device, const WGPUBufferDescriptor *descriptor) {
  if (!decode_slot(device, AOS_KIND_DEVICE) || !descriptor) {
    if (!descriptor) atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  if (descriptor->size == 0u || descriptor->usage == WGPUBufferUsage_None) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  if ((descriptor->usage & WGPUBufferUsage_Uniform) != 0u &&
      (descriptor->size % AOS_WGPU_UNIFORM_ALIGN) != 0u) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  uint8_t *mem = NULL;
  if (descriptor->size <= (64u * 1024u * 1024u)) {
    mem = (uint8_t *)calloc(1u, (size_t)descriptor->size);
    if (!mem) {
      atomic_fetch_add(&g_validation_errors, 1u);
      return NULL;
    }
  }
  AosHandleSlot *s = NULL;
  WGPUBuffer buf = (WGPUBuffer)alloc_slot(AOS_KIND_BUFFER, &s);
  if (!buf) {
    free(mem);
    return NULL;
  }
  s->size = descriptor->size;
  s->usage = descriptor->usage;
  s->cpu_bytes = mem;
  return buf;
}

uint64_t wgpuBufferGetSize(WGPUBuffer buffer) {
  AosHandleSlot *s = decode_slot(buffer, AOS_KIND_BUFFER);
  return s ? s->size : 0u;
}

WGPUFlags wgpuBufferGetUsage(WGPUBuffer buffer) {
  AosHandleSlot *s = decode_slot(buffer, AOS_KIND_BUFFER);
  return s ? s->usage : 0u;
}

WGPUStatus wgpuQueueWriteBuffer(WGPUQueue queue, WGPUBuffer buffer, uint64_t offset, const void *data, size_t size) {
  if (!decode_slot(queue, AOS_KIND_QUEUE)) return WGPUStatus_Error;
  AosHandleSlot *b = decode_slot(buffer, AOS_KIND_BUFFER);
  if (!b || !data || (b->flags & 1u) != 0u) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return WGPUStatus_Error;
  }
  if ((b->usage & WGPUBufferUsage_CopyDst) == 0u) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return WGPUStatus_Error;
  }
  if (offset > b->size || (uint64_t)size > b->size - offset) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return WGPUStatus_Error;
  }
  if (b->cpu_bytes && size > 0u) {
    memcpy(b->cpu_bytes + offset, data, size);
  }
  return WGPUStatus_Success;
}

void wgpuBufferDestroy(WGPUBuffer buffer) {
  AosHandleSlot *s = decode_slot(buffer, AOS_KIND_BUFFER);
  if (!s) return;
  s->flags |= 1u; /* destroyed */
  if (s->cpu_bytes) {
    free(s->cpu_bytes);
    s->cpu_bytes = NULL;
  }
}

void wgpuBufferRelease(WGPUBuffer buffer) {
  release_slot(buffer, AOS_KIND_BUFFER);
}

/* Texture & View */
WGPUTexture wgpuDeviceCreateTexture(WGPUDevice device, const WGPUTextureDescriptor *descriptor) {
  if (!decode_slot(device, AOS_KIND_DEVICE) || !descriptor) {
    if (!descriptor) atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  if (descriptor->width == 0u || descriptor->height == 0u ||
      descriptor->depthOrArrayLayers == 0u || descriptor->mipLevelCount == 0u ||
      descriptor->format == WGPUTextureFormat_Undefined) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  AosHandleSlot *s = NULL;
  WGPUTexture tex = (WGPUTexture)alloc_slot(AOS_KIND_TEXTURE, &s);
  if (!tex) return NULL;
  s->width = descriptor->width;
  s->height = descriptor->height;
  s->depth = descriptor->depthOrArrayLayers;
  s->mip_levels = descriptor->mipLevelCount;
  s->format = descriptor->format;
  return tex;
}

WGPUTextureView wgpuTextureCreateView(WGPUTexture texture) {
  if (!decode_slot(texture, AOS_KIND_TEXTURE)) return NULL;
  return (WGPUTextureView)alloc_slot(AOS_KIND_TEXTURE_VIEW, NULL);
}

void wgpuTextureViewRelease(WGPUTextureView view) {
  release_slot(view, AOS_KIND_TEXTURE_VIEW);
}

void wgpuTextureRelease(WGPUTexture texture) {
  release_slot(texture, AOS_KIND_TEXTURE);
}

/* Command Encoder & Buffer */
WGPUCommandEncoder wgpuDeviceCreateCommandEncoder(WGPUDevice device, const WGPUCommandEncoderDescriptor *descriptor) {
  (void)descriptor;
  if (!decode_slot(device, AOS_KIND_DEVICE)) return NULL;
  return (WGPUCommandEncoder)alloc_slot(AOS_KIND_COMMAND_ENCODER, NULL);
}

WGPUCommandBuffer wgpuCommandEncoderFinish(WGPUCommandEncoder encoder, const WGPUCommandBufferDescriptor *descriptor) {
  (void)descriptor;
  AosHandleSlot *e = decode_slot(encoder, AOS_KIND_COMMAND_ENCODER);
  if (!e || (e->flags & 1u) != 0u) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return NULL;
  }
  e->flags |= 1u; /* finished — cannot finish twice */
  return (WGPUCommandBuffer)alloc_slot(AOS_KIND_COMMAND_BUFFER, NULL);
}

void wgpuCommandEncoderRelease(WGPUCommandEncoder encoder) {
  release_slot(encoder, AOS_KIND_COMMAND_ENCODER);
}

WGPUStatus wgpuQueueSubmit(WGPUQueue queue, size_t commandCount, const WGPUCommandBuffer *commands) {
  if (!decode_slot(queue, AOS_KIND_QUEUE)) return WGPUStatus_Error;
  if (commandCount > 0u && !commands) {
    atomic_fetch_add(&g_validation_errors, 1u);
    return WGPUStatus_Error;
  }
  for (size_t i = 0; i < commandCount; i++) {
    if (!decode_slot(commands[i], AOS_KIND_COMMAND_BUFFER)) return WGPUStatus_Error;
  }
  return WGPUStatus_Success;
}

void wgpuCommandBufferRelease(WGPUCommandBuffer commandBuffer) {
  release_slot(commandBuffer, AOS_KIND_COMMAND_BUFFER);
}

void aos_wgpu_get_status(AosWgpuStatus *out) {
  if (!out) return;
  out->abiVersion = 1u;
  out->activeBackend = AosWgpuBackend_None;
  out->liveHandles = atomic_load_explicit(&g_live_handles, memory_order_acquire);
  out->totalAllocations = atomic_load_explicit(&g_total_allocs, memory_order_acquire);
  out->totalReleases = atomic_load_explicit(&g_total_releases, memory_order_acquire);
  out->validationErrors = atomic_load_explicit(&g_validation_errors, memory_order_acquire);
  out->webgpuFunctionsImplemented = 22u;
  out->webgpuFunctionsTotal = 228u;
  out->isNativeGpuVerified = 0u;
  out->shaderRoundTripVerified = 0u;
}

void aos_wgpu_reset_counters(void) {
  atomic_store_explicit(&g_total_allocs, 0u, memory_order_release);
  atomic_store_explicit(&g_total_releases, 0u, memory_order_release);
  atomic_store_explicit(&g_validation_errors, 0u, memory_order_release);
}
