// Frame generation "auto" (frame_gen = auto): pictures made between the game's from its last two finished ones, one for
// each refresh of the display, so a game at 60 fps shows 240 on a 240 Hz screen.
//
// From Inhale (https://github.com/mario-ttide/Inhale @ 3330b3ab, v0.9.1, GPL-3.0-or-later), gpu/vk/vk_framegen.cpp: its
// Auto mode. Copyright (C) 2026 the Inhale contributors, the Longshot contributors, NotRexed and the Hookshot
// contributors. framegen_auto.h and fg_copy.comp are its own files; auto_slots, the images, the passes, the sets and the
// display thread are its code on this runtime's helpers. The motion search and the blend (steps 1 to 3) are not its own:
//   1. each frame is copied (it may be drawn over next frame) and reduced to a pyramid of lumas, half size and down;
//   2. the motion as seen from halfway between the two frames, from the coarsest level to the finest: a vector per 8x8
//      (the camera's own motion, exact for what stands in the world, is one of those tried: vk_dlaa.c mv_pass)
//      pixels to an eighth of a texel, the last pair's vectors tried too, each level followed by a vector median; a
//      change of scene is told by what is left;
//   3. each picture at time t: the last frame moved forward along t and the new one back along 1 - t, blended, each pixel
//      with the vector around it for which the two agree best. So the motion is even: a quarter of it at t 0.25;
//   4. the display thread submits a set's copies into the window at once and presents each at its refresh's time, one
//      game frame behind the game.
// What differs: a frame's place on the timeline is the pacer's display time (nvn_api_obj.c), the time the game steps its
// world by, where Inhale takes the hand-over to its render thread; the overload guard goes without GPU times (it then
// judges by the frame rate and the presents); the fixed multipliers and the other makers are left out.
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>

#include "fg_cam_spv.h"
#include "fg_copy_spv.h"
#include "fg_cut_spv.h"
#include "fg_flow_spv.h"
#include "fg_luma_spv.h"
#include "fg_median_spv.h"
#include "fg_synth_spv.h"
#include "framegen_auto.h"
#include "hdr_encode_spv.h"
#include "fgauto_time.h"
#include "vk_fgauto.h"

extern "C" {
#include "cfg.h"
#include "gfx.h"
#include "host.h"
#include "platform/platform.h"
#include "tex.h"
#include "vk.h"
#include "vk_fg.h"
double gfx_window_refresh_hz(void);
int64_t gfx_window_vblank_ns(void);
}

namespace {

namespace fa = mkwvk::framegen_auto;

constexpr int kMaxMult = 5;   // target_cap's most, and one: a late game frame leaves the next interval a refresh more
constexpr int kSets = 3;      // one shown, one waiting its place on the line, one being made
constexpr int kLevels = 5;    // of the pyramid: the coarsest at 1/32
constexpr int kFrameRing = kSets + 1;   // the sets' game frames and the last one
constexpr VkFormat kSdr = VK_FORMAT_R8G8B8A8_UNORM, kPq = VK_FORMAT_A2B10G10R10_UNORM_PACK32;   // the pictures; HDR: PQ codes

struct Img { VkImage image; VmaAllocation alloc; VkImageView view; };
struct Pipe { VkDescriptorSetLayout set; VkPipelineLayout layout; VkPipeline pipe; };
struct OutSet {
    Img frame[kMaxMult];
    VkImage show[kMaxMult];     // frame[k], or the game's own in fg.frames[game_ring]
    int64_t due[kMaxMult];
    bool game[kMaxMult];
    int shown, game_ring;
    int64_t step, frame_ns;     // the game's frame time over shown, and whole
    int64_t extra_ns;           // the GPU's delay its times have (g_late_ns then)
    bool feeds;                 // not after a long game frame: its lateness is not the GPU's
    bool busy;
    VkCommandBuffer cb;
    VkFence done;
    VkImageView src_view;       // the game's window texture, read by cb
    int shot[kMaxMult];         // ACR_FG_SHOTS: the slot of each picture, -1 none
};
struct State {
    bool tried, failed, thread;
    uint32_t w, h;
    int mult;
    VkFormat color;             // the pictures': kSdr or kPq
    Pipe camera, copy, encode, luma, flow, median, cut, synth;
    VkSampler nearest, linear;
    VkCommandPool pool;
    PFN_vkCmdPushDescriptorSetKHR push;
    Img frames[kFrameRing], lumas[2][kLevels], flows[2][kLevels], cut_out, cam;   // flows: found, then their median
    bool fresh;                 // the images are not in GENERAL yet
    OutSet sets[kSets];
    int cur, prev_ring, next_set;
    bool have_prev;
    int64_t last_at, game_ns, slot_next;
    fa::AutoGuard guard;
    OutSet *recorded;
    // under mu: busy, game_ring and the queue
    PlatMutex mu;
    PlatCond cv;
    OutSet *jobs[kSets];
    int njobs;
} fg;
int32_t g_live, g_shown = 1, g_pace_bad;
int64_t g_late_ns;   // the delay past one game frame that the GPU asks for (pace_delay): the display thread writes it

// ACR_FG_SHOTS=<world seconds>:<count>:<folder> (testing): from that time on, the next count pictures the display
// thread is given, in order, as PNGs <folder>/NNN-<game|made>-<t>.png, with their times in times.csv
struct Shots {
    int state, n, taken, done;   // state: 0 not read, 1 armed, 2 off or written
    double from;
    char dir[400];
    VkBuffer buf;
    VmaAllocation mem;
    uint8_t *ptr;
    int frame;   // the game frame's number
    struct { float t; bool game; int frame; int64_t due, at; } *of;
} sh;

void full_barrier(VkCommandBuffer cb) {
    VkMemoryBarrier2 mb = {VK_STRUCTURE_TYPE_MEMORY_BARRIER_2, nullptr, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                           VK_ACCESS_2_MEMORY_WRITE_BIT, VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT,
                           VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT};
    VkDependencyInfo di = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    di.memoryBarrierCount = 1, di.pMemoryBarriers = &mb;
    vkCmdPipelineBarrier2(cb, &di);
}

void to_general(VkCommandBuffer cb, VkImage image) {
    VkImageMemoryBarrier2 b = {VK_STRUCTURE_TYPE_IMAGE_MEMORY_BARRIER_2};
    b.srcStageMask = b.dstStageMask = VK_PIPELINE_STAGE_2_ALL_COMMANDS_BIT;
    b.dstAccessMask = VK_ACCESS_2_MEMORY_READ_BIT | VK_ACCESS_2_MEMORY_WRITE_BIT;
    b.oldLayout = VK_IMAGE_LAYOUT_UNDEFINED, b.newLayout = VK_IMAGE_LAYOUT_GENERAL;
    b.srcQueueFamilyIndex = b.dstQueueFamilyIndex = VK_QUEUE_FAMILY_IGNORED;
    b.image = image, b.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    VkDependencyInfo d = {VK_STRUCTURE_TYPE_DEPENDENCY_INFO};
    d.imageMemoryBarrierCount = 1, d.pImageMemoryBarriers = &b;
    vkCmdPipelineBarrier2(cb, &d);
}

bool make_view(VkImage image, VkFormat f, VkImageView *out, bool sampled = false) {
    VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO};
    const VkImageViewUsageCreateInfo use = {VK_STRUCTURE_TYPE_IMAGE_VIEW_USAGE_CREATE_INFO, nullptr, VK_IMAGE_USAGE_SAMPLED_BIT};
    if (sampled) vi.pNext = &use;   // the game's picture: its format may take no storage
    vi.image = image, vi.viewType = VK_IMAGE_VIEW_TYPE_2D, vi.format = f;
    vi.subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
    if (vkCreateImageView(vk_ctx()->device, &vi, nullptr, out) == VK_SUCCESS) return true;
    *out = VK_NULL_HANDLE;
    return false;
}

void drop_img(Img &i) {
    if (i.view) vkDestroyImageView(vk_ctx()->device, i.view, nullptr);
    if (i.image) vmaDestroyImage(vk_ctx()->vma, i.image, i.alloc);
    i = {};
}

bool make_img(Img &i, uint32_t w, uint32_t h, VkFormat f) {
    VkImageCreateInfo ci = {VK_STRUCTURE_TYPE_IMAGE_CREATE_INFO};
    ci.imageType = VK_IMAGE_TYPE_2D, ci.format = f, ci.extent = {w, h, 1}, ci.mipLevels = ci.arrayLayers = 1;
    ci.samples = VK_SAMPLE_COUNT_1_BIT;
    ci.usage = VK_IMAGE_USAGE_STORAGE_BIT | VK_IMAGE_USAGE_SAMPLED_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT |
               VK_IMAGE_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo ai = {};
    ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_DEVICE;
    if (vmaCreateImage(vk_ctx()->vma, &ci, &ai, &i.image, &i.alloc, nullptr) != VK_SUCCESS) {
        i = {};
        return false;
    }
    if (make_view(i.image, f, &i.view)) return true;
    drop_img(i);
    return false;
}

bool make_pipe(Pipe &p, const uint32_t *code, size_t bytes, int samplers, uint32_t push) {   // samplers, then one image
    VkDevice d = vk_ctx()->device;
    VkDescriptorSetLayoutBinding b[6] = {};
    for (int i = 0; i <= samplers; i++)
        b[i] = {(uint32_t)i, i < samplers ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE, 1,
                VK_SHADER_STAGE_COMPUTE_BIT, nullptr};
    VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO};
    li.flags = VK_DESCRIPTOR_SET_LAYOUT_CREATE_PUSH_DESCRIPTOR_BIT_KHR;
    li.bindingCount = (uint32_t)samplers + 1, li.pBindings = b;
    if (vkCreateDescriptorSetLayout(d, &li, nullptr, &p.set) != VK_SUCCESS) return false;
    VkPushConstantRange pr = {VK_SHADER_STAGE_COMPUTE_BIT, 0, push};
    VkPipelineLayoutCreateInfo pi = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO};
    pi.setLayoutCount = 1, pi.pSetLayouts = &p.set, pi.pushConstantRangeCount = push ? 1 : 0, pi.pPushConstantRanges = &pr;
    if (vkCreatePipelineLayout(d, &pi, nullptr, &p.layout) != VK_SUCCESS) return false;
    VkShaderModuleCreateInfo mi = {VK_STRUCTURE_TYPE_SHADER_MODULE_CREATE_INFO};
    mi.codeSize = bytes, mi.pCode = code;
    VkShaderModule m = VK_NULL_HANDLE;
    if (vkCreateShaderModule(d, &mi, nullptr, &m) != VK_SUCCESS) return false;
    VkComputePipelineCreateInfo ci = {VK_STRUCTURE_TYPE_COMPUTE_PIPELINE_CREATE_INFO};
    ci.stage = {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, nullptr, 0, VK_SHADER_STAGE_COMPUTE_BIT, m, "main", nullptr};
    ci.layout = p.layout;
    VkResult r = vkCreateComputePipelines(d, VK_NULL_HANDLE, 1, &ci, nullptr, &p.pipe);
    vkDestroyShaderModule(d, m, nullptr);
    return r == VK_SUCCESS;
}

// Once. A failure leaves the mode off for the session (what was made stays until the process ends).
bool init() {
    if (fg.tried) return !fg.failed;
    fg.tried = fg.failed = true;
    VkCtx *c = vk_ctx();
    fg.push = (PFN_vkCmdPushDescriptorSetKHR)vkGetDeviceProcAddr(c->device, "vkCmdPushDescriptorSetKHR");
    VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO};
    si.addressModeU = si.addressModeV = si.addressModeW = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE;
    si.maxLod = 0.25f;
    VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO};
    pi.flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, pi.queueFamilyIndex = c->gfx_family;
    bool ok = fg.push && make_pipe(fg.camera, fg_cam_spv, sizeof fg_cam_spv, 1, 8) &&
              make_pipe(fg.copy, fg_copy_spv, sizeof fg_copy_spv, 1, 16) &&
              make_pipe(fg.encode, hdr_encode_spv, sizeof hdr_encode_spv, 1, 48) &&
              make_pipe(fg.luma, fg_luma_spv, sizeof fg_luma_spv, 1, 4) &&
              make_pipe(fg.flow, fg_flow_spv, sizeof fg_flow_spv, 5, 8) &&
              make_pipe(fg.median, fg_median_spv, sizeof fg_median_spv, 1, 0) &&
              make_pipe(fg.cut, fg_cut_spv, sizeof fg_cut_spv, 1, 0) &&
              make_pipe(fg.synth, fg_synth_spv, sizeof fg_synth_spv, 5, 4) &&
              vkCreateSampler(c->device, &si, nullptr, &fg.nearest) == VK_SUCCESS;
    si.magFilter = si.minFilter = VK_FILTER_LINEAR;
    ok = ok && vkCreateSampler(c->device, &si, nullptr, &fg.linear) == VK_SUCCESS &&
         vkCreateCommandPool(c->device, &pi, nullptr, &fg.pool) == VK_SUCCESS;
    for (OutSet &s : fg.sets) {
        VkCommandBufferAllocateInfo ai = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, nullptr, fg.pool,
                                          VK_COMMAND_BUFFER_LEVEL_PRIMARY, 1};
        VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, nullptr, VK_FENCE_CREATE_SIGNALED_BIT};
        ok = ok && vkAllocateCommandBuffers(c->device, &ai, &s.cb) == VK_SUCCESS &&
             vkCreateFence(c->device, &fi, nullptr, &s.done) == VK_SUCCESS;
    }
    fg.failed = !ok;
    if (ok) rt_log("fg: auto: a picture for each refresh of the display");
    else rt_log("fg: auto: its pipelines could not be made; off");
    return ok;
}

// The pictures wanted a second, in thousandths: the display's refreshes, or the number frame_gen gives when it is lower
int refresh_mhz() {
    const int mhz = (int)(gfx_window_refresh_hz() * 1000 + 0.5), want = atoi(cfg_value("ACR_FRAME_GEN")) * 1000;
    return want > 0 && want < mhz ? want : mhz;
}

void drop_size() {   // the device idle, no set busy
    vk_present_forget();   // the picture shown again in a pause is one of these
    for (Img &i : fg.frames) drop_img(i);
    for (int i = 0; i < 2; i++)
        for (int l = 0; l < kLevels; l++) drop_img(fg.lumas[i][l]), drop_img(fg.flows[i][l]);
    drop_img(fg.cut_out), drop_img(fg.cam);
    for (OutSet &s : fg.sets)
        for (Img &i : s.frame) drop_img(i);
    fg.w = fg.h = 0, fg.mult = 0;
    fg.have_prev = false;
}

uint32_t level(uint32_t n, int l) { return (n + (2u << l) - 1) >> (l + 1); }   // the size of level l of n pixels
uint32_t cells(uint32_t n, int l) { return (level(n, l) + 3) / 4; }            // and of its vectors, one for 4x4 texels

bool ensure_size(uint32_t w, uint32_t h, VkFormat color) {
    int mult = fa::target_cap(refresh_mhz(), 0) + 1;
    if (fg.w == w && fg.h == h && fg.mult == mult && fg.color == color) return true;
    vk_fgauto_drain();
    vk_queue_lock();
    vkDeviceWaitIdle(vk_ctx()->device);
    vk_queue_unlock();
    drop_size();
    bool ok = make_img(fg.cut_out, 1, 1, VK_FORMAT_R16_SFLOAT) && make_img(fg.cam, w, h, VK_FORMAT_R16G16_SFLOAT);
    for (Img &i : fg.frames) ok = ok && make_img(i, w, h, color);
    for (int l = 0; l < kLevels; l++)
        for (int i = 0; i < 2; i++)
            ok = ok && make_img(fg.lumas[i][l], level(w, l), level(h, l), VK_FORMAT_R16_SFLOAT) &&
                 make_img(fg.flows[i][l], cells(w, l), cells(h, l), VK_FORMAT_R16G16B16A16_SFLOAT);
    for (OutSet &s : fg.sets)
        for (int k = 0; k < mult; k++) ok = ok && make_img(s.frame[k], w, h, color);
    if (!ok) {
        drop_size();
        fg.failed = true;
        rt_log("fg: auto: no memory for its pictures (%ux%u); off", w, h);
        return false;
    }
    fg.w = w, fg.h = h, fg.mult = mult, fg.color = color, fg.fresh = true;
    return true;
}

// One pass over w x h in 8x8 groups: the sampled views in order, then the image written
void pass(VkCommandBuffer cb, const Pipe &p, std::initializer_list<VkDescriptorImageInfo> in, VkImageView out, uint32_t w,
          uint32_t h, const void *push = nullptr, uint32_t push_bytes = 0) {
    VkDescriptorImageInfo ii[6];
    VkWriteDescriptorSet ws[6] = {};
    uint32_t n = 0;
    for (const VkDescriptorImageInfo &i : in) ii[n++] = i;
    ii[n++] = {VK_NULL_HANDLE, out, VK_IMAGE_LAYOUT_GENERAL};
    for (uint32_t i = 0; i < n; i++) {
        ws[i].sType = VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, ws[i].dstBinding = i, ws[i].descriptorCount = 1;
        ws[i].descriptorType = ii[i].sampler ? VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER : VK_DESCRIPTOR_TYPE_STORAGE_IMAGE;
        ws[i].pImageInfo = &ii[i];
    }
    vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_COMPUTE, p.pipe);
    fg.push(cb, VK_PIPELINE_BIND_POINT_COMPUTE, p.layout, 0, n, ws);
    if (push_bytes) vkCmdPushConstants(cb, p.layout, VK_SHADER_STAGE_COMPUTE_BIT, 0, push_bytes, push);
    vkCmdDispatch(cb, (w + 7) / 8, (h + 7) / 8, 1);
    full_barrier(cb);
}

VkDescriptorImageInfo tex(VkImageView v, VkSampler s) { return {s, v, VK_IMAGE_LAYOUT_GENERAL}; }

// ---- ACR_FG_SHOTS
void shots_arm() {
    if (sh.state) return;
    sh.state = 2;
    const char *e = cfg_get("ACR_FG_SHOTS");
    if (!e || sscanf(e, "%lf:%d:%399[^\n]", &sh.from, &sh.n, sh.dir) != 3 || sh.n < 1 || sh.n > 400) return;
    VkBufferCreateInfo bi = {VK_STRUCTURE_TYPE_BUFFER_CREATE_INFO};
    bi.size = (VkDeviceSize)fg.w * fg.h * 8 * (unsigned)sh.n, bi.usage = VK_BUFFER_USAGE_TRANSFER_DST_BIT;
    VmaAllocationCreateInfo ai = {};
    ai.usage = VMA_MEMORY_USAGE_AUTO_PREFER_HOST;
    ai.flags = VMA_ALLOCATION_CREATE_HOST_ACCESS_RANDOM_BIT | VMA_ALLOCATION_CREATE_MAPPED_BIT;
    VmaAllocationInfo info;
    if (vmaCreateBuffer(vk_ctx()->vma, &bi, &ai, &sh.buf, &sh.mem, &info) != VK_SUCCESS) return;
    sh.ptr = (uint8_t *)info.pMappedData;
    sh.of = (decltype(sh.of))calloc((size_t)sh.n, sizeof *sh.of);
    sh.state = 1;
}

void shots_take(VkCommandBuffer cb, OutSet *s, const float *t) {
    for (int &k : s->shot) k = -1;
    sh.frame++;
    shots_arm();
    if (sh.state != 1 || frame_step_world_us() < (int64_t)(sh.from * 1e6)) return;
    for (int k = 0; k < s->shown && sh.taken < sh.n; k++) {
        VkBufferImageCopy bc = {};
        bc.bufferOffset = (VkDeviceSize)fg.w * fg.h * 4 * (unsigned)sh.taken;
        bc.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, bc.imageExtent = {fg.w, fg.h, 1};
        vkCmdCopyImageToBuffer(cb, s->show[k], VK_IMAGE_LAYOUT_GENERAL, sh.buf, 1, &bc);
        bc.bufferOffset += (VkDeviceSize)fg.w * fg.h * 4 * (unsigned)sh.n;
        vkCmdCopyImageToBuffer(cb, fg.cam.image, VK_IMAGE_LAYOUT_GENERAL, sh.buf, 1, &bc);
        sh.of[sh.taken].frame = sh.frame;
        sh.of[sh.taken].t = t[k], sh.of[sh.taken].game = s->game[k], sh.of[sh.taken].due = s->due[k];
        s->shot[k] = sh.taken++;
    }
}

void shots_write() {   // the display thread, once every picture was shown: the game waits meanwhile
    char p[512];
    snprintf(p, sizeof p, "%s/times.csv", sh.dir);
    FILE *f = fopen(p, "w");
    if (f) fprintf(f, "n,game,t,due_ms,shown_ms,frame\n");
    vmaInvalidateAllocation(vk_ctx()->vma, sh.mem, 0, VK_WHOLE_SIZE);
    for (int i = 0; i < sh.n; i++) {
        uint8_t *px = sh.ptr + (size_t)fg.w * fg.h * 4 * (unsigned)i;
        for (size_t k = 0; fg.color == kPq && k < (size_t)fg.w * fg.h; k++) {   // the PQ codes' top 8 bits
            const uint32_t v = ((uint32_t *)px)[k];
            ((uint32_t *)px)[k] = (v >> 2 & 0xff) | (v >> 12 & 0xff) << 8 | (v >> 22 & 0xff) << 16 | 0xff000000u;
        }
        snprintf(p, sizeof p, "%s/%03d-%s-%03d.png", sh.dir, i, sh.of[i].game ? "game" : "made", (int)(sh.of[i].t * 100 + 0.5f));
        rt_write_png(p, px, fg.w, fg.h);
        if (f) fprintf(f, "%d,%d,%.3f,%.3f,%.3f,%d\n", i, sh.of[i].game, sh.of[i].t, (sh.of[i].due - sh.of[0].due) / 1e6,
                       (sh.of[i].at - sh.of[0].due) / 1e6, sh.of[i].frame);
        if (!sh.of[i].game) continue;
        snprintf(p, sizeof p, "%s/%03d.mv", sh.dir, i);   // the camera's motion into it, two half floats a pixel
        if (FILE *m = fopen(p, "wb")) {
            fwrite(sh.ptr + (size_t)fg.w * fg.h * 4 * (unsigned)(sh.n + i), 4, (size_t)fg.w * fg.h, m);
            fclose(m);
        }
    }
    if (f) fclose(f);
    rt_log("fg: auto: %d pictures written to %s", sh.n, sh.dir);
    sh.state = 2;
}

// ---- the display thread
void display_main(void *) {
    plat_thread_priority(PLAT_PRIO_ABOVE_NORMAL);
    int on_time = 0, late = 0, sets = 0, made = 0, hist[7] = {};
    int64_t since = 0, shown_at = 0, was_due = 0;
    int unseen = 0, empty = 0;   // pictures another took the refresh of, refreshes without a new one
    const bool align = !cfg_get("ACR_FG_ALIGN") || cfg_bool("ACR_FG_ALIGN");   // 0: at their own times (testing)
    for (;;) {
        plat_mutex_lock(&fg.mu);
        while (!fg.njobs) plat_cond_wait(&fg.cv, &fg.mu);
        OutSet *s = fg.jobs[0];
        for (int i = 1; i < fg.njobs; i++) fg.jobs[i - 1] = fg.jobs[i];
        fg.njobs--;
        plat_mutex_unlock(&fg.mu);
        // Present ahead: a picture's copy into the window submitted at its time sits behind the game's next frame on the
        // queue and is shown once that is drawn, unevenly. So a set's copies go to the GPU together, the first one's end
        // is waited for (the set's own, a moment before it), and only the presents keep their times.
        bool ahead = s->shown <= vk_present_spare();
        uint64_t ticket[kMaxMult] = {};
        if (ahead)
            for (int k = 0; k < s->shown; k++) ticket[k] = vk_present_ahead(s->show[k], fg.color, (int)fg.w, (int)fg.h, !s->game[k], k == 0);
        vkWaitForFences(vk_ctx()->device, 1, &s->done, VK_TRUE, 100000000ull);
        if (s->feeds)
            __atomic_store_n(&g_late_ns, pace_delay(g_late_ns, s->extra_ns + ((int64_t)kern_now_ns() - s->due[0]) + 1000000,
                                                    s->frame_ns), __ATOMIC_RELAXED);
        for (int k = 0; k < s->shown; k++) {
            int64_t now = (int64_t)kern_now_ns(), due = s->due[k];
            if (due > now + 100000000) due = now;   // (a game frame time gone wrong: not held back)
            // each in a refresh of its own: presented at their own times, two came between the same two refreshes for a
            // while whenever the clocks passed each other, one never seen and the refresh after it without a new one
            const int64_t vb = gfx_window_vblank_ns(), period = vb ? (int64_t)(1e9 / gfx_window_refresh_hz()) : 0;
            if (vb && align) {
                const int64_t to = on_refresh(due, was_due, shown_at, vb, period);
                was_due = due;
                if (!to) {   // none left for it: in the last one's place, its window image has to go back all the same
                    if (ahead) vk_present_flip_to(ticket[k]);
                    if (s->shot[k] >= 0) sh.of[s->shot[k]].at = now, sh.done++;
                    unseen++;
                    continue;
                }
                due = to;
            }
            if (due > now) vk_wait_until((uint64_t)due);
            if (!ahead) ticket[k] = vk_present_ahead(s->show[k], fg.color, (int)fg.w, (int)fg.h, !s->game[k], k == 0);
            int64_t t = (int64_t)kern_now_ns();
            vk_present_flip_to(ticket[k]);
            if (s->shot[k] >= 0) sh.of[s->shot[k]].at = t, sh.done++;
            made += !s->game[k];
            if (vb && shown_at) {
                auto refresh = [&](int64_t at) { return (at - vb) / period - ((at - vb) % period < 0); };
                const int64_t n = refresh(t) - refresh(shown_at);
                if (n < 1) unseen++;
                else if (n < 100) empty += (int)n - 1;
            }
            if (!since) since = t;
            bool severe = t - s->due[k] > std::max<int64_t>(8000000, s->step);
            if (shown_at) {
                int64_t d = t - shown_at;
                hist[d < 2000000 ? 0 : d < 7000000 ? 1 : d < 9000000 ? 2 : d < 12000000 ? 3 : d < 17000000 ? 4 : d < 25000000 ? 5 : 6]++;
                severe |= d < std::clamp<int64_t>(s->step / 2, 500000, 2000000);
            }
            if (severe) __atomic_store_n(&g_pace_bad, 1, __ATOMIC_RELAXED);
            shown_at = t;
            (t - due > 2000000 ? late : on_time)++;
        }
        sets++;
        if (shown_at - since > 5000000000ll) {
            rt_log("fg: auto: %.1f pictures shown a second (%.1f made) for %.1f game frames; %d on time, %d late (over 2 ms); "
                   "shown apart: <2 ms %d, 2-7 %d, 7-9 %d, 9-12 %d, 12-17 %d, 17-25 %d, over 25 %d; %.1f ms of delay for the GPU%s; never on screen %d, refreshes without a new one %d",
                   (on_time + late) * 1e9 / (shown_at - since), made * 1e9 / (shown_at - since),
                   sets * 1e9 / (shown_at - since), on_time, late, hist[0], hist[1], hist[2], hist[3], hist[4], hist[5],
                   hist[6], g_late_ns / 1e6, ahead ? "" : " (not presented ahead)", unseen, empty);
            on_time = late = sets = made = unseen = empty = 0, since = shown_at;
            memset(hist, 0, sizeof hist);
        }
        if (sh.state == 1 && sh.done == sh.n) shots_write(), shown_at = 0;
        plat_mutex_lock(&fg.mu);
        s->busy = false, s->game_ring = -1;
        plat_cond_broadcast(&fg.cv);
        plat_mutex_unlock(&fg.mu);
    }
}

}   // namespace

extern "C" int vk_fgauto_live(void) { return __atomic_load_n(&g_live, __ATOMIC_RELAXED); }
extern "C" int vk_fgauto_shown(void) { return __atomic_load_n(&g_shown, __ATOMIC_RELAXED); }

extern "C" void vk_fgauto_drain(void) {
    plat_mutex_lock(&fg.mu);
    for (OutSet &s : fg.sets)
        while (s.busy) plat_cond_wait(&fg.cv, &fg.mu);
    plat_mutex_unlock(&fg.mu);
    fg.have_prev = false;
    fg.last_at = 0;
}

static int stopped(void) {
    if (!__atomic_exchange_n(&g_live, 0, __ATOMIC_RELAXED)) return 0;
    vk_fgauto_drain();
    __atomic_store_n(&g_shown, 1, __ATOMIC_RELAXED);
    if (fg.w) {   // turned off: its pictures go (made again when it is turned on)
        vk_queue_lock();
        vkDeviceWaitIdle(vk_ctx()->device);
        vk_queue_unlock();
        drop_size();
    }
    return 0;
}

extern "C" int vk_fgauto_record(VkImage src, VkFormat fmt, int w, int h, const int crop[4], uint64_t display_at,
                                VkImageView motion, const float share[2]) {
    int srgb;
    VkFormat twin = tex_srgb_twin(fmt, &srgb), unorm = srgb ? twin : fmt;
    const bool hdr = vk_hdr_active(), light = fmt == VK_FORMAT_R16G16B16A16_SFLOAT;   // light: made wide (vk_hdr.c)
    if (vk_fg_engine() != VK_FG_AUTO ||
        (!hdr && !light && unorm != VK_FORMAT_R8G8B8A8_UNORM && unorm != VK_FORMAT_B8G8R8A8_UNORM) || !init())
        return stopped();
    int32_t pc[4] = {0, 0, w, h};
    if (crop && crop[2] > 0 && crop[3] > 0) {
        pc[0] = std::max(crop[0], 0), pc[1] = std::max(crop[1], 0);
        pc[2] = std::min(crop[2], w - pc[0]), pc[3] = std::min(crop[3], h - pc[1]);
    }
    if (pc[2] <= 0 || pc[3] <= 0 || !ensure_size((uint32_t)pc[2], (uint32_t)pc[3], hdr ? kPq : kSdr)) return stopped();
    if (!fg.thread) {
        if (!plat_thread_spawn(display_main, nullptr, "vk display", 0)) rt_fatal("vk: cannot start the display thread");
        fg.thread = true;
    }
    const uint32_t uw = fg.w, uh = fg.h;
    const int64_t now = display_at ? (int64_t)display_at : (int64_t)kern_now_ns(), before = fg.last_at;
    const bool gap = before && (now - before > 100000000 || now <= before);   // (a loading hitch: nothing to blend)
    if (before && !gap) fg.game_ns = fg.game_ns ? (fg.game_ns * 7 + (now - before)) / 8 : now - before;
    fg.last_at = now;

    OutSet *s = &fg.sets[fg.next_set];
    fg.next_set = (fg.next_set + 1) % kSets;
    int ring = 0;
    plat_mutex_lock(&fg.mu);
    while (s->busy) plat_cond_wait(&fg.cv, &fg.mu);
    for (bool taken = true; taken; ring += taken) {   // a frame neither the last one nor a waiting set's
        taken = fg.have_prev && ring == fg.prev_ring;
        for (const OutSet &o : fg.sets) taken |= o.busy && o.game_ring == ring;
    }
    s->busy = true, s->game_ring = ring;
    plat_mutex_unlock(&fg.mu);

    VkCtx *c = vk_ctx();
    vkWaitForFences(c->device, 1, &s->done, VK_TRUE, 5000000000ull);
    if (s->src_view) vkDestroyImageView(c->device, s->src_view, nullptr);
    if (!make_view(src, hdr || light ? fmt : unorm, &s->src_view, true)) rt_fatal("fg: no view of the game's picture");
    VkCommandBuffer cb = s->cb;
    vkResetCommandBuffer(cb, 0);
    VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, nullptr,
                                   VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT, nullptr};
    vkBeginCommandBuffer(cb, &bi);
    if (fg.fresh) {
        fg.fresh = false;
        for (Img &i : fg.frames) to_general(cb, i.image);
        to_general(cb, fg.cut_out.image), to_general(cb, fg.cam.image);
        for (int i = 0; i < 2; i++)
            for (int l = 0; l < kLevels; l++) to_general(cb, fg.lumas[i][l].image), to_general(cb, fg.flows[i][l].image);
        for (OutSet &o : fg.sets)
            for (int k = 0; k < fg.mult; k++) to_general(cb, o.frame[k].image);
        // the search reads the last pair's vectors: what the memory held before (NaN among it) would win and stay
        const VkClearColorValue zero = {};
        const VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cb, fg.flows[1][0].image, VK_IMAGE_LAYOUT_GENERAL, &zero, 1, &all);
    }
    full_barrier(cb);
    if (hdr || light) {   // the search and the blend work on PQ codes, as even to the eye as the sRGB ones
        struct { int32_t crop[4]; float p[8]; } e;
        memcpy(e.crop, pc, sizeof pc);
        vk_hdr_encode_params(fmt, e.p);
        pass(cb, fg.encode, {tex(s->src_view, fg.nearest)}, fg.frames[ring].view, uw, uh, &e, sizeof e);
    } else {
        pass(cb, fg.copy, {tex(s->src_view, fg.nearest)}, fg.frames[ring].view, uw, uh, pc, sizeof pc);
    }
    if (motion) {
        pass(cb, fg.camera, {tex(motion, fg.nearest)}, fg.cam.view, uw, uh, share, 8);
    } else {
        const VkClearColorValue still = {};
        const VkImageSubresourceRange all = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1};
        vkCmdClearColorImage(cb, fg.cam.image, VK_IMAGE_LAYOUT_GENERAL, &still, 1, &all);
        full_barrier(cb);
    }
    for (int l = 0; l < kLevels; l++) {
        int32_t first = !l;
        pass(cb, fg.luma, {tex(l ? fg.lumas[fg.cur][l - 1].view : fg.frames[ring].view, fg.nearest)}, fg.lumas[fg.cur][l].view,
             level(uw, l), level(uh, l), &first, 4);
    }

    const int mhz = refresh_mhz(), cap_made = fg.mult - 2;
    const int64_t period = fa::target_period_ns(mhz, 0);
    const bool bad = __atomic_exchange_n(&g_pace_bad, 0, __ATOMIC_RELAXED) != 0;
    float t[kMaxMult];
    int64_t at[kMaxMult];
    int n;
    if (fg.have_prev && before && !gap) {
        uint32_t steps = fg.guard.step_downs + fg.guard.step_ups;
        fa::AutoInput in;
        in.span_ns = now - before, in.pace_bad = bad, in.cap_made = cap_made, in.base_period_ns = period, in.heavy_maker = false;
        const fa::AutoDecision dec = fg.guard.step(in);
        if (fg.guard.step_downs + fg.guard.step_ups != steps)
            rt_log("fg: auto: at most %d pictures made a game frame now (of %d)", dec.max_made, cap_made);
        n = 0;
        const int most = dec.max_made + (dec.max_made == cap_made);   // (one more, unless the guard holds it down)
        if (dec.max_made > 0) n = auto_slots(before, now, dec.period_ns, fg.slot_next, t, at, most + 1);
        n = fa::clamp_auto_made(n, dec.max_made > 0 ? most : 0, now, dec.period_ns, fg.slot_next, t, at);
    } else {   // (nothing to blend from: the game's frame, and the timeline starts at it)
        n = 1, t[0] = 1.0f, at[0] = now, fg.slot_next = now + period;
    }
    s->extra_ns = __atomic_load_n(&g_late_ns, __ATOMIC_RELAXED), s->frame_ns = fg.game_ns;
    s->feeds = n > 1 && (now - before) * 2 <= fg.game_ns * 3;
    bool flow = false;
    for (int k = 0; k < n; k++) {
        s->game[k] = t[k] > 0.999f;
        s->due[k] = at[k] + fg.game_ns + s->extra_ns;
        s->show[k] = s->game[k] ? fg.frames[ring].image : s->frame[k].image;
        if (s->game[k]) continue;
        if (!flow) {
            flow = true;
            for (int l = kLevels - 1; l >= 0; l--) {
                struct { float scale; int32_t top; } p = {(float)(2 << l), l == kLevels - 1};
                pass(cb, fg.flow, {tex(fg.lumas[fg.cur ^ 1][l].view, fg.linear), tex(fg.lumas[fg.cur][l].view, fg.linear),
                                   tex(fg.flows[1][std::min(l + 1, kLevels - 1)].view, fg.linear),
                                   tex(fg.flows[1][0].view, fg.linear),   // (still the last pair's)
                                   tex(fg.cam.view, fg.linear)},
                     fg.flows[0][l].view, cells(uw, l), cells(uh, l), &p, sizeof p);
                pass(cb, fg.median, {tex(fg.flows[0][l].view, fg.nearest)}, fg.flows[1][l].view, cells(uw, l), cells(uh, l));
            }
            pass(cb, fg.cut, {tex(fg.flows[1][kLevels - 1].view, fg.nearest)}, fg.cut_out.view, 1, 1);
        }
        pass(cb, fg.synth, {tex(fg.frames[fg.prev_ring].view, fg.linear), tex(fg.frames[ring].view, fg.linear),
                            tex(fg.flows[1][0].view, fg.linear), tex(fg.cut_out.view, fg.nearest),
                            tex(fg.cam.view, fg.linear)}, s->frame[k].view, uw, uh, &t[k], 4);
    }
    s->shown = n, s->step = fg.game_ns / std::max(n, 1);
    shots_take(cb, s, t);
    full_barrier(cb);
    vkEndCommandBuffer(cb);
    vkResetFences(c->device, 1, &s->done);
    VkSubmitInfo si = {VK_STRUCTURE_TYPE_SUBMIT_INFO};
    si.commandBufferCount = 1, si.pCommandBuffers = &cb;
    vk_queue_lock();
    VkResult r = vkQueueSubmit(c->gfx_queue, 1, &si, s->done);
    vk_queue_unlock();
    if (r != VK_SUCCESS) {
        vk_device_fault_report(r);
        rt_fatal("fg: auto: vkQueueSubmit failed (%d)", (int)r);
    }
    fg.have_prev = true, fg.prev_ring = ring, fg.cur ^= 1;
    fg.recorded = s;
    __atomic_store_n(&g_shown, n, __ATOMIC_RELAXED);
    __atomic_store_n(&g_live, 1, __ATOMIC_RELAXED);
    return 1;
}

extern "C" void vk_fgauto_queue(void) {
    plat_mutex_lock(&fg.mu);
    fg.jobs[fg.njobs++] = fg.recorded;
    plat_cond_broadcast(&fg.cv);
    plat_mutex_unlock(&fg.mu);
}
