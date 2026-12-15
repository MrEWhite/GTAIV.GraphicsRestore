/*
 * GTAIV.GraphicsRestore - msaa: the resolve pass in Vulkan, on DXVK's Vulkan device.
 *
 * After the Xbox 360's 2x MSAA G-buffer pass the 360 copies sample 0 of each target and of the depth-stencil into
 * the G-buffer textures, and runs its edge pass on RT0 (msaa_spirv.h, tools/spv/build_msaa_spv.py). Here, in one
 * command buffer recorded once and put on DXVK's queue after the G-buffer pass:
 *   1. depth and stencil: sample 0 into the G-buffer depth texture, by a rendering that only resolves
 *      (VK_RESOLVE_MODE_SAMPLE_ZERO_BIT for both, no draw);
 *   2. the 2x colour targets DXVK drew into are copied into 2x images of our own: DXVK makes multisampled render
 *      targets without the sampled usage (it cannot be asked for one: its interop's CreateImage refuses
 *      multisampled images), so a shader cannot read them, and Vulkan resolves colour only by averaging.
 *      RT0, whose edge pass reads around each pixel, is copied whole. The other three, of which only sample 0 at
 *      the pixel is wanted, go through copies a band of the screen high (1 / VKR_BANDS of it), band after band:
 *      video memory for one whole target and three bands instead of four whole targets;
 *   3. per band, one draw over it writes the 4 G-buffer textures: sample 0 of each target, G-buffer 2's alpha the
 *      edge pass's code.
 * Every image of DXVK's is taken from the layout DXVK reported and put back into it; the barriers' first scopes
 * are all earlier work on the queue (ALL_COMMANDS), their second all later work.
 * Portable C: no Windows or game code (a test runs it against another Vulkan driver).
 */
#include "vk_resolve.h"

typedef vkr_u64 u64;
typedef vkr_u32 u32;
typedef int i32;

void *memset(void *dest, int value, unsigned long n);

#include "msaa_spirv.h"

/* ---------------------------------------------------------------- the Vulkan declarations used (vulkan_core.h) */
typedef void *VkDevice, *VkQueue, *VkCommandBuffer, *VkInstance, *VkPhysicalDevice;
typedef u64 VkImage, VkImageView, VkDeviceMemory, VkShaderModule, VkDescriptorSetLayout, VkPipelineLayout,
    VkPipeline, VkDescriptorPool, VkDescriptorSet, VkCommandPool, VkFence;

typedef struct { u32 aspect, base_mip, levels, base_layer, layers; } VkImageSubresourceRange;
typedef struct { u32 aspect, mip, base_layer, layers; } VkImageSubresourceLayers;
typedef struct {
    u32 sType; const void *pNext; u32 flags, imageType, format, w, h, d, mipLevels, arrayLayers, samples, tiling,
    usage, sharingMode, queueFamilyIndexCount; const u32 *pQueueFamilyIndices; u32 initialLayout;
} VkImageCreateInfo;
typedef struct { u64 size, alignment; u32 memoryTypeBits; } VkMemoryRequirements;
typedef struct { u32 sType; const void *pNext; u64 allocationSize; u32 memoryTypeIndex; } VkMemoryAllocateInfo;
typedef struct { u32 propertyFlags, heapIndex; } VkMemoryType;
typedef struct { u64 size; u32 flags; } VkMemoryHeap;
typedef struct { u32 memoryTypeCount; VkMemoryType memoryTypes[32]; u32 memoryHeapCount; VkMemoryHeap memoryHeaps[16]; }
    VkPhysicalDeviceMemoryProperties;
typedef struct {
    u32 sType; const void *pNext; u32 flags; VkImage image; u32 viewType, format, r, g, b, a;
    VkImageSubresourceRange range;
} VkImageViewCreateInfo;
typedef struct { u32 sType; const void *pNext; u32 flags; unsigned long codeSize; const u32 *pCode; }
    VkShaderModuleCreateInfo;
typedef struct { u32 binding, descriptorType, descriptorCount, stageFlags; const void *pImmutableSamplers; }
    VkDescriptorSetLayoutBinding;
typedef struct { u32 sType; const void *pNext; u32 flags, bindingCount; const VkDescriptorSetLayoutBinding *pBindings; }
    VkDescriptorSetLayoutCreateInfo;
typedef struct { u32 stageFlags, offset, size; } VkPushConstantRange;
typedef struct {
    u32 sType; const void *pNext; u32 flags, setLayoutCount; const VkDescriptorSetLayout *pSetLayouts;
    u32 pushConstantRangeCount; const VkPushConstantRange *pPushConstantRanges;
} VkPipelineLayoutCreateInfo;
typedef struct { u32 type, descriptorCount; } VkDescriptorPoolSize;
typedef struct { u32 sType; const void *pNext; u32 flags, maxSets, poolSizeCount; const VkDescriptorPoolSize *pPoolSizes; }
    VkDescriptorPoolCreateInfo;
typedef struct {
    u32 sType; const void *pNext; VkDescriptorPool descriptorPool; u32 descriptorSetCount;
    const VkDescriptorSetLayout *pSetLayouts;
} VkDescriptorSetAllocateInfo;
typedef struct { u64 sampler; VkImageView imageView; u32 imageLayout; } VkDescriptorImageInfo;
typedef struct {
    u32 sType; const void *pNext; VkDescriptorSet dstSet; u32 dstBinding, dstArrayElement, descriptorCount,
    descriptorType; const VkDescriptorImageInfo *pImageInfo; const void *pBufferInfo; const void *pTexelBufferView;
} VkWriteDescriptorSet;
typedef struct {
    u32 sType; const void *pNext; u32 flags, stage; VkShaderModule module; const char *pName;
    const void *pSpecializationInfo;
} VkPipelineShaderStageCreateInfo;
typedef struct { u32 sType; const void *pNext; u32 flags, vbdCount; const void *pVbd; u32 vadCount; const void *pVad; }
    VkPipelineVertexInputStateCreateInfo;
typedef struct { u32 sType; const void *pNext; u32 flags, topology, primitiveRestartEnable; }
    VkPipelineInputAssemblyStateCreateInfo;
typedef struct { u32 sType; const void *pNext; u32 flags, viewportCount; const void *pViewports; u32 scissorCount;
                 const void *pScissors; } VkPipelineViewportStateCreateInfo;
typedef struct {
    u32 sType; const void *pNext; u32 flags, depthClampEnable, rasterizerDiscardEnable, polygonMode, cullMode,
    frontFace, depthBiasEnable; float depthBiasConstantFactor, depthBiasClamp, depthBiasSlopeFactor, lineWidth;
} VkPipelineRasterizationStateCreateInfo;
typedef struct {
    u32 sType; const void *pNext; u32 flags, rasterizationSamples, sampleShadingEnable; float minSampleShading;
    const u32 *pSampleMask; u32 alphaToCoverageEnable, alphaToOneEnable;
} VkPipelineMultisampleStateCreateInfo;
typedef struct { u32 blendEnable, srcColor, dstColor, colorOp, srcAlpha, dstAlpha, alphaOp, colorWriteMask; }
    VkPipelineColorBlendAttachmentState;
typedef struct {
    u32 sType; const void *pNext; u32 flags, logicOpEnable, logicOp, attachmentCount;
    const VkPipelineColorBlendAttachmentState *pAttachments; float blendConstants[4];
} VkPipelineColorBlendStateCreateInfo;
typedef struct { u32 sType; const void *pNext; u32 flags, dynamicStateCount; const u32 *pDynamicStates; }
    VkPipelineDynamicStateCreateInfo;
typedef struct {
    u32 sType; const void *pNext; u32 viewMask, colorAttachmentCount; const u32 *pColorAttachmentFormats;
    u32 depthAttachmentFormat, stencilAttachmentFormat;
} VkPipelineRenderingCreateInfo;
typedef struct {
    u32 sType; const void *pNext; u32 flags, stageCount; const VkPipelineShaderStageCreateInfo *pStages;
    const VkPipelineVertexInputStateCreateInfo *pVertexInputState;
    const VkPipelineInputAssemblyStateCreateInfo *pInputAssemblyState; const void *pTessellationState;
    const VkPipelineViewportStateCreateInfo *pViewportState;
    const VkPipelineRasterizationStateCreateInfo *pRasterizationState;
    const VkPipelineMultisampleStateCreateInfo *pMultisampleState; const void *pDepthStencilState;
    const VkPipelineColorBlendStateCreateInfo *pColorBlendState; const VkPipelineDynamicStateCreateInfo *pDynamicState;
    VkPipelineLayout layout; u64 renderPass; u32 subpass; VkPipeline basePipelineHandle; i32 basePipelineIndex;
} VkGraphicsPipelineCreateInfo;
typedef struct { u32 sType; const void *pNext; u32 flags, queueFamilyIndex; } VkCommandPoolCreateInfo;
typedef struct { u32 sType; const void *pNext; VkCommandPool commandPool; u32 level, commandBufferCount; }
    VkCommandBufferAllocateInfo;
typedef struct { u32 sType; const void *pNext; u32 flags; const void *pInheritanceInfo; } VkCommandBufferBeginInfo;
typedef struct {
    u32 sType; const void *pNext; u32 srcAccessMask, dstAccessMask, oldLayout, newLayout, srcQueueFamilyIndex,
    dstQueueFamilyIndex; VkImage image; VkImageSubresourceRange range;
} VkImageMemoryBarrier;
typedef struct { VkImageSubresourceLayers src; i32 sx, sy, sz; VkImageSubresourceLayers dst; i32 dx, dy, dz; u32 w, h, d; }
    VkImageCopy;
typedef struct {
    u32 sType; const void *pNext; VkImageView imageView; u32 imageLayout, resolveMode; VkImageView resolveImageView;
    u32 resolveImageLayout, loadOp, storeOp; u32 clearValue[4];
} VkRenderingAttachmentInfo;
typedef struct {
    u32 sType; const void *pNext; u32 flags; i32 x, y; u32 w, h; u32 layerCount, viewMask, colorAttachmentCount;
    const VkRenderingAttachmentInfo *pColorAttachments, *pDepthAttachment, *pStencilAttachment;
} VkRenderingInfo;
typedef struct { float x, y, w, h, minDepth, maxDepth; } VkViewport;
typedef struct { i32 x, y; u32 w, h; } VkRect2D;
typedef struct {
    u32 sType; const void *pNext; u32 waitSemaphoreCount; const void *pWaitSemaphores; const u32 *pWaitDstStageMask;
    u32 commandBufferCount; const VkCommandBuffer *pCommandBuffers; u32 signalSemaphoreCount;
    const void *pSignalSemaphores;
} VkSubmitInfo;

/* values */
#define LAYOUT_UNDEFINED 0
#define LAYOUT_COLOR_ATTACHMENT 2
#define LAYOUT_DEPTH_STENCIL_ATTACHMENT 3
#define LAYOUT_SHADER_READ 5
#define LAYOUT_TRANSFER_SRC 6
#define LAYOUT_TRANSFER_DST 7
#define ASPECT_COLOR 1
#define ASPECT_DEPTH_STENCIL 6
#define STAGE_FRAGMENT_SHADER 0x80
#define STAGE_COLOR_OUTPUT 0x400
#define STAGE_TRANSFER 0x1000
#define STAGE_ALL 0x10000
#define ACCESS_SHADER_READ 0x20
#define ACCESS_COLOR_WRITE 0x100
#define ACCESS_DEPTH_READ 0x200
#define ACCESS_DEPTH_WRITE 0x400
#define ACCESS_TRANSFER_READ 0x800
#define ACCESS_TRANSFER_WRITE 0x1000
#define ACCESS_MEMORY_READ 0x8000
#define ACCESS_MEMORY_WRITE 0x10000
#define QUEUE_FAMILY_IGNORED 0xffffffffu

/* ---------------------------------------------------------------- functions */
typedef i32 (VKR_API *PFN_create)(VkDevice, const void *, const void *, u64 *);
typedef void (VKR_API *PFN_destroy)(VkDevice, u64, const void *);
typedef void (VKR_API *PFN_mem_req)(VkDevice, VkImage, VkMemoryRequirements *);
typedef i32 (VKR_API *PFN_bind)(VkDevice, VkImage, VkDeviceMemory, u64);
typedef i32 (VKR_API *PFN_pipelines)(VkDevice, u64, u32, const VkGraphicsPipelineCreateInfo *, const void *, VkPipeline *);
typedef i32 (VKR_API *PFN_alloc_sets)(VkDevice, const VkDescriptorSetAllocateInfo *, VkDescriptorSet *);
typedef void (VKR_API *PFN_update_sets)(VkDevice, u32, const VkWriteDescriptorSet *, u32, const void *);
typedef i32 (VKR_API *PFN_alloc_cbs)(VkDevice, const VkCommandBufferAllocateInfo *, VkCommandBuffer *);
typedef i32 (VKR_API *PFN_begin)(VkCommandBuffer, const VkCommandBufferBeginInfo *);
typedef i32 (VKR_API *PFN_end)(VkCommandBuffer);
typedef void (VKR_API *PFN_barrier)(VkCommandBuffer, u32, u32, u32, u32, const void *, u32, const void *, u32,
                                    const VkImageMemoryBarrier *);
typedef void (VKR_API *PFN_copy)(VkCommandBuffer, VkImage, u32, VkImage, u32, u32, const VkImageCopy *);
typedef void (VKR_API *PFN_begin_rendering)(VkCommandBuffer, const VkRenderingInfo *);
typedef void (VKR_API *PFN_end_rendering)(VkCommandBuffer);
typedef void (VKR_API *PFN_bind_pipeline)(VkCommandBuffer, u32, VkPipeline);
typedef void (VKR_API *PFN_bind_sets)(VkCommandBuffer, u32, VkPipelineLayout, u32, u32, const VkDescriptorSet *, u32,
                                      const u32 *);
typedef void (VKR_API *PFN_viewport)(VkCommandBuffer, u32, u32, const VkViewport *);
typedef void (VKR_API *PFN_scissor)(VkCommandBuffer, u32, u32, const VkRect2D *);
typedef void (VKR_API *PFN_push)(VkCommandBuffer, VkPipelineLayout, u32, u32, u32, const void *);
typedef void (VKR_API *PFN_draw)(VkCommandBuffer, u32, u32, u32, u32);
typedef i32 (VKR_API *PFN_submit)(VkQueue, u32, const VkSubmitInfo *, VkFence);
typedef void (VKR_API *PFN_mem_props)(VkPhysicalDevice, VkPhysicalDeviceMemoryProperties *);
typedef void (VKR_API *PFN_free_cbs)(VkDevice, VkCommandPool, u32, const VkCommandBuffer *);

struct vkr {
    VkDevice dev;
    vkr_targets t;
    VkImage own[4];                                   /* [0] the size of the targets, [1]-[3] a band high */
    u32 band_height;
    VkDeviceMemory mem[4];
    VkImageView own_view[4], dst_view[4], ms_depth_view, dst_depth_view;
    VkShaderModule vs, fs;
    VkDescriptorSetLayout set_layout;
    VkPipelineLayout layout;
    VkPipeline pipeline;
    VkDescriptorPool pool;
    VkDescriptorSet set;
    VkCommandPool cmd_pool;
    VkCommandBuffer cmd;
    u64 memory;
    PFN_destroy destroy_image, free_memory, destroy_view, destroy_module, destroy_set_layout, destroy_layout,
        destroy_pipeline, destroy_pool, destroy_cmd_pool;
    PFN_submit submit;
};

static vkr g_vkr;                                     /* one at a time */
static int g_vkr_used;

#define LOAD(var, type, name)                                                                                      \
    type var = (type)gdpa(dev, name);                                                                              \
    if (!var) {                                                                                                    \
        *why = "Vulkan function " name " missing";                                                                 \
        goto fail;                                                                                                 \
    }

static VkImageMemoryBarrier barrier(VkImage image, u32 aspect, u32 old_layout, u32 new_layout, u32 src, u32 dst) {
    VkImageMemoryBarrier b;
    memset(&b, 0, sizeof b);
    b.sType = 45;
    b.srcAccessMask = src;
    b.dstAccessMask = dst;
    b.oldLayout = old_layout;
    b.newLayout = new_layout;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = QUEUE_FAMILY_IGNORED;
    b.image = image;
    b.range.aspect = aspect;
    b.range.levels = 1;
    b.range.layers = 1;
    return b;
}

vkr *vkr_create(void *instance, void *physical_device, void *device, u32 queue_family, vkr_get_proc gipa,
                const vkr_targets *t, const char **why) {
    *why = "";
    if (g_vkr_used) {
        *why = "a resolve pass exists already";
        return 0;
    }
    vkr *r = &g_vkr;
    memset(r, 0, sizeof *r);
    VkDevice dev = device;
    r->dev = dev;
    r->t = *t;
    typedef vkr_void_fn (VKR_API *PFN_gdpa)(VkDevice, const char *);
    PFN_gdpa gdpa = (PFN_gdpa)gipa(instance, "vkGetDeviceProcAddr");
    PFN_mem_props mem_props = (PFN_mem_props)gipa(instance, "vkGetPhysicalDeviceMemoryProperties");
    if (!gdpa || !mem_props) {
        *why = "vkGetDeviceProcAddr / vkGetPhysicalDeviceMemoryProperties missing";
        return 0;
    }
    g_vkr_used = 1;
    LOAD(create_image, PFN_create, "vkCreateImage");
    LOAD(destroy_image, PFN_destroy, "vkDestroyImage");
    LOAD(mem_req, PFN_mem_req, "vkGetImageMemoryRequirements");
    LOAD(alloc_mem, PFN_create, "vkAllocateMemory");
    LOAD(free_memory, PFN_destroy, "vkFreeMemory");
    LOAD(bind, PFN_bind, "vkBindImageMemory");
    LOAD(create_view, PFN_create, "vkCreateImageView");
    LOAD(destroy_view, PFN_destroy, "vkDestroyImageView");
    LOAD(create_module, PFN_create, "vkCreateShaderModule");
    LOAD(destroy_module, PFN_destroy, "vkDestroyShaderModule");
    LOAD(create_set_layout, PFN_create, "vkCreateDescriptorSetLayout");
    LOAD(destroy_set_layout, PFN_destroy, "vkDestroyDescriptorSetLayout");
    LOAD(create_layout, PFN_create, "vkCreatePipelineLayout");
    LOAD(destroy_layout, PFN_destroy, "vkDestroyPipelineLayout");
    LOAD(create_pipelines, PFN_pipelines, "vkCreateGraphicsPipelines");
    LOAD(destroy_pipeline, PFN_destroy, "vkDestroyPipeline");
    LOAD(create_pool, PFN_create, "vkCreateDescriptorPool");
    LOAD(destroy_pool, PFN_destroy, "vkDestroyDescriptorPool");
    LOAD(alloc_sets, PFN_alloc_sets, "vkAllocateDescriptorSets");
    LOAD(update_sets, PFN_update_sets, "vkUpdateDescriptorSets");
    LOAD(create_cmd_pool, PFN_create, "vkCreateCommandPool");
    LOAD(destroy_cmd_pool, PFN_destroy, "vkDestroyCommandPool");
    LOAD(alloc_cbs, PFN_alloc_cbs, "vkAllocateCommandBuffers");
    LOAD(begin, PFN_begin, "vkBeginCommandBuffer");
    LOAD(end, PFN_end, "vkEndCommandBuffer");
    LOAD(cmd_barrier, PFN_barrier, "vkCmdPipelineBarrier");
    LOAD(cmd_copy, PFN_copy, "vkCmdCopyImage");
    LOAD(cmd_bind_pipeline, PFN_bind_pipeline, "vkCmdBindPipeline");
    LOAD(cmd_bind_sets, PFN_bind_sets, "vkCmdBindDescriptorSets");
    LOAD(cmd_viewport, PFN_viewport, "vkCmdSetViewport");
    LOAD(cmd_scissor, PFN_scissor, "vkCmdSetScissor");
    LOAD(cmd_push, PFN_push, "vkCmdPushConstants");
    LOAD(cmd_draw, PFN_draw, "vkCmdDraw");
    LOAD(submit, PFN_submit, "vkQueueSubmit");
    /* dynamic rendering: Vulkan 1.3 (DXVK needs it), or the extension's names */
    PFN_begin_rendering cmd_begin_rendering = (PFN_begin_rendering)gdpa(dev, "vkCmdBeginRendering");
    PFN_end_rendering cmd_end_rendering = (PFN_end_rendering)gdpa(dev, "vkCmdEndRendering");
    if (!cmd_begin_rendering || !cmd_end_rendering) {
        cmd_begin_rendering = (PFN_begin_rendering)gdpa(dev, "vkCmdBeginRenderingKHR");
        cmd_end_rendering = (PFN_end_rendering)gdpa(dev, "vkCmdEndRenderingKHR");
    }
    if (!cmd_begin_rendering || !cmd_end_rendering) {
        *why = "dynamic rendering (vkCmdBeginRendering) missing";
        goto fail;
    }
    r->destroy_image = destroy_image;
    r->free_memory = free_memory;
    r->destroy_view = destroy_view;
    r->destroy_module = destroy_module;
    r->destroy_set_layout = destroy_set_layout;
    r->destroy_layout = destroy_layout;
    r->destroy_pipeline = destroy_pipeline;
    r->destroy_pool = destroy_pool;
    r->destroy_cmd_pool = destroy_cmd_pool;
    r->submit = submit;

    /* own 2x copies of the colour targets, readable by a shader: RT0 whole, the others a band high */
    r->band_height = (t->height + VKR_BANDS - 1) / VKR_BANDS;
    VkPhysicalDeviceMemoryProperties props;
    memset(&props, 0, sizeof props);
    mem_props(physical_device, &props);
    for (u32 k = 0; k < 4; k++) {
        VkImageCreateInfo ci;
        memset(&ci, 0, sizeof ci);
        ci.sType = 14;
        ci.imageType = 1;                             /* 2D */
        ci.format = t->ms[k].format;
        ci.w = t->width;
        ci.h = k == 0 ? t->height : r->band_height;
        ci.d = 1;
        ci.mipLevels = 1;
        ci.arrayLayers = 1;
        ci.samples = 2;
        ci.tiling = 0;                                /* optimal */
        ci.usage = 0x2 | 0x4;                         /* transfer dst, sampled */
        ci.initialLayout = LAYOUT_UNDEFINED;
        if (create_image(dev, &ci, 0, &r->own[k])) {
            *why = "vkCreateImage (own 2x copy) failed";
            goto fail;
        }
        VkMemoryRequirements req;
        mem_req(dev, r->own[k], &req);
        u32 type = 32;
        for (u32 i = 0; i < props.memoryTypeCount && type == 32; i++)
            if ((req.memoryTypeBits & (1u << i)) && (props.memoryTypes[i].propertyFlags & 1)) type = i;
        if (type == 32) {
            *why = "no device-local memory type for the 2x copies";
            goto fail;
        }
        VkMemoryAllocateInfo ai;
        memset(&ai, 0, sizeof ai);
        ai.sType = 5;
        ai.allocationSize = req.size;
        ai.memoryTypeIndex = type;
        if (alloc_mem(dev, &ai, 0, &r->mem[k])) {
            *why = "vkAllocateMemory (own 2x copy) failed (out of video memory?)";
            goto fail;
        }
        r->memory += req.size;
        if (bind(dev, r->own[k], r->mem[k], 0)) {
            *why = "vkBindImageMemory failed";
            goto fail;
        }
    }

    /* views */
    {
        VkImageViewCreateInfo vi;
        memset(&vi, 0, sizeof vi);
        vi.sType = 15;
        vi.viewType = 1;
        vi.range.levels = 1;
        vi.range.layers = 1;
        for (u32 k = 0; k < 4; k++) {
            vi.image = r->own[k];
            vi.format = t->ms[k].format;
            vi.range.aspect = ASPECT_COLOR;
            if (create_view(dev, &vi, 0, &r->own_view[k])) goto view_fail;
            vi.image = t->dst[k].image;
            vi.format = t->dst[k].format;
            if (create_view(dev, &vi, 0, &r->dst_view[k])) goto view_fail;
        }
        vi.range.aspect = ASPECT_DEPTH_STENCIL;
        vi.image = t->ms_depth.image;
        vi.format = t->ms_depth.format;
        if (create_view(dev, &vi, 0, &r->ms_depth_view)) goto view_fail;
        vi.image = t->dst_depth.image;
        vi.format = t->dst_depth.format;
        if (create_view(dev, &vi, 0, &r->dst_depth_view)) goto view_fail;
    }

    /* shaders, descriptor set (4 sampled 2x images), pipeline */
    {
        VkShaderModuleCreateInfo mi;
        memset(&mi, 0, sizeof mi);
        mi.sType = 16;
        mi.codeSize = sizeof g_spv_vertex;
        mi.pCode = g_spv_vertex;
        if (create_module(dev, &mi, 0, &r->vs)) {
            *why = "vkCreateShaderModule (vertex) failed";
            goto fail;
        }
        mi.codeSize = sizeof g_spv_fragment;
        mi.pCode = g_spv_fragment;
        if (create_module(dev, &mi, 0, &r->fs)) {
            *why = "vkCreateShaderModule (fragment) failed";
            goto fail;
        }
        VkDescriptorSetLayoutBinding bindings[4];
        memset(bindings, 0, sizeof bindings);
        for (u32 k = 0; k < 4; k++) {
            bindings[k].binding = k;
            bindings[k].descriptorType = 2;           /* sampled image */
            bindings[k].descriptorCount = 1;
            bindings[k].stageFlags = 0x10;            /* fragment */
        }
        VkDescriptorSetLayoutCreateInfo li;
        memset(&li, 0, sizeof li);
        li.sType = 32;
        li.bindingCount = 4;
        li.pBindings = bindings;
        if (create_set_layout(dev, &li, 0, &r->set_layout)) {
            *why = "vkCreateDescriptorSetLayout failed";
            goto fail;
        }
        VkPushConstantRange pcr = {0x10, 0, 12};      /* fragment: the last texel (x, y), the band's first row */
        VkPipelineLayoutCreateInfo pli;
        memset(&pli, 0, sizeof pli);
        pli.sType = 30;
        pli.setLayoutCount = 1;
        pli.pSetLayouts = &r->set_layout;
        pli.pushConstantRangeCount = 1;
        pli.pPushConstantRanges = &pcr;
        if (create_layout(dev, &pli, 0, &r->layout)) {
            *why = "vkCreatePipelineLayout failed";
            goto fail;
        }
        VkDescriptorPoolSize ps = {2, 4};
        VkDescriptorPoolCreateInfo dpi;
        memset(&dpi, 0, sizeof dpi);
        dpi.sType = 33;
        dpi.maxSets = 1;
        dpi.poolSizeCount = 1;
        dpi.pPoolSizes = &ps;
        if (create_pool(dev, &dpi, 0, &r->pool)) {
            *why = "vkCreateDescriptorPool failed";
            goto fail;
        }
        VkDescriptorSetAllocateInfo dai;
        memset(&dai, 0, sizeof dai);
        dai.sType = 34;
        dai.descriptorPool = r->pool;
        dai.descriptorSetCount = 1;
        dai.pSetLayouts = &r->set_layout;
        if (alloc_sets(dev, &dai, &r->set)) {
            *why = "vkAllocateDescriptorSets failed";
            goto fail;
        }
        VkDescriptorImageInfo ii[4];
        VkWriteDescriptorSet w[4];
        memset(ii, 0, sizeof ii);
        memset(w, 0, sizeof w);
        for (u32 k = 0; k < 4; k++) {
            ii[k].imageView = r->own_view[k];
            ii[k].imageLayout = LAYOUT_SHADER_READ;
            w[k].sType = 35;
            w[k].dstSet = r->set;
            w[k].dstBinding = k;
            w[k].descriptorCount = 1;
            w[k].descriptorType = 2;
            w[k].pImageInfo = &ii[k];
        }
        update_sets(dev, 4, w, 0, 0);

        VkPipelineShaderStageCreateInfo st[2];
        memset(st, 0, sizeof st);
        st[0].sType = st[1].sType = 18;
        st[0].stage = 1;
        st[0].module = r->vs;
        st[0].pName = "main";
        st[1].stage = 0x10;
        st[1].module = r->fs;
        st[1].pName = "main";
        VkPipelineVertexInputStateCreateInfo vis;
        memset(&vis, 0, sizeof vis);
        vis.sType = 19;
        VkPipelineInputAssemblyStateCreateInfo ia;
        memset(&ia, 0, sizeof ia);
        ia.sType = 20;
        ia.topology = 3;                              /* triangle list */
        VkPipelineViewportStateCreateInfo vps;
        memset(&vps, 0, sizeof vps);
        vps.sType = 22;
        vps.viewportCount = 1;
        vps.scissorCount = 1;
        VkPipelineRasterizationStateCreateInfo rs;
        memset(&rs, 0, sizeof rs);
        rs.sType = 23;
        rs.lineWidth = 1.0f;
        VkPipelineMultisampleStateCreateInfo ms;
        memset(&ms, 0, sizeof ms);
        ms.sType = 24;
        ms.rasterizationSamples = 1;
        VkPipelineColorBlendAttachmentState ba[4];
        memset(ba, 0, sizeof ba);
        for (u32 k = 0; k < 4; k++) ba[k].colorWriteMask = 0xf;
        VkPipelineColorBlendStateCreateInfo cb;
        memset(&cb, 0, sizeof cb);
        cb.sType = 26;
        cb.attachmentCount = 4;
        cb.pAttachments = ba;
        u32 dyn[2] = {0, 1};                          /* viewport, scissor */
        VkPipelineDynamicStateCreateInfo ds;
        memset(&ds, 0, sizeof ds);
        ds.sType = 27;
        ds.dynamicStateCount = 2;
        ds.pDynamicStates = dyn;
        u32 formats[4] = {t->dst[0].format, t->dst[1].format, t->dst[2].format, t->dst[3].format};
        VkPipelineRenderingCreateInfo pri;
        memset(&pri, 0, sizeof pri);
        pri.sType = 1000044002;
        pri.colorAttachmentCount = 4;
        pri.pColorAttachmentFormats = formats;
        VkGraphicsPipelineCreateInfo gp;
        memset(&gp, 0, sizeof gp);
        gp.sType = 28;
        gp.pNext = &pri;
        gp.stageCount = 2;
        gp.pStages = st;
        gp.pVertexInputState = &vis;
        gp.pInputAssemblyState = &ia;
        gp.pViewportState = &vps;
        gp.pRasterizationState = &rs;
        gp.pMultisampleState = &ms;
        gp.pColorBlendState = &cb;
        gp.pDynamicState = &ds;
        gp.layout = r->layout;
        gp.basePipelineIndex = -1;
        if (create_pipelines(dev, 0, 1, &gp, 0, &r->pipeline)) {
            *why = "vkCreateGraphicsPipelines failed";
            goto fail;
        }
    }

    /* the command buffer, recorded once; submitted each frame (simultaneous use: no wait for the last one) */
    {
        VkCommandPoolCreateInfo cpi;
        memset(&cpi, 0, sizeof cpi);
        cpi.sType = 39;
        cpi.queueFamilyIndex = queue_family;
        if (create_cmd_pool(dev, &cpi, 0, &r->cmd_pool)) {
            *why = "vkCreateCommandPool failed";
            goto fail;
        }
        VkCommandBufferAllocateInfo cai;
        memset(&cai, 0, sizeof cai);
        cai.sType = 40;
        cai.commandPool = r->cmd_pool;
        cai.level = 0;
        cai.commandBufferCount = 1;
        if (alloc_cbs(dev, &cai, &r->cmd)) {
            *why = "vkAllocateCommandBuffers failed";
            goto fail;
        }
        VkCommandBufferBeginInfo bi;
        memset(&bi, 0, sizeof bi);
        bi.sType = 42;
        bi.flags = 4;                                 /* simultaneous use */
        if (begin(r->cmd, &bi)) {
            *why = "vkBeginCommandBuffer failed";
            goto fail;
        }
        VkCommandBuffer c = r->cmd;
        const u32 any_write = ACCESS_MEMORY_WRITE, any = ACCESS_MEMORY_READ | ACCESS_MEMORY_WRITE;
        VkImageMemoryBarrier b[12];
        /* 1: DXVK's 2x targets -> transfer source (until the end); the G-buffer textures -> colour attachments (all
           of each is written: old contents dropped); the depth-stencils -> attachments; our RT0 copy -> transfer
           destination */
        for (u32 k = 0; k < 4; k++) {
            b[k] = barrier(t->ms[k].image, ASPECT_COLOR, t->ms[k].layout, LAYOUT_TRANSFER_SRC, any_write,
                           ACCESS_TRANSFER_READ);
            b[4 + k] = barrier(t->dst[k].image, ASPECT_COLOR, LAYOUT_UNDEFINED, LAYOUT_COLOR_ATTACHMENT, 0,
                               ACCESS_COLOR_WRITE);
        }
        b[8] = barrier(t->ms_depth.image, ASPECT_DEPTH_STENCIL, t->ms_depth.layout, LAYOUT_DEPTH_STENCIL_ATTACHMENT,
                       any_write, ACCESS_DEPTH_READ | ACCESS_DEPTH_WRITE | ACCESS_COLOR_WRITE);
        b[9] = barrier(t->dst_depth.image, ASPECT_DEPTH_STENCIL, LAYOUT_UNDEFINED, LAYOUT_DEPTH_STENCIL_ATTACHMENT,
                       0, ACCESS_DEPTH_WRITE | ACCESS_COLOR_WRITE);
        b[10] = barrier(r->own[0], ASPECT_COLOR, LAYOUT_UNDEFINED, LAYOUT_TRANSFER_DST, 0, ACCESS_TRANSFER_WRITE);
        cmd_barrier(c, STAGE_ALL, STAGE_ALL, 0, 0, 0, 0, 0, 11, b);

        /* 2: depth and stencil, sample 0 (a rendering with nothing drawn, only its resolve) */
        VkRenderingAttachmentInfo da;
        memset(&da, 0, sizeof da);
        da.sType = 1000044001;
        da.imageView = r->ms_depth_view;
        da.imageLayout = LAYOUT_DEPTH_STENCIL_ATTACHMENT;
        da.resolveMode = 1;                           /* sample zero */
        da.resolveImageView = r->dst_depth_view;
        da.resolveImageLayout = LAYOUT_DEPTH_STENCIL_ATTACHMENT;
        da.loadOp = 0;                                /* load */
        da.storeOp = 0;                               /* store */
        VkRenderingInfo ri;
        memset(&ri, 0, sizeof ri);
        ri.sType = 1000044000;
        ri.w = t->width;
        ri.h = t->height;
        ri.layerCount = 1;
        ri.pDepthAttachment = &da;
        ri.pStencilAttachment = &da;
        cmd_begin_rendering(c, &ri);
        cmd_end_rendering(c);

        /* 3: RT0 whole into our copy, for the shader */
        VkImageCopy region;
        memset(&region, 0, sizeof region);
        region.src.aspect = region.dst.aspect = ASPECT_COLOR;
        region.src.layers = region.dst.layers = 1;
        region.w = t->width;
        region.h = t->height;
        region.d = 1;
        cmd_copy(c, t->ms[0].image, LAYOUT_TRANSFER_SRC, r->own[0], LAYOUT_TRANSFER_DST, 1, &region);
        b[0] = barrier(r->own[0], ASPECT_COLOR, LAYOUT_TRANSFER_DST, LAYOUT_SHADER_READ, ACCESS_TRANSFER_WRITE,
                       ACCESS_SHADER_READ);
        cmd_barrier(c, STAGE_TRANSFER, STAGE_ALL, 0, 0, 0, 0, 0, 1, b);

        /* 4: band after band: RT1-3's rows of the band into our band copies, then the draw over the band into the 4
           G-buffer textures (every pixel of the band is written: nothing loaded) */
        VkRenderingAttachmentInfo ca[4];
        memset(ca, 0, sizeof ca);
        for (u32 k = 0; k < 4; k++) {
            ca[k].sType = 1000044001;
            ca[k].imageView = r->dst_view[k];
            ca[k].imageLayout = LAYOUT_COLOR_ATTACHMENT;
            ca[k].loadOp = 2;                         /* don't care (within the band, the rendering's area) */
            ca[k].storeOp = 0;
        }
        VkViewport vp = {0.0f, 0.0f, (float)t->width, (float)t->height, 0.0f, 1.0f};
        for (u32 y = 0; y < t->height; y += r->band_height) {
            u32 rows = t->height - y < r->band_height ? t->height - y : r->band_height;
            for (u32 k = 1; k < 4; k++)               /* what the band copies held (the last band) is dropped */
                b[k - 1] = barrier(r->own[k], ASPECT_COLOR, LAYOUT_UNDEFINED, LAYOUT_TRANSFER_DST, ACCESS_SHADER_READ,
                                   ACCESS_TRANSFER_WRITE);
            cmd_barrier(c, STAGE_ALL, STAGE_TRANSFER, 0, 0, 0, 0, 0, 3, b);
            region.sy = (i32)y;
            region.h = rows;
            for (u32 k = 1; k < 4; k++)
                cmd_copy(c, t->ms[k].image, LAYOUT_TRANSFER_SRC, r->own[k], LAYOUT_TRANSFER_DST, 1, &region);
            for (u32 k = 1; k < 4; k++)
                b[k - 1] = barrier(r->own[k], ASPECT_COLOR, LAYOUT_TRANSFER_DST, LAYOUT_SHADER_READ,
                                   ACCESS_TRANSFER_WRITE, ACCESS_SHADER_READ);
            cmd_barrier(c, STAGE_TRANSFER, STAGE_ALL, 0, 0, 0, 0, 0, 3, b);
            memset(&ri, 0, sizeof ri);
            ri.sType = 1000044000;
            ri.y = (i32)y;
            ri.w = t->width;
            ri.h = rows;
            ri.layerCount = 1;
            ri.colorAttachmentCount = 4;
            ri.pColorAttachments = ca;
            cmd_begin_rendering(c, &ri);
            cmd_bind_pipeline(c, 0, r->pipeline);
            cmd_bind_sets(c, 0, r->layout, 0, 1, &r->set, 0, 0);
            VkRect2D sc = {0, (i32)y, t->width, rows};
            cmd_viewport(c, 0, 1, &vp);
            cmd_scissor(c, 0, 1, &sc);
            i32 constants[3] = {(i32)t->width - 1, (i32)t->height - 1, (i32)y};
            cmd_push(c, r->layout, 0x10, 0, sizeof constants, constants);
            cmd_draw(c, 3, 1, 0, 0);
            cmd_end_rendering(c);
        }

        /* 5: everything of DXVK's back into its layouts, for all later work */
        for (u32 k = 0; k < 4; k++) {
            b[k] = barrier(t->ms[k].image, ASPECT_COLOR, LAYOUT_TRANSFER_SRC, t->ms[k].layout, ACCESS_TRANSFER_READ,
                           any);
            b[4 + k] = barrier(t->dst[k].image, ASPECT_COLOR, LAYOUT_COLOR_ATTACHMENT, t->dst[k].layout,
                               ACCESS_COLOR_WRITE, any);
        }
        b[8] = barrier(t->ms_depth.image, ASPECT_DEPTH_STENCIL, LAYOUT_DEPTH_STENCIL_ATTACHMENT, t->ms_depth.layout,
                       ACCESS_DEPTH_WRITE | ACCESS_COLOR_WRITE, any);
        b[9] = barrier(t->dst_depth.image, ASPECT_DEPTH_STENCIL, LAYOUT_DEPTH_STENCIL_ATTACHMENT, t->dst_depth.layout,
                       ACCESS_DEPTH_WRITE | ACCESS_COLOR_WRITE, any);
        cmd_barrier(c, STAGE_ALL, STAGE_ALL, 0, 0, 0, 0, 0, 10, b);
        if (end(c)) {
            *why = "vkEndCommandBuffer failed";
            goto fail;
        }
    }
    return r;

view_fail:
    *why = "vkCreateImageView failed";
fail:
    vkr_destroy(r);
    return 0;
}

int vkr_submit(vkr *r, void *queue) {
    VkSubmitInfo si;
    memset(&si, 0, sizeof si);
    si.sType = 4;
    si.commandBufferCount = 1;
    si.pCommandBuffers = &r->cmd;
    return r->submit(queue, 1, &si, 0) == 0;
}

static int same_image(const vkr_image *a, const vkr_image *b) {
    return a->image == b->image && a->layout == b->layout && a->format == b->format;
}

int vkr_matches(const vkr *r, const vkr_targets *t) {
    if (r->t.width != t->width || r->t.height != t->height || !same_image(&r->t.ms_depth, &t->ms_depth) ||
        !same_image(&r->t.dst_depth, &t->dst_depth))
        return 0;
    for (u32 k = 0; k < 4; k++)
        if (!same_image(&r->t.ms[k], &t->ms[k]) || !same_image(&r->t.dst[k], &t->dst[k])) return 0;
    return 1;
}

vkr_u64 vkr_memory(const vkr *r) {
    return r->memory;
}

void vkr_destroy(vkr *r) {
    if (!r) return;
    VkDevice d = r->dev;
    if (r->destroy_cmd_pool && r->cmd_pool) r->destroy_cmd_pool(d, r->cmd_pool, 0);    /* frees the buffer too */
    if (r->destroy_pipeline && r->pipeline) r->destroy_pipeline(d, r->pipeline, 0);
    if (r->destroy_pool && r->pool) r->destroy_pool(d, r->pool, 0);
    if (r->destroy_layout && r->layout) r->destroy_layout(d, r->layout, 0);
    if (r->destroy_set_layout && r->set_layout) r->destroy_set_layout(d, r->set_layout, 0);
    if (r->destroy_module) {
        if (r->vs) r->destroy_module(d, r->vs, 0);
        if (r->fs) r->destroy_module(d, r->fs, 0);
    }
    if (r->destroy_view) {
        for (u32 k = 0; k < 4; k++) {
            if (r->own_view[k]) r->destroy_view(d, r->own_view[k], 0);
            if (r->dst_view[k]) r->destroy_view(d, r->dst_view[k], 0);
        }
        if (r->ms_depth_view) r->destroy_view(d, r->ms_depth_view, 0);
        if (r->dst_depth_view) r->destroy_view(d, r->dst_depth_view, 0);
    }
    for (u32 k = 0; k < 4; k++) {
        if (r->destroy_image && r->own[k]) r->destroy_image(d, r->own[k], 0);
        if (r->free_memory && r->mem[k]) r->free_memory(d, r->mem[k], 0);
    }
    memset(r, 0, sizeof *r);
    g_vkr_used = 0;
}
