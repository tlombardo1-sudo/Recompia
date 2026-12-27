#include "vk_compat12.h"

#include <volk.h>

#include <vector>

namespace nxrt::gfx {
namespace {

VKAPI_ATTR void VKAPI_CALL copy_buffer2(VkCommandBuffer cb, const VkCopyBufferInfo2* info) {
    std::vector<VkBufferCopy> r;
    r.reserve(info->regionCount);
    for (uint32_t i = 0; i < info->regionCount; ++i) {
        const VkBufferCopy2& s = info->pRegions[i];
        r.push_back({s.srcOffset, s.dstOffset, s.size});
    }
    vkCmdCopyBuffer(cb, info->srcBuffer, info->dstBuffer, info->regionCount, r.data());
}

VKAPI_ATTR void VKAPI_CALL copy_image2(VkCommandBuffer cb, const VkCopyImageInfo2* info) {
    std::vector<VkImageCopy> r;
    r.reserve(info->regionCount);
    for (uint32_t i = 0; i < info->regionCount; ++i) {
        const VkImageCopy2& s = info->pRegions[i];
        r.push_back({s.srcSubresource, s.srcOffset, s.dstSubresource, s.dstOffset, s.extent});
    }
    vkCmdCopyImage(cb, info->srcImage, info->srcImageLayout, info->dstImage, info->dstImageLayout, info->regionCount, r.data());
}

VKAPI_ATTR void VKAPI_CALL blit_image2(VkCommandBuffer cb, const VkBlitImageInfo2* info) {
    std::vector<VkImageBlit> r;
    r.reserve(info->regionCount);
    for (uint32_t i = 0; i < info->regionCount; ++i) {
        const VkImageBlit2& s = info->pRegions[i];
        r.push_back({s.srcSubresource, {s.srcOffsets[0], s.srcOffsets[1]}, s.dstSubresource, {s.dstOffsets[0], s.dstOffsets[1]}});
    }
    vkCmdBlitImage(cb, info->srcImage, info->srcImageLayout, info->dstImage, info->dstImageLayout, info->regionCount, r.data(),
                   info->filter);
}

VKAPI_ATTR void VKAPI_CALL copy_buffer_to_image2(VkCommandBuffer cb, const VkCopyBufferToImageInfo2* info) {
    std::vector<VkBufferImageCopy> r;
    r.reserve(info->regionCount);
    for (uint32_t i = 0; i < info->regionCount; ++i) {
        const VkBufferImageCopy2& s = info->pRegions[i];
        r.push_back({s.bufferOffset, s.bufferRowLength, s.bufferImageHeight, s.imageSubresource, s.imageOffset, s.imageExtent});
    }
    vkCmdCopyBufferToImage(cb, info->srcBuffer, info->dstImage, info->dstImageLayout, info->regionCount, r.data());
}

VKAPI_ATTR void VKAPI_CALL copy_image_to_buffer2(VkCommandBuffer cb, const VkCopyImageToBufferInfo2* info) {
    std::vector<VkBufferImageCopy> r;
    r.reserve(info->regionCount);
    for (uint32_t i = 0; i < info->regionCount; ++i) {
        const VkBufferImageCopy2& s = info->pRegions[i];
        r.push_back({s.bufferOffset, s.bufferRowLength, s.bufferImageHeight, s.imageSubresource, s.imageOffset, s.imageExtent});
    }
    vkCmdCopyImageToBuffer(cb, info->srcImage, info->srcImageLayout, info->dstBuffer, info->regionCount, r.data());
}

VKAPI_ATTR void VKAPI_CALL resolve_image2(VkCommandBuffer cb, const VkResolveImageInfo2* info) {
    std::vector<VkImageResolve> r;
    r.reserve(info->regionCount);
    for (uint32_t i = 0; i < info->regionCount; ++i) {
        const VkImageResolve2& s = info->pRegions[i];
        r.push_back({s.srcSubresource, s.srcOffset, s.dstSubresource, s.dstOffset, s.extent});
    }
    vkCmdResolveImage(cb, info->srcImage, info->srcImageLayout, info->dstImage, info->dstImageLayout, info->regionCount, r.data());
}

}  // namespace

void install_vulkan12_fallbacks() {
    vkCmdBeginRendering = vkCmdBeginRenderingKHR;
    vkCmdEndRendering = vkCmdEndRenderingKHR;
    vkCmdPipelineBarrier2 = vkCmdPipelineBarrier2KHR;
    vkCmdWriteTimestamp2 = vkCmdWriteTimestamp2KHR;
    vkCmdSetEvent2 = vkCmdSetEvent2KHR;
    vkCmdResetEvent2 = vkCmdResetEvent2KHR;
    vkCmdWaitEvents2 = vkCmdWaitEvents2KHR;
    vkQueueSubmit2 = vkQueueSubmit2KHR;
    vkCmdCopyBuffer2 = copy_buffer2;
    vkCmdCopyImage2 = copy_image2;
    vkCmdBlitImage2 = blit_image2;
    vkCmdCopyBufferToImage2 = copy_buffer_to_image2;
    vkCmdCopyImageToBuffer2 = copy_image_to_buffer2;
    vkCmdResolveImage2 = resolve_image2;
}

}  // namespace nxrt::gfx
