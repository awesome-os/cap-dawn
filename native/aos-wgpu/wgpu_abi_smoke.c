/* SPDX-License-Identifier: BSD-3-Clause */
#include "include/webgpu/webgpu.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

int main(void) {
  aos_wgpu_reset_counters();

  WGPUInstance inst = wgpuCreateInstance(NULL);
  assert(inst != NULL);
  wgpuInstanceAddRef(inst);
  wgpuInstanceRelease(inst);

  WGPUAdapter adapter = wgpuInstanceRequestAdapterSync(inst);
  assert(adapter != NULL);
  WGPUDevice device = wgpuAdapterRequestDeviceSync(adapter);
  assert(device != NULL);
  WGPUQueue queue = wgpuDeviceGetQueue(device);
  assert(queue != NULL);

  /* Uniform buffer must reject unaligned size */
  WGPUBufferDescriptor bad_uniform = {
    .label = "bad-uniform",
    .usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst,
    .size = 128u,
    .mappedAtCreation = 0u
  };
  assert(wgpuDeviceCreateBuffer(device, &bad_uniform) == NULL);

  /* Valid 256-byte uniform buffer + bounds check */
  WGPUBufferDescriptor good_uniform = {
    .label = "good-uniform",
    .usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst,
    .size = 256u,
    .mappedAtCreation = 0u
  };
  WGPUBuffer buf = wgpuDeviceCreateBuffer(device, &good_uniform);
  assert(buf != NULL);
  assert(wgpuBufferGetSize(buf) == 256u);
  uint32_t data[4] = { 1u, 2u, 3u, 4u };
  assert(wgpuQueueWriteBuffer(queue, buf, 0u, data, sizeof(data)) == WGPUStatus_Success);
  assert(wgpuQueueWriteBuffer(queue, buf, 250u, data, sizeof(data)) == WGPUStatus_Error);
  wgpuBufferDestroy(buf);
  assert(wgpuQueueWriteBuffer(queue, buf, 0u, data, sizeof(data)) == WGPUStatus_Error);
  wgpuBufferRelease(buf);

  /* Stale handle must be rejected */
  assert(wgpuBufferGetSize(buf) == 0u);

  /* Texture + View */
  WGPUTextureDescriptor td = {
    .label = "rgba8",
    .width = 64u,
    .height = 64u,
    .depthOrArrayLayers = 1u,
    .mipLevelCount = 1u,
    .format = WGPUTextureFormat_RGBA8Unorm
  };
  WGPUTexture tex = wgpuDeviceCreateTexture(device, &td);
  assert(tex != NULL);
  WGPUTextureView view = wgpuTextureCreateView(tex);
  assert(view != NULL);
  wgpuTextureViewRelease(view);
  wgpuTextureRelease(tex);

  /* Command Encoder double-finish rejection */
  WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(device, NULL);
  assert(enc != NULL);
  WGPUCommandBuffer cb = wgpuCommandEncoderFinish(enc, NULL);
  assert(cb != NULL);
  assert(wgpuCommandEncoderFinish(enc, NULL) == NULL);
  assert(wgpuQueueSubmit(queue, 1u, &cb) == WGPUStatus_Success);
  wgpuCommandBufferRelease(cb);
  wgpuCommandEncoderRelease(enc);

  /* Release remaining handles and prove leakCount == 0 */
  wgpuQueueRelease(queue);
  wgpuDeviceRelease(device);
  wgpuAdapterRelease(adapter);
  wgpuInstanceRelease(inst);

  AosWgpuStatus st;
  aos_wgpu_get_status(&st);
  assert(st.liveHandles == 0u);
  assert(st.totalAllocations == st.totalReleases);
  assert(st.isNativeGpuVerified == 0u);
  assert(st.shaderRoundTripVerified == 0u);

  printf("{\"ok\":true,\"liveHandles\":%u,\"allocs\":%u,\"releases\":%u,"
         "\"validationErrorsCaught\":%u,\"webgpuFunctionsImplemented\":%u,"
         "\"webgpuFunctionsTotal\":%u,\"isNativeGpuVerified\":false,"
         "\"shaderRoundTripVerified\":false}\n",
         st.liveHandles, st.totalAllocations, st.totalReleases,
         st.validationErrors, st.webgpuFunctionsImplemented,
         st.webgpuFunctionsTotal);
  return 0;
}
