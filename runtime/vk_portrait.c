// Portraits for simulated online's own notices (ui/menu.cpp draws the cards). The game's notice portrait is one 112 px cell of its face sheets, recolored with two colors from the member's
// look; sim_online.c (sim_portrait) asks the game's own code which cell and colors. Here a compute pass
// (shaders/portrait.comp) builds that portrait once into a sheet of our own, 8 x 8 cells, which the overlay samples like
// any image. The 64 cells hold the members seen most recently; a new one takes the cell used longest ago.
//
// The game's two face sheets are 1792 x 1008 textures in the texture cache (vk_texture_find_size): the faces and the
// region mask. The game loads the faces first, so the mask sits at the higher storage address (seen in every run so
// far; a wrong pick shows as a gray or striped face in the pictures, and the log names both). They are looked up again
// for every frame that builds portraits; their views are kept while the images stay the same (the sheets stay loaded
// for the session). A replaced image's old views are kept until shutdown: the present has its own fence, so a view
// it may still read can't be handed to vk_defer_view (freed by the game's timeline).
//
// Runs on the present thread: vk_portrait_cell from the overlay's layout, vk_portrait_record from gfx_present.c before
// the overlay's render pass of the same present, so a cell asked for in one frame shows from the next.
#include "vk.h"

#include <stdlib.h>
#include <string.h>

#include "cfg.h"
#include "host.h"
#include "portrait_spv.h"

enum { CELL = 112, COLS = 8, CELLS = COLS * COLS, SHEET = CELL * COLS, JOBS = 8 };

static struct {
    int tried, ok, logged;
    PFN_vkCmdPushDescriptorSetKHR push;
    VkDescriptorSetLayout dsl;
    VkPipelineLayout layout;
    VkPipeline pipe;
    VkSampler sampler;
    VkImage sheet;
    VmaAllocation alloc;
    VkImageView view;
    int sheet_fresh;                                   // still UNDEFINED: the first record moves it to GENERAL
    struct { int who, state; uint64_t used; } cell[CELLS];   // state: 0 free, 1 waiting, 2 ready
    struct { int cell, frame; float c1[4], c2[4]; } job[JOBS];
    VkImage src[2];                                    // the game's sheets the views below show (faces, mask)
    VkImageView src_view[2];
    VkImageView old[16];                               // views of sheets since replaced, freed at release
    int nold;
    int njob;
    uint64_t tick;
} P;

static int init(VkCtx *c) {
    P.tried = 1;
    P.push = (PFN_vkCmdPushDescriptorSetKHR)vkGetDeviceProcAddr(c->device, "vkCmdPushDescriptorSetKHR");
    if (!P.push) {
        rt_log("sim portraits: off (no VK_KHR_push_descriptor); notices show the BLADE emblem");
        return 0;
    }
    VkDescriptorSetLayoutBinding b[3] = {
        {.binding = 0, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1,
         .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT},
        {.binding = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .descriptorCount = 1,
         .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT},
        {.binding = 2, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .descriptorCount = 1,
         .stageFlags = VK_SHADER_STAGE_COMPUTE_BIT}};
    VkDescriptorSetLayoutCreateInfo dci = {.sType = VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO,
                                           .flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR,
                                           .bindingCount = 3, .pBindings = b};
    VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, 48};
    VkSamplerCreateInfo si = {.sType = VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .magFilter = VK_FILTER_LINEAR,
                              .minFilter = VK_FILTER_LINEAR, .mipmapMode = VK_SAMPLER_MIPMAP_MODE_NEAREST,
                              .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                              .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE,
                              .addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .maxLod = 0};
    if (vkCreateDescriptorSetLayout(c->device, &dci, NULL, &P.dsl) != VK_SUCCESS) return 0;
    VkPipelineLayoutCreateInfo li = {.sType = VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1,
                                     .pSetLayouts = &P.dsl, .pushConstantRangeCount = 1, .pPushConstantRanges = &pr};
    if (vkCreatePipelineLayout(c->device, &li, NULL, &P.layout) != VK_SUCCESS ||
        vkCreateSampler(c->device, &si, NULL, &P.sampler) != VK_SUCCESS)
        return 0;
    VkShaderModuleCreateInfo mi = {.sType = VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO, .codeSize = sizeof portrait_spv,
                                   .pCode = portrait_spv};
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkCreateShaderModule(c->device, &mi, NULL, &m) != VK_SUCCESS) return 0;
    VkComputePipelineCreateInfo ci = {.sType = VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO,
                                      .stage = {.sType = VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO,
                                                .stage = VK_SHADER_STAGE_COMPUTE_BIT, .module = m, .pName = "main"},
                                      .layout = P.layout};
    VkResult r = vkCreateComputePipelines(c->device, VK_NULL_HANDLE, 1, &ci, NULL, &P.pipe);
    vkDestroyShaderModule(c->device, m, NULL);
    if (r != VK_SUCCESS) return 0;
    VkImageCreateInfo ii = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D,
                            .format = VK_FORMAT_R8G8B8A8_UNORM, .extent = {SHEET, SHEET, 1}, .mipLevels = 1,
                            .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT, .tiling = VK_IMAGE_TILING_OPTIMAL,
                            .usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT};
    VmaAllocationCreateInfo ai = {.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    if (vmaCreateImage(c->vma, &ii, &ai, &P.sheet, &P.alloc, NULL) != VK_SUCCESS) {
        P.sheet = VK_NULL_HANDLE;
        return 0;
    }
    VkImageViewCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = P.sheet,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = VK_FORMAT_R8G8B8A8_UNORM,
                                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    if (vkCreateImageView(c->device, &vi, NULL, &P.view) != VK_SUCCESS) return 0;
    P.sheet_fresh = 1;
    rt_log("sim portraits: ready (%d cells of %d px)", CELLS, CELL);
    return P.ok = 1;
}

static void barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkPipelineStageFlags2 ss, VkAccessFlags2 sa,
                    VkPipelineStageFlags2 ds, VkAccessFlags2 da);

VkImageView vk_portrait_view(void) {
    VkCtx *c = vk_ctx();
    if (c && !P.tried) init(c);   // the overlay asks for the sheet before any portrait: make it now
    return P.ok ? P.view : VK_NULL_HANDLE;
}

// The game's division logo strip (720 x 80: eight logos in the game's division order, then the BLADE emblem) is only
// loaded while some screens are up (the Player List). The first time it is, a copy goes into an image of our own, so
// the cards show the logos for the rest of the session.
static struct { VkImage img; VmaAllocation alloc; VkImageView view; VkFormat fmt; int state; } L;   // state: 0 none,
                                                                                                    // 1 copy recorded
VkImageView vk_logo_view(void) { return L.state ? L.view : VK_NULL_HANDLE; }

static void logo_copy(VkCtx *c, VkCommandBuffer cb) {
    VkImage src;
    VkFormat fmt;
    uint64_t addr;
    if (L.state || !vk_texture_find_size(720, 80, 0, &src, &fmt, &addr)) return;
    VkImageCreateInfo ii = {.sType = VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO, .imageType = VK_IMAGE_TYPE_2D, .format = fmt,
                            .extent = {720, 80, 1}, .mipLevels = 1, .arrayLayers = 1, .samples = VK_SAMPLE_COUNT_1_BIT,
                            .tiling = VK_IMAGE_TILING_OPTIMAL,
                            .usage = VK_IMAGE_USAGE_TRANSFER_DST_BIT | VK_IMAGE_USAGE_SAMPLED_BIT};
    VmaAllocationCreateInfo ai = {.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE};
    if (vmaCreateImage(c->vma, &ii, &ai, &L.img, &L.alloc, NULL) != VK_SUCCESS) {
        L.img = VK_NULL_HANDLE, L.state = 2;   // no copy this session: the cards keep their colored dots
        return;
    }
    VkImageViewCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = L.img,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmt,
                                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    if (vkCreateImageView(c->device, &vi, NULL, &L.view) != VK_SUCCESS) {
        vmaDestroyImage(c->vma, L.img, L.alloc), L.img = VK_NULL_HANDLE, L.state = 2;
        return;
    }
    const VkPipelineStageFlags2 XF = VK_PIPELINE_STAGE_2_TRANSFER_BIT;
    barrier(cb, src, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, XF,
            VK_ACCESS_2_TRANSFER_READ_BIT);
    barrier(cb, L.img, VK_IMAGE_LAYOUT_UNDEFINED, VK_PIPELINE_STAGE_2_NONE, 0, XF, VK_ACCESS_2_TRANSFER_WRITE_BIT);
    VkImageCopy rg = {.srcSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .dstSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1},
                      .extent = {720, 80, 1}};
    vkCmdCopyImage(cb, src, VK_IMAGE_LAYOUT_GENERAL, L.img, VK_IMAGE_LAYOUT_GENERAL, 1, &rg);
    barrier(cb, L.img, VK_IMAGE_LAYOUT_GENERAL, XF, VK_ACCESS_2_TRANSFER_WRITE_BIT, VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    barrier(cb, src, VK_IMAGE_LAYOUT_GENERAL, XF, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0);
    L.fmt = fmt, L.state = 1;
    rt_log("sim portraits: division logos copied (storage 0x%llx, format %d)", (unsigned long long)addr, (int)fmt);
}

int vk_portrait_cell(int who, float uv[4]) {
    VkCtx *c = vk_ctx();
    if (!c) return 0;
    if (!P.tried) init(c);
    if (!P.ok || who < 0) return 0;
    P.tick++;
    int free_cell = -1, oldest = -1;
    for (int i = 0; i < CELLS; i++) {
        if (P.cell[i].state && P.cell[i].who == who) {
            P.cell[i].used = P.tick;
            if (P.cell[i].state != 2) return 0;
            float s = (float)CELL / SHEET;
            uv[0] = (float)(i % COLS) * s, uv[1] = (float)(i / COLS) * s, uv[2] = uv[0] + s, uv[3] = uv[1] + s;
            return 1;
        }
        if (!P.cell[i].state && free_cell < 0) free_cell = i;
        if (P.cell[i].state == 2 && (oldest < 0 || P.cell[i].used < P.cell[oldest].used)) oldest = i;
    }
    int frame;
    float c1[4], c2[4];
    if (P.njob == JOBS || !sim_portrait(who, &frame, c1, c2)) return 0;   // sim_online.c makes it on the game thread
    int k = free_cell >= 0 ? free_cell : oldest;
    if (k < 0 || frame < 0 || frame >= 16 * 9) return 0;
    P.cell[k].who = who, P.cell[k].state = 1, P.cell[k].used = P.tick;
    P.job[P.njob].cell = k, P.job[P.njob].frame = frame;
    memcpy(P.job[P.njob].c1, c1, sizeof c1), memcpy(P.job[P.njob].c2, c2, sizeof c2);
    P.njob++;
    return 0;
}

static void barrier(VkCommandBuffer cb, VkImage img, VkImageLayout from, VkPipelineStageFlags2 ss, VkAccessFlags2 sa,
                    VkPipelineStageFlags2 ds, VkAccessFlags2 da) {
    VkImageMemoryBarrier2 b = {.sType = VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2, .srcStageMask = ss, .srcAccessMask = sa,
                               .dstStageMask = ds, .dstAccessMask = da, .oldLayout = from,
                               .newLayout = VK_IMAGE_LAYOUT_GENERAL, .srcQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED,
                               .dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED, .image = img,
                               .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkDependencyInfo d = {.sType = VK_STRUCTURE_TYPE_DEPENDENCY_INFO, .imageMemoryBarrierCount = 1,
                          .pImageMemoryBarriers = &b};
    vkCmdPipelineBarrier2(cb, &d);
}

static VkImageView sheet_view_of(VkCtx *c, VkImage img, VkFormat fmt) {
    VkImageViewCreateInfo vi = {.sType = VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = img,
                                .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = fmt,
                                .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
    VkImageView v = VK_NULL_HANDLE;
    if (vkCreateImageView(c->device, &vi, NULL, &v) != VK_SUCCESS) return VK_NULL_HANDLE;
    return v;
}

// Region two's push scale: a value of the game's global shader constants our dump doesn't show. Measured against the
// game's own portrait of the same member (Teodor Kask's hair, 2026-11-27): 1.0 gave 0.171 for the game's 0.341,
// 1.6 gave 0.416, so 1.42. Test knob XCX_SIM_PORTRAIT_K tunes it.
static float push_scale(void) {
    static float k = -1;
    if (k < 0) { const char *e = cfg_get("XCX_SIM_PORTRAIT_K"); k = e && *e ? (float)atof(e) : 1.42f; }
    return k;
}

void vk_portrait_record(VkCommandBuffer cb) {
    VkCtx *c = vk_ctx();
    if (P.ok) logo_copy(c, cb);
    if (!P.ok || !P.njob) return;
    VkImage a[2];
    VkFormat f[2];
    uint64_t addr[2];
    if (!vk_texture_find_size(1792, 1008, 0, &a[0], &f[0], &addr[0]) ||
        !vk_texture_find_size(1792, 1008, 1, &a[1], &f[1], &addr[1]))
        return;   // the face sheets aren't loaded yet: the jobs wait
    int mi = addr[1] > addr[0];   // the mask: the higher storage address (see the top)
    VkImage faces = a[!mi], mask = a[mi];
    if (!P.logged) {
        P.logged = 1;
        rt_log("sim portraits: face sheet at 0x%llx, mask at 0x%llx", (unsigned long long)addr[!mi],
               (unsigned long long)addr[mi]);
    }
    VkImage want[2] = {faces, mask};
    VkFormat wf[2] = {f[!mi], f[mi]};
    for (int i = 0; i < 2; i++) {
        if (P.src[i] == want[i] && P.src_view[i]) continue;
        if (P.src_view[i]) {
            if (P.nold < 16) P.old[P.nold++] = P.src_view[i];   // else it leaks: a sheet replaced 16 times
        }
        P.src[i] = want[i];
        P.src_view[i] = sheet_view_of(c, want[i], wf[i]);
        if (!P.src_view[i]) {
            P.src[i] = VK_NULL_HANDLE;
            return;
        }
    }
    VkImageView fv = P.src_view[0], mv = P.src_view[1];
    const VkPipelineStageFlags2 CS = VK_PIPELINE_STAGE_2_COMPUTE_SHADER_BIT, FS = VK_PIPELINE_STAGE_2_FRAGMENT_SHADER_BIT;
    // the game's writes to its sheets become visible to the compute read; the overlay's earlier reads of our sheet
    // finish before this writes it
    barrier(cb, faces, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, CS,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    barrier(cb, mask, VK_IMAGE_LAYOUT_GENERAL, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, VK_ACCESS_2_MEMORY_WRITE_BIT, CS,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    barrier(cb, P.sheet, P.sheet_fresh ? VK_IMAGE_LAYOUT_UNDEFINED : VK_IMAGE_LAYOUT_GENERAL, FS,
            0, CS, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT);
    P.sheet_fresh = 0;
    VkDescriptorImageInfo fi = {P.sampler, fv, VK_IMAGE_LAYOUT_GENERAL}, ki = {P.sampler, mv, VK_IMAGE_LAYOUT_GENERAL},
                          oi = {VK_NULL_HANDLE, P.view, VK_IMAGE_LAYOUT_GENERAL};
    VkWriteDescriptorSet w[3] = {
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 0, .descriptorCount = 1,
         .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &fi},
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 1, .descriptorCount = 1,
         .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ki},
        {.sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstBinding = 2, .descriptorCount = 1,
         .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, .pImageInfo = &oi}};
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, P.pipe);
    rec_push(P.push, cb, VK_PIPELINE_BIND_POINT_COMPUTE, P.layout, 0, 3, w);
    for (int j = 0; j < P.njob; j++) {
        int k = P.job[j].cell, fr = P.job[j].frame;
        float pc[12];
        memcpy(pc, P.job[j].c1, 16), memcpy(pc + 4, P.job[j].c2, 16);
        pc[3] = push_scale();   // the first color's alpha isn't used: it carries region two's push scale
        pc[8] = (float)(fr % 16 * CELL) + 0.5f, pc[9] = (float)(fr / 16 * CELL) + 0.5f;   // the game's cell, a half
        pc[10] = (float)(k % COLS * CELL), pc[11] = (float)(k / COLS * CELL);                // texel in, as it reads it
        vkCmdPushConstants(cb, P.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, 48, pc);
        vkCmdDispatch(cb, CELL / 8, CELL / 8, 1);
        if (P.cell[k].state == 1) P.cell[k].state = 2;
    }
    P.njob = 0;
    barrier(cb, P.sheet, VK_IMAGE_LAYOUT_GENERAL, CS, VK_ACCESS_2_SHADER_STORAGE_WRITE_BIT, FS,
            VK_ACCESS_2_SHADER_SAMPLED_READ_BIT);
    // later submissions that write the game's sheets wait for this read
    barrier(cb, faces, VK_IMAGE_LAYOUT_GENERAL, CS, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0);
    barrier(cb, mask, VK_IMAGE_LAYOUT_GENERAL, CS, 0, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT, 0);
}

void vk_portrait_release(void) {
    VkCtx *c = vk_ctx();
    if (!c || !P.tried) return;
    if (P.view) vkDestroyImageView(c->device, P.view, NULL);
    if (L.view) vkDestroyImageView(c->device, L.view, NULL);
    if (L.img) vmaDestroyImage(c->vma, L.img, L.alloc);
    memset(&L, 0, sizeof L);
    for (int i = 0; i < 2; i++)
        if (P.src_view[i]) vkDestroyImageView(c->device, P.src_view[i], NULL);
    for (int i = 0; i < P.nold; i++) vkDestroyImageView(c->device, P.old[i], NULL);
    if (P.sheet) vmaDestroyImage(c->vma, P.sheet, P.alloc);
    if (P.pipe) vkDestroyPipeline(c->device, P.pipe, NULL);
    if (P.sampler) vkDestroySampler(c->device, P.sampler, NULL);
    if (P.layout) vkDestroyPipelineLayout(c->device, P.layout, NULL);
    if (P.dsl) vkDestroyDescriptorSetLayout(c->device, P.dsl, NULL);
    memset(&P, 0, sizeof P);
}
