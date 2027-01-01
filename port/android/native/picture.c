/* port/android/native/picture.c -- the game's pictures on the screen: port_host.h's gpu_* and present.
 *
 * The game hands over a level's 3D as triangles and its 2D as pixels. They wait in a row, one goes up at every refresh: the 3D is drawn at the
 * screen's own resolution and stays on the chip, compose.frag lays the 2D over it. Menus, minigames and whatever the game makes as a finished
 * picture take the same way. Without a screen (tests on a PC) all of it is drawn as well, SM64_HOST_SHOTS saves it; SM64_HOST_WINDOW is the size. */
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef __ANDROID__
#include <android/choreographer.h>
#include <android/looper.h>
#include <android/native_window.h>
#include <dlfcn.h>
#endif

#include "gx_vk.h"
#include "host.h"
void host_worker(void);                                     /* host.c */
#include "moves.h"
#include "picture.h"
#include "touch.h"
#include "testaid.h"

typedef struct w2c_port P;
typedef struct { uint32_t fb; int32_t stride, w, h, dst[4], fade, white; } Card;                             /* PortGpuCard */
typedef struct { uint32_t fb; int32_t stride, w, h, fade, white, slot; } Compose;                            /* PortGpuCompose */
typedef struct { int32_t slot, w, h, dst[4]; } Show;                                                         /* PortGpuShow */
typedef struct {                                                                                             /* PortGpuSettle */
    uint32_t fb, cover;
    int32_t stride, w, h, rect[4];
    uint32_t outside;
    int32_t fade, white;
    uint32_t mask;
    int32_t mask_stride, shown3d, clear_opaque;
    uint32_t sink;                                                                                           /* 0, or where the 3D alone goes as well */
} Settle;
_Static_assert(sizeof(Card) == 40 && sizeof(Compose) == 28 && sizeof(Show) == 28 && sizeof(Settle) == 68, "port_host.h");

#define VK(x) do { VkResult r_ = (x); if (r_ != VK_SUCCESS) host_fatal("Vulkan: %s: %d", #x, (int)r_); } while (0)
static const uint32_t full_vert[] =
#include "full.vert.inc"
;
static const uint32_t compose_frag[] =
#include "compose.frag.inc"
;

/* the 2D of a picture as compose.frag reads it */
typedef struct { GxBuffer buf; int w, h, name[4], chat[4], whole, masked, code; int holds; uint64_t last; uint8_t *blank; int bw, bh; } Over;
typedef struct { GxScene *s; int holds; uint64_t last; } Scene;
typedef struct { Scene *scene; Over *over; int dst[4], fade, white, hold; } Picture;
static Over g_over[12];                                            /* the row, two kept, the one that is up, those being drawn, a new one: 11 */
static Scene g_scene[12], *g_new;                                   /* g_new: the one just loaded */
static Picture g_held[3], g_shown;                                  /* gpu_compose's targets; what is up */
/* The game hands a tick's pictures over all at once; they go up in this order, one at every refresh. A tick has four at 120 Hz. */
enum { ROW = 5 };
static Picture g_row[ROW];
static int g_hold = 1; void pic_hold(int n) { g_hold = n; }             /* the game's thread only */
static uint32_t g_made; uint32_t pic_made(void) { return __atomic_load_n(&g_made, __ATOMIC_RELAXED); }
static int g_nrow;                                                  /* g_lock */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;          /* holds, last, g_done, g_row, the refreshes */
static uint64_t g_frame = 1, g_done;                                /* pictures drawn so far, and the ones the chip is through with */
static int g_state, g_stop;
static int g_w = 1280, g_h = 720, g_hz;
static int64_t g_last, g_period;
static uint32_t g_render = 1 | 2u << 1 | 100u << 3;       /* anti-aliasing, filter and 3D scale: one snapshot */
static void render_change(int soft, int filter, int three)         /* a negative field stays as it was */
{
    uint32_t was = __atomic_load_n(&g_render, __ATOMIC_RELAXED);
    for (;;) {
        const int s = soft < 0 ? (int)(was & 1) : soft != 0, f = filter < 0 ? (int)(was >> 1 & 3) : filter, t = three < 0 ? (int)(was >> 3) : three;
        const uint32_t now = (uint32_t)s | (uint32_t)(f & 3) << 1 | (uint32_t)t << 3;
        if (__atomic_compare_exchange_n(&g_render, &was, now, 0, __ATOMIC_RELAXED, __ATOMIC_RELAXED)) return;
    }
}
void pic_three(int percent) { const char *e = getenv("SM64DS_3D"); if (e && *e) percent = atoi(e); render_change(-1, -1, percent < 25 ? 25 : percent > 200 ? 200 : percent); }
static void keep(Picture *to, const Picture *p)                     /* g_lock held; p NULL: nothing */
{
    if (p && p->scene) ++p->scene->holds;
    if (p && p->over) ++p->over->holds;
    if (to->scene) --to->scene->holds;
    if (to->over) --to->over->holds;
    if (p) *to = *p; else memset(to, 0, sizeof *to);
}

/* -------------------------------------------------------------------- the 2D */
static struct { u32 at; int stride, rect[4]; } g_text[2];
static struct { u32 at; int stride, code; } g_mask;
void pic_text(int which, u32 at, int stride, const int rect[4]) { g_text[which].at = at; g_text[which].stride = stride; memcpy(g_text[which].rect, rect, sizeof g_text[which].rect); }
void pic_mask(u32 at, int stride, int shown3d, int clear_opaque)
{
    g_mask.at = at; g_mask.stride = stride;
    g_mask.code = (shown3d || clear_opaque ? 1 : 2) | (clear_opaque ? 1 : 2) << 8;
}
void pic_look(int soft, int filter) { render_change(soft, filter, -1); }

/* the first rows of the last two ticks, for a meter that comes back over the edge (moves.h) */
static const uint32_t *before(const uint32_t *from, int stride, int w, int h, int between)
{
    static struct { uint32_t *px; int have, w, h; uint64_t t; } top[2];
    static int now;
    const int n = h / 8;
    if (!between) {
        now ^= 1;
        if (top[now].have < w * n) { free(top[now].px); top[now].px = malloc(4 * (size_t)w * (size_t)n); top[now].have = top[now].px ? w * n : 0; }
        if (!top[now].px) return NULL;
        for (int y = 0; y < n; ++y) memcpy(top[now].px + y * w, from + y * stride, 4 * (size_t)w);
        top[now].w = w; top[now].h = h; top[now].t = host_clock_ns(0);
    }
    return top[!now].px && top[!now].w == w && top[!now].h == h && host_clock_ns(0) - top[!now].t < 150000000ull ? top[!now].px : NULL;
}

static Over *over_free(size_t words)                                /* for the caller alone: it holds it */
{
    Over *o = NULL;
    for (int k = 0; !o; ++k) {
        pthread_mutex_lock(&g_lock);
        for (size_t i = 0; i < sizeof g_over / sizeof *g_over && !o; ++i) if (!g_over[i].holds && g_over[i].last <= g_done) { o = &g_over[i]; o->holds = 1; }
        pthread_mutex_unlock(&g_lock);
        if (!o && k > 200) return NULL;
        if (!o) host_sleep_ns(500000);
    }
    if (o->buf.size < 4 * words) { gx_buffer_free(&o->buf); gx_buffer(&o->buf, 4 * words, VK_BUFFER_USAGE_STORAGE_BUFFER_BIT); o->bw = 0; }
    return o;
}
static int row_empty(const uint32_t *r, int w)
{
    int x = 0;
    for (; x + 64 <= w; x += 64) { uint32_t any = 0; for (int k = 0; k < 64; ++k) any |= r[x + k]; if (any) return 0; }
    for (; x < w; ++x) if (r[x]) return 0;
    return 1;
}
static void over_let(Over *o) { if (!o) return; pthread_mutex_lock(&g_lock); --o->holds; pthread_mutex_unlock(&g_lock); }

/* The rows that are empty in the program's 2D: of the tick's picture (0), and of what it keeps of it for the pictures between two ticks (1 to 3), in which it changes only the map, whose rows
   are not empty. Every picture looks at a 32nd of them again. */
typedef struct { u32 fb; int stride, w; unsigned n; uint8_t row[4096]; } Blank;
static Blank g_blank[4];
static int g_blank_off;
static Blank *blank_of(u32 fb, int stride, int w) { for (int k = 0; k < 4; ++k) if (fb && g_blank[k].fb == fb && g_blank[k].stride == stride && g_blank[k].w == w) return &g_blank[k]; return NULL; }
static void blank_wrong(int y) { if (!__atomic_exchange_n(&g_blank_off, 1, __ATOMIC_RELAXED)) host_log("[pic] row %d of the 2D is filled between two ticks: looked through every time from now on\n", y); }

int pic_snap(u32 to, u32 from, int stride, int w, int y0, int y1)
{
    static int next;
    if (w <= 0 || stride < w || y0 < 0 || y1 > 4096) return 0;
    if (y1 <= y0) return 1;
    if (!mem_ok(to, 4ull * (u32)stride * (u32)y1) || !mem_ok(from, 4ull * (u32)stride * (u32)y1)) return 0;
    pthread_mutex_lock(&g_lock);                                    /* several threads may each have a part of the rows */
    Blank *b = blank_of(to, stride, w);
    if (!b || b == g_blank) { b = &g_blank[1 + next++ % 3]; b->fb = to; b->stride = stride; b->w = w; memset(b->row, 0, sizeof b->row); }
    if (!y0) ++b->n;
    pthread_mutex_unlock(&g_lock);
    for (int y = y0; y < y1; ++y) {
        const uint32_t *const r = (const uint32_t *)(const void *)mem_at(from + 4 * (u32)stride * (u32)y, 4); uint32_t *const d = (uint32_t *)(void *)mem_at(to + 4 * (u32)stride * (u32)y, 4);
        const int empty = row_empty(r, w);
        if (empty && b->row[y] && !g_blank_off) {
            if ((b->n + (unsigned)y) % 32 || row_empty(d, w)) continue;
            blank_wrong(y);
        }
        memcpy(d, r, 4u * (size_t)w);
        b->row[y] = (uint8_t)empty;
    }
    return 1;
}

/* The 2D of a level's picture; NULL: not possible. Between two ticks some of it is on its way (moves.h). */
static Over *over(u32 fb, int stride, int w, int h, int fade, int between)
{
    if (w <= 0 || h <= 0 || stride < w || w > 4096 || h > 4096 || !mem_ok(fb, 4ull * (u32)stride * (u32)h)) return NULL;
    const int masked = g_mask.at && fade;
    if (masked && (g_mask.stride < w || !mem_ok(g_mask.at, (uint64_t)(u32)g_mask.stride * (u32)h))) return NULL;
    const size_t all = (size_t)w * (size_t)h, half = masked ? (all + 3) / 4 : 0;
    Over *o = over_free(3 * all + half);
    if (!o) return NULL;
    uint32_t *px = o->buf.at;
    const uint32_t *from = (const uint32_t *)(const void *)mem_at(fb, 4), *top = before(from, stride, w, h, between);
    const uint8_t *mask = masked ? mem_at(g_mask.at, 1) : NULL;
    int mstride = g_mask.stride, m0 = h, m1 = 0;                    /* m0 to m1: the rows that are in `moved` */
    static uint32_t *moved;                                         /* the pixels, and the mask after them: the chip's memory is slow to read */
    if (moves_any(&vr_moves, between, fade)) {
        static size_t room;
        if (room < all) { free(moved); moved = malloc(5 * all); room = all; }
        if (!moved) host_fatal("out of memory");
        uint8_t *m = (uint8_t *)(moved + all);
        if (mask) m0 = 0, m1 = h;
        else moves_rows(&vr_moves, between, fade, h, &m0, &m1);
        for (int y = m0; y < m1; ++y) {
            memcpy(moved + y * w, from + y * stride, 4u * (size_t)w);
            if (mask) memcpy(m + y * w, mask + y * mstride, (size_t)w);
        }
        moves_do(&vr_moves, between, fade, moved, mask ? m : NULL, w, h, top);
        if (mask) { mask = m; mstride = w; }
    }
    if (o->bw != w || o->bh != h) { free(o->blank); o->blank = calloc((size_t)h, 1); o->bw = o->blank ? w : 0; o->bh = h; }
    if (!between) { g_blank->fb = fb; g_blank->stride = stride; g_blank->w = w; }
    Blank *const b = blank_of(fb, stride, w); if (between && b) ++b->n;
    for (int y = 0; y < h; ++y) {                                   /* most rows are empty, and stay so in the chip's memory */
        const uint32_t *const r = y >= m0 && y < m1 ? moved + y * w : from + y * stride;
        const int known = between && b && !g_blank_off && b->row[y] && !(y >= m0 && y < m1), empty = (known && (b->n + (unsigned)y) % 32) || row_empty(r, w);
        if (known && !empty) blank_wrong(y);
        if (!between) g_blank->row[y] = (uint8_t)empty;
        if (empty && o->blank && o->blank[y]) continue;
        if (empty) memset(px + y * w, 0, 4u * (size_t)w); else memcpy(px + y * w, r, 4u * (size_t)w);
        if (o->blank) o->blank[y] = (uint8_t)empty;
    }
    for (int y = 0; mask && y < h; ++y) memcpy((uint8_t *)(px + all) + y * w, mask + y * mstride, (size_t)w);
    for (int k = 0; k < 2; ++k) {
        int *box = k ? o->chat : o->name;
        const int *r = g_text[k].rect;
        memset(box, 0, sizeof o->name);
        if (!g_text[k].at || g_text[k].stride < 1 || r[0] < 0 || r[1] < 0) continue;
        const int x1 = r[2] < w ? r[2] : w, y1 = r[3] < h ? r[3] : h;
        if (r[0] >= x1 || r[1] >= y1 || !mem_ok(g_text[k].at, 4ull * (u32)g_text[k].stride * (u32)y1)) continue;
        const uint32_t *t = (const uint32_t *)(const void *)mem_at(g_text[k].at, 4);
        for (int y = r[1]; y < y1; ++y) memcpy(px + all + half + (size_t)k * all + (size_t)(y * w + r[0]), t + y * g_text[k].stride + r[0], 4 * (size_t)(x1 - r[0]));
        box[0] = r[0]; box[1] = r[1]; box[2] = x1; box[3] = y1;
    }
    o->w = w; o->h = h; o->whole = 0; o->masked = masked; o->code = g_mask.code;
    return o;
}

/* --------------------------------------------------------------- the screen's thread */
enum { FLIGHT = 2 };
typedef struct { int32_t name[4], chat[4]; float clear[4]; int32_t size[2]; float grow[2], fade; int32_t white, code, how; } Say;
_Static_assert(sizeof(Say) == 80, "compose.frag");
static struct { VkCommandBuffer cb; VkFence fence; VkSemaphore got; VkDescriptorSet set; GxTarget three; uint64_t frame; int clocked; } g_fly[FLIGHT];
static VkCommandPool g_pool;
static VkDescriptorSetLayout g_layout_set;
static VkPipelineLayout g_layout;
static VkSampler g_near, g_smooth;
static VkShaderModule g_vs, g_fs;
/* where a finished picture goes: a window's image or, for a test, one that is read back */
typedef struct { VkFormat format; VkRenderPass pass; VkPipeline pipe; } Way;
static Way g_way[2];                                                /* the window's, the test's */

static void way_make(Way *y, VkFormat f, VkImageLayout end)
{
    if (y->format == f) return;
    if (y->pipe) { vkDeviceWaitIdle(g_vk.dev); vkDestroyPipeline(g_vk.dev, y->pipe, NULL); vkDestroyRenderPass(g_vk.dev, y->pass, NULL); }
    y->format = f;
    const VkAttachmentDescription a = {.format = f, .samples = VK_SAMPLE_COUNT_1_BIT, .loadOp = VK_ATTACHMENT_LOAD_OP_CLEAR, .storeOp = VK_ATTACHMENT_STORE_OP_STORE,
        .stencilLoadOp = VK_ATTACHMENT_LOAD_OP_DONT_CARE, .stencilStoreOp = VK_ATTACHMENT_STORE_OP_DONT_CARE, .finalLayout = end};
    const VkAttachmentReference r = {0, VK_IMAGE_LAYOUT_COLOR_ATTACHMENT_OPTIMAL};
    const VkSubpassDescription sub = {.pipelineBindPoint = VK_PIPELINE_BIND_POINT_GRAPHICS, .colorAttachmentCount = 1, .pColorAttachments = &r};
    const VkSubpassDependency d = {VK_SUBPASS_EXTERNAL, 0, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, VK_PIPELINE_STAGE_COLOR_ATTACHMENT_OUTPUT_BIT, 0, VK_ACCESS_COLOR_ATTACHMENT_WRITE_BIT, 0};
    const VkRenderPassCreateInfo pi = {VK_STRUCTURE_TYPE_RENDER_PASS_CREATE_INFO, .attachmentCount = 1, .pAttachments = &a, .subpassCount = 1, .pSubpasses = &sub, .dependencyCount = 1, .pDependencies = &d};
    VK(vkCreateRenderPass(g_vk.dev, &pi, NULL, &y->pass));
    const VkPipelineShaderStageCreateInfo st[2] = {{VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_VERTEX_BIT, .module = g_vs, .pName = "main"},
        {VK_STRUCTURE_TYPE_PIPELINE_SHADER_STAGE_CREATE_INFO, .stage = VK_SHADER_STAGE_FRAGMENT_BIT, .module = g_fs, .pName = "main"}};
    const VkPipelineVertexInputStateCreateInfo vi = {VK_STRUCTURE_TYPE_PIPELINE_VERTEX_INPUT_STATE_CREATE_INFO};
    const VkPipelineInputAssemblyStateCreateInfo ia = {VK_STRUCTURE_TYPE_PIPELINE_INPUT_ASSEMBLY_STATE_CREATE_INFO, .topology = VK_PRIMITIVE_TOPOLOGY_TRIANGLE_LIST};
    const VkPipelineViewportStateCreateInfo vp = {VK_STRUCTURE_TYPE_PIPELINE_VIEWPORT_STATE_CREATE_INFO, .viewportCount = 1, .scissorCount = 1};
    const VkPipelineRasterizationStateCreateInfo rs = {VK_STRUCTURE_TYPE_PIPELINE_RASTERIZATION_STATE_CREATE_INFO, .lineWidth = 1};
    const VkPipelineMultisampleStateCreateInfo ms = {VK_STRUCTURE_TYPE_PIPELINE_MULTISAMPLE_STATE_CREATE_INFO, .rasterizationSamples = VK_SAMPLE_COUNT_1_BIT};
    const VkPipelineColorBlendAttachmentState at = {.colorWriteMask = 15};
    const VkPipelineColorBlendStateCreateInfo bl = {VK_STRUCTURE_TYPE_PIPELINE_COLOR_BLEND_STATE_CREATE_INFO, .attachmentCount = 1, .pAttachments = &at};
    static const VkDynamicState dy[] = {VK_DYNAMIC_STATE_VIEWPORT, VK_DYNAMIC_STATE_SCISSOR};
    const VkPipelineDynamicStateCreateInfo dyn = {VK_STRUCTURE_TYPE_PIPELINE_DYNAMIC_STATE_CREATE_INFO, .dynamicStateCount = 2, .pDynamicStates = dy};
    const VkGraphicsPipelineCreateInfo ci = {VK_STRUCTURE_TYPE_GRAPHICS_PIPELINE_CREATE_INFO, .stageCount = 2, .pStages = st, .pVertexInputState = &vi, .pInputAssemblyState = &ia, .pViewportState = &vp,
        .pRasterizationState = &rs, .pMultisampleState = &ms, .pColorBlendState = &bl, .pDynamicState = &dyn, .layout = g_layout, .renderPass = y->pass};
    VK(vkCreateGraphicsPipelines(g_vk.dev, VK_NULL_HANDLE, 1, &ci, NULL, &y->pipe));
}

static VkFramebuffer frame_make(const Way *y, VkImageView v, uint32_t w, uint32_t h)
{
    const VkFramebufferCreateInfo fi = {VK_STRUCTURE_TYPE_FRAMEBUFFER_CREATE_INFO, .renderPass = y->pass, .attachmentCount = 1, .pAttachments = &v, .width = w, .height = h, .layers = 1};
    VkFramebuffer f;
    VK(vkCreateFramebuffer(g_vk.dev, &fi, NULL, &f));
    return f;
}

static void clock_start(void); static void clock_read(int fly);
static void screen_start(void)
{
    const VkCommandPoolCreateInfo pi = {VK_STRUCTURE_TYPE_COMMAND_POOL_CREATE_INFO, .flags = VK_COMMAND_POOL_CREATE_RESET_COMMAND_BUFFER_BIT, .queueFamilyIndex = g_vk.family};
    VK(vkCreateCommandPool(g_vk.dev, &pi, NULL, &g_pool));
    const VkDescriptorSetLayoutBinding b[2] = {{0, VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}, {1, VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, 1, VK_SHADER_STAGE_FRAGMENT_BIT, NULL}};
    const VkDescriptorSetLayoutCreateInfo li = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_LAYOUT_CREATE_INFO, .bindingCount = 2, .pBindings = b};
    VK(vkCreateDescriptorSetLayout(g_vk.dev, &li, NULL, &g_layout_set));
    const VkPushConstantRange pc = {VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof(Say)};
    const VkPipelineLayoutCreateInfo pl = {VK_STRUCTURE_TYPE_PIPELINE_LAYOUT_CREATE_INFO, .setLayoutCount = 1, .pSetLayouts = &g_layout_set, .pushConstantRangeCount = 1, .pPushConstantRanges = &pc};
    VK(vkCreatePipelineLayout(g_vk.dev, &pl, NULL, &g_layout));
    const VkSamplerCreateInfo si = {VK_STRUCTURE_TYPE_SAMPLER_CREATE_INFO, .addressModeU = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE, .addressModeV = VK_SAMPLER_ADDRESS_MODE_CLAMP_TO_EDGE};
    VK(vkCreateSampler(g_vk.dev, &si, NULL, &g_near));
    VkSamplerCreateInfo sm = si; sm.magFilter = sm.minFilter = VK_FILTER_LINEAR;
    VK(vkCreateSampler(g_vk.dev, &sm, NULL, &g_smooth));
    pic_three((int)(__atomic_load_n(&g_render, __ATOMIC_RELAXED) >> 3));
    clock_start();
    g_vs = gx_shader(full_vert, sizeof full_vert);
    g_fs = gx_shader(compose_frag, sizeof compose_frag);
    const VkDescriptorPoolSize ps[2] = {{VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, FLIGHT}, {VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, FLIGHT}};
    const VkDescriptorPoolCreateInfo di = {VK_STRUCTURE_TYPE_DESCRIPTOR_POOL_CREATE_INFO, .maxSets = FLIGHT, .poolSizeCount = 2, .pPoolSizes = ps};
    VkDescriptorPool pool;
    VK(vkCreateDescriptorPool(g_vk.dev, &di, NULL, &pool));
    for (int i = 0; i < FLIGHT; ++i) {
        const VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = g_pool, .commandBufferCount = 1};
        const VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = VK_FENCE_CREATE_SIGNALED_BIT};
        const VkSemaphoreCreateInfo se = {VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .flags = 0};
        const VkDescriptorSetAllocateInfo ai = {VK_STRUCTURE_TYPE_DESCRIPTOR_SET_ALLOCATE_INFO, .descriptorPool = pool, .descriptorSetCount = 1, .pSetLayouts = &g_layout_set};
        VK(vkAllocateCommandBuffers(g_vk.dev, &ca, &g_fly[i].cb));
        VK(vkCreateFence(g_vk.dev, &fi, NULL, &g_fly[i].fence));
        VK(vkCreateSemaphore(g_vk.dev, &se, NULL, &g_fly[i].got));
        VK(vkAllocateDescriptorSets(g_vk.dev, &ai, &g_fly[i].set));
    }
}

/* the 2D over the 3D (or alone), into a picture of w x h */
static void finish(VkCommandBuffer cb, const Way *y, VkFramebuffer fb, uint32_t w, uint32_t h, VkDescriptorSet set, const Picture *p, int filter)
{
    const VkClearValue black = {.color = {.float32 = {0, 0, 0, 1}}};
    const VkRenderPassBeginInfo bi = {VK_STRUCTURE_TYPE_RENDER_PASS_BEGIN_INFO, .renderPass = y->pass, .framebuffer = fb, .renderArea = {{0, 0}, {w, h}}, .clearValueCount = 1, .pClearValues = &black};
    vkCmdBeginRenderPass(cb, &bi, VK_SUBPASS_CONTENTS_INLINE);
    if (p->over && p->dst[2] > 0 && p->dst[3] > 0) {
        const Over *o = p->over;
        const uint32_t clear = p->scene ? gx_scene_clear(p->scene->s) : 0;
        Say s = {.clear = {(float)(clear >> 16 & 255) / 255.0f, (float)(clear >> 8 & 255) / 255.0f, (float)(clear & 255) / 255.0f, 1}, .size = {o->w, o->h},
                 .grow = {(float)p->dst[2] / (float)o->w, (float)p->dst[3] / (float)o->h}, .fade = (float)p->fade / 4096.0f, .white = p->white, .code = o->code,
                 .how = o->whole | o->masked << 1 | (filter == 0 ? 4 : filter == 1 ? 8 : 0)};
        memcpy(s.name, o->name, sizeof s.name);
        memcpy(s.chat, o->chat, sizeof s.chat);
        const VkViewport vp = {(float)p->dst[0], (float)p->dst[1], (float)p->dst[2], (float)p->dst[3], 0, 1};
        const int x0 = p->dst[0] > 0 ? p->dst[0] : 0, y0 = p->dst[1] > 0 ? p->dst[1] : 0, x1 = p->dst[0] + p->dst[2] < (int)w ? p->dst[0] + p->dst[2] : (int)w, y1 = p->dst[1] + p->dst[3] < (int)h ? p->dst[1] + p->dst[3] : (int)h;
        const VkRect2D sc = {{x0, y0}, {x1 > x0 ? (uint32_t)(x1 - x0) : 0, y1 > y0 ? (uint32_t)(y1 - y0) : 0}};
        vkCmdBindPipeline(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, y->pipe);
        vkCmdBindDescriptorSets(cb, VK_PIPELINE_BIND_POINT_GRAPHICS, g_layout, 0, 1, &set, 0, NULL);
        vkCmdPushConstants(cb, g_layout, VK_SHADER_STAGE_FRAGMENT_BIT, 0, sizeof s, &s);
        vkCmdSetViewport(cb, 0, 1, &vp);
        vkCmdSetScissor(cb, 0, 1, &sc);
        vkCmdDraw(cb, 3, 1, 0, 0);
    }
    vkCmdEndRenderPass(cb);
}

/* ---- the window: Android's surface comes and goes */
static struct { VkSurfaceKHR s; VkSwapchainKHR chain; uint32_t n, w, h; VkImage img[8]; VkImageView view[8]; VkFramebuffer fb[8]; VkSemaphore drawn[8]; int bad; } g_win;      /* drawn: one per image, only an image that comes back is surely through with its own */
static pthread_mutex_t g_win_lock = PTHREAD_MUTEX_INITIALIZER;      /* around every use of g_win: pic_surface waits for the picture that is being drawn */
#ifdef HOST_WINDOW
static uint64_t g_sent;                                             /* the last picture given to this window's chain, 0: none yet */
#endif
static int g_win_n;                                                 /* how many windows there were */

static void chain_free(void)
{
    if (!g_win.chain) return;
    gx_vk_lock(); vkDeviceWaitIdle(g_vk.dev); gx_vk_unlock();
    for (uint32_t i = 0; i < g_win.n; ++i) { vkDestroyFramebuffer(g_vk.dev, g_win.fb[i], NULL); vkDestroyImageView(g_vk.dev, g_win.view[i], NULL); }
    vkDestroySwapchainKHR(g_vk.dev, g_win.chain, NULL);
    for (uint32_t i = 0; i < g_win.n; ++i) vkDestroySemaphore(g_vk.dev, g_win.drawn[i], NULL);
    g_win.chain = VK_NULL_HANDLE; g_win.n = 0;
}

static int chain_make(void)
{
    VkSurfaceCapabilitiesKHR c;
    VkBool32 can = 0;
    chain_free();
    if (vkGetPhysicalDeviceSurfaceSupportKHR(g_vk.phys, g_vk.family, g_win.s, &can) != VK_SUCCESS || !can || vkGetPhysicalDeviceSurfaceCapabilitiesKHR(g_vk.phys, g_win.s, &c) != VK_SUCCESS) return 0;
    VkSurfaceFormatKHR f[64];
    uint32_t n = 64;
    if (vkGetPhysicalDeviceSurfaceFormatsKHR(g_vk.phys, g_win.s, &n, f) < 0 || !n) return 0;
    VkSurfaceFormatKHR is = f[0];
    for (uint32_t i = 0; i < n; ++i) if (f[i].colorSpace == VK_COLOR_SPACE_SRGB_NONLINEAR_KHR && (f[i].format == VK_FORMAT_R8G8B8A8_UNORM || f[i].format == VK_FORMAT_B8G8R8A8_UNORM)) { is = f[i]; break; }
    const VkExtent2D e = c.currentExtent.width != ~0u ? c.currentExtent : (VkExtent2D){(uint32_t)g_w, (uint32_t)g_h};
    if (!e.width || !e.height) return 0;
    uint32_t want = c.minImageCount + 1 > 3 ? c.minImageCount + 1 : 3;
    if (c.maxImageCount && want > c.maxImageCount) want = c.maxImageCount;
    VkCompositeAlphaFlagBitsKHR alpha = VK_COMPOSITE_ALPHA_OPAQUE_BIT_KHR;
    if (!(c.supportedCompositeAlpha & alpha)) alpha = VK_COMPOSITE_ALPHA_INHERIT_BIT_KHR;
    const VkSwapchainCreateInfoKHR ci = {VK_STRUCTURE_TYPE_SWAPCHAIN_CREATE_INFO_KHR, .surface = g_win.s, .minImageCount = want, .imageFormat = is.format, .imageColorSpace = is.colorSpace, .imageExtent = e,
        .imageArrayLayers = 1, .imageUsage = VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT, .preTransform = c.supportedTransforms & VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR ? VK_SURFACE_TRANSFORM_IDENTITY_BIT_KHR : c.currentTransform,
        .compositeAlpha = alpha, .presentMode = VK_PRESENT_MODE_FIFO_KHR, .clipped = 1};
    if (vkCreateSwapchainKHR(g_vk.dev, &ci, NULL, &g_win.chain) != VK_SUCCESS) { g_win.chain = VK_NULL_HANDLE; return 0; }
    g_win.n = 8;
    if (vkGetSwapchainImagesKHR(g_vk.dev, g_win.chain, &g_win.n, g_win.img) != VK_SUCCESS) host_fatal("too many pictures in the window");
    way_make(&g_way[0], is.format, VK_IMAGE_LAYOUT_PRESENT_SRC_KHR);
    for (uint32_t i = 0; i < g_win.n; ++i) {
        const VkImageViewCreateInfo vi = {VK_STRUCTURE_TYPE_IMAGE_VIEW_CREATE_INFO, .image = g_win.img[i], .viewType = VK_IMAGE_VIEW_TYPE_2D, .format = is.format, .subresourceRange = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 1, 0, 1}};
        VK(vkCreateImageView(g_vk.dev, &vi, NULL, &g_win.view[i]));
        g_win.fb[i] = frame_make(&g_way[0], g_win.view[i], e.width, e.height);
        VK(vkCreateSemaphore(g_vk.dev, &(VkSemaphoreCreateInfo){VK_STRUCTURE_TYPE_SEMAPHORE_CREATE_INFO, .flags = 0}, NULL, &g_win.drawn[i]));
    }
    g_win.w = e.width; g_win.h = e.height; g_win.bad = 0;
#ifdef HOST_WINDOW
    g_sent = 0;
#endif
    host_log("[pic] the screen: %ux%u, %u pictures\n", e.width, e.height, g_win.n);
    return 1;
}

void pic_window(int *w, int *h)
{
    static int set;
    const char *e = getenv("SM64_HOST_WINDOW");
    if (!set++ && e && !g_win.s) sscanf(e, "%dx%d", &g_w, &g_h);
    *w = g_w; *h = g_h;
}
int pic_there(void) { return !g_vk.windows || g_win.s; }

#ifdef __ANDROID__
static ANativeWindow *g_native;
static void rate_ask(void)                                          /* Android 11 */
{
    static int32_t (*ask)(ANativeWindow *, float, int8_t);
    if (!ask) ask = (int32_t (*)(ANativeWindow *, float, int8_t))dlsym(RTLD_DEFAULT, "ANativeWindow_setFrameRate");
    if (ask && g_native) ask(g_native, (float)g_hz, 0);
}
/* The game's activity starts the game when it has its first window; Vulkan is opened here or by the game, whichever comes first. */
u32 w2c_port_gpu_ready(P *p);
void pic_surface(void *window, int w, int h)
{
    if (window) w2c_port_gpu_ready(NULL);
    pthread_mutex_lock(&g_win_lock);
    if (window && window == (void *)g_native) { if (w != g_w || h != g_h) g_win.bad = 1; }
    else {
        chain_free();
        if (g_win.s) vkDestroySurfaceKHR(g_vk.inst, g_win.s, NULL);
        g_win.s = VK_NULL_HANDLE;
        if (g_native) ANativeWindow_release(g_native);
        g_native = window;
        if (window && g_state > 0 && g_vk.windows) {
            ANativeWindow_acquire(window);
            const VkAndroidSurfaceCreateInfoKHR ci = {VK_STRUCTURE_TYPE_ANDROID_SURFACE_CREATE_INFO_KHR, .window = window};
            if (vkCreateAndroidSurfaceKHR(g_vk.inst, &ci, NULL, &g_win.s) != VK_SUCCESS) host_log("[pic] no surface\n");
            g_win.bad = 1; ++g_win_n;
            rate_ask();
        } else g_native = NULL;
    }
    if (w > 0 && h > 0) { g_w = w; g_h = h; }
    pthread_mutex_unlock(&g_win_lock);
}
void pic_rate(int hz)
{
    if (hz == g_hz) return;
    pthread_mutex_lock(&g_win_lock); g_hz = hz; rate_ask(); pthread_mutex_unlock(&g_win_lock);
    char s[12]; snprintf(s, sizeof s, "%d", hz);
    if (host_ask) host_ask("rate ", s);                             /* some phones only hear the window (Game.java, rate). Without g_win_lock: app.c, surface() takes its own lock first */
}
#elif defined HOST_WINDOW
#include "../../linux/window.h"
void pic_surface(void *window, int w, int h)                        /* window: it is there to be drawn in, which is said once; NULL: its size */
{
    pthread_mutex_lock(&g_win_lock);
    if (window && !g_win.s && g_vk.windows) { g_win.s = window_surface(g_vk.inst); ++g_win_n; g_win.bad = 1; }
    if (w != g_w || h != g_h) g_win.bad = 1;
    g_w = w; g_h = h;
    pthread_mutex_unlock(&g_win_lock);
}
void pic_rate(int hz) { (void)g_hz; g_hz = hz; }
#elif defined __APPLE__
u32 w2c_port_gpu_ready(P *p);
/* away: an app that nobody sees must not use the graphics chip, iOS ends it for that. Who wants to draw waits. Both calls from the same thread */
void pic_rest(int away) { static int on; if (on == away) return; on = away; if (away) { gx_vk_lock(); if (g_vk.dev) vkDeviceWaitIdle(g_vk.dev); } else gx_vk_unlock(); }
void pic_surface(void *window, int w, int h)                        /* window: a CAMetalLayer, said once; NULL: its size */
{
    if (window) w2c_port_gpu_ready(NULL);
    pthread_mutex_lock(&g_win_lock);
    if (window && !g_win.s && g_vk.windows) {
        const VkMetalSurfaceCreateInfoEXT ci = {VK_STRUCTURE_TYPE_METAL_SURFACE_CREATE_INFO_EXT, .pLayer = window};
        if (vkCreateMetalSurfaceEXT(g_vk.inst, &ci, NULL, &g_win.s) != VK_SUCCESS) host_log("[pic] no surface\n");
        ++g_win_n; g_win.bad = 1;
    }
    if (w != g_w || h != g_h) g_win.bad = 1;
    g_w = w; g_h = h;
    pthread_mutex_unlock(&g_win_lock);
}
void pic_rate(int hz) { (void)g_hz; g_hz = hz; }
#else
void pic_surface(void *window, int w, int h) { (void)window; g_w = w; g_h = h; }
void pic_rate(int hz) { (void)g_hz; g_hz = hz; }
#endif

/* what the row shows next, once more if the window is a new one; 0: nothing new */
static int next(Picture *out)
{
    static int seen, stays;                                            /* so many refreshes more */
    pthread_mutex_lock(&g_lock);
    if (stays > 0) --stays;
    const int any = g_nrow > 0 && (!stays || g_nrow == ROW), again = seen != g_win_n && g_shown.over;
    if (any) {
        keep(&g_shown, &g_row[0]); stays = g_shown.hold;
        for (int k = 1; k < g_nrow; ++k) keep(&g_row[k - 1], &g_row[k]);
        keep(&g_row[--g_nrow], NULL);
    }
    seen = g_win_n;
    if (any || again) {
        *out = g_shown;
        if (out->scene) out->scene->last = g_frame;
        if (out->over) out->over->last = g_frame;
    }
    pthread_mutex_unlock(&g_lock);
    return any ? 1 : again ? 2 : 0;
}

static struct { pthread_mutex_t lock; pthread_cond_t came; uint32_t *to; int w, h, got; } g_take = {.lock = PTHREAD_MUTEX_INITIALIZER, .came = PTHREAD_COND_INITIALIZER};
static int take_wanted(void) { pthread_mutex_lock(&g_take.lock); const int is = g_take.to != NULL; pthread_mutex_unlock(&g_take.lock); return is; }
static void take(const uint32_t *px, int w, int h)
{
    pthread_mutex_lock(&g_take.lock);
    if (g_take.to) {
        if ((g_take.got = w == g_take.w && h == g_take.h)) memcpy(g_take.to, px, 4 * (size_t)w * (size_t)h);
        g_take.to = NULL;
        pthread_cond_signal(&g_take.came);
    }
    pthread_mutex_unlock(&g_take.lock);
}
int pic_take(uint32_t *to, int w, int h)
{
    struct timespec until; clock_gettime(CLOCK_REALTIME, &until); until.tv_sec += 2;
    pthread_mutex_lock(&g_take.lock);
    g_take.to = to; g_take.w = w; g_take.h = h; g_take.got = 0;
    while (g_take.to && !pthread_cond_timedwait(&g_take.came, &g_take.lock, &until)) {}
    g_take.to = NULL;
    const int got = g_take.got;
    pthread_mutex_unlock(&g_take.lock);
    return got;
}
static void shot(const Picture *p, int fly, int filter)             /* testaid.c or the player wants to save this one */
{
    static GxImage img; static VkFramebuffer fb; static int w, h; static uint32_t *px;
    way_make(&g_way[1], VK_FORMAT_B8G8R8A8_UNORM, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    if (w != g_w || h != g_h) {
        if (fb) vkDestroyFramebuffer(g_vk.dev, fb, NULL);
        gx_image_free(&img);
        w = g_w; h = g_h;
        gx_image(&img, (uint32_t)w, (uint32_t)h, 1, VK_FORMAT_B8G8R8A8_UNORM, VK_SAMPLE_COUNT_1_BIT, VK_IMAGE_USAGE_COLOR_ATTACHMENT_BIT | VK_IMAGE_USAGE_TRANSFER_SRC_BIT, VK_IMAGE_ASPECT_COLOR_BIT);
        fb = frame_make(&g_way[1], img.view, (uint32_t)w, (uint32_t)h);
        px = realloc(px, 4 * (size_t)w * (size_t)h);
        if (!px) host_fatal("out of memory");
    }
    static VkCommandBuffer cb; static VkFence done;
    if (!cb) {
        const VkCommandBufferAllocateInfo ca = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_ALLOCATE_INFO, .commandPool = g_pool, .commandBufferCount = 1};
        const VkFenceCreateInfo fi = {VK_STRUCTURE_TYPE_FENCE_CREATE_INFO, .flags = 0};
        VK(vkAllocateCommandBuffers(g_vk.dev, &ca, &cb)); VK(vkCreateFence(g_vk.dev, &fi, NULL, &done));
    }
    static GxBuffer back;
    if (back.size < 4ull * (u32)w * (u32)h) { gx_buffer_free(&back); gx_buffer(&back, 4ull * (u32)w * (u32)h, VK_BUFFER_USAGE_TRANSFER_DST_BIT); }
    const VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
    VK(vkBeginCommandBuffer(cb, &bi));
    finish(cb, &g_way[1], fb, (uint32_t)w, (uint32_t)h, g_fly[fly].set, p, filter);
    gx_barrier(cb, img.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL);
    const VkBufferImageCopy c = {.imageSubresource = {VK_IMAGE_ASPECT_COLOR_BIT, 0, 0, 1}, .imageExtent = {(uint32_t)w, (uint32_t)h, 1}};
    vkCmdCopyImageToBuffer(cb, img.img, VK_IMAGE_LAYOUT_TRANSFER_SRC_OPTIMAL, back.buf, 1, &c);
    gx_to_host(cb);
    VK(vkEndCommandBuffer(cb));
    gx_vk_submit(cb, VK_NULL_HANDLE, VK_NULL_HANDLE, done);
    VK(vkWaitForFences(g_vk.dev, 1, &done, VK_TRUE, 5000000000ull));
    VK(vkResetFences(g_vk.dev, 1, &done));
    memcpy(px, gx_buffer_read(&back), 4 * (size_t)w * (size_t)h);
    take(px, w, h);
    aid_present(px, w, h, 4 * w);
}

static void done_up(int fly)                                        /* the chip is through with what this one drew */
{
    if (!g_fly[fly].frame) return;
    VK(vkWaitForFences(g_vk.dev, 1, &g_fly[fly].fence, VK_TRUE, 5000000000ull));
    pthread_mutex_lock(&g_lock);
    if (g_done < g_fly[fly].frame) g_done = g_fly[fly].frame;
    pthread_mutex_unlock(&g_lock);
    clock_read(fly);
}

static struct { unsigned shown, idle; int64_t t0; } g_n;
/* how long the chip works on a picture: the time at its beginning and its end, read when it is through */
static VkQueryPool g_clock; static float g_tick_ns; static double g_chip_ms; static unsigned g_chip_n, g_chip_invalid, g_chip_slow;
static void clock_start(void)
{
    VkPhysicalDeviceProperties pr; vkGetPhysicalDeviceProperties(g_vk.phys, &pr);
    VkQueueFamilyProperties fam[16]; uint32_t n = 16; vkGetPhysicalDeviceQueueFamilyProperties(g_vk.phys, &n, fam);
    if (g_vk.family >= n || fam[g_vk.family].timestampValidBits < 32 || !(pr.limits.timestampPeriod > 0)) return;
    const VkQueryPoolCreateInfo ci = {VK_STRUCTURE_TYPE_QUERY_POOL_CREATE_INFO, .queryType = VK_QUERY_TYPE_TIMESTAMP, .queryCount = 2 * FLIGHT};
    if (vkCreateQueryPool(g_vk.dev, &ci, NULL, &g_clock) == VK_SUCCESS) g_tick_ns = pr.limits.timestampPeriod; else g_clock = VK_NULL_HANDLE;
}
extern void bench_present(int, int, double, double, int, int, int, int, int) __attribute__((weak));
extern void bench_gpu_sample(double, int) __attribute__((weak));
static void clock_read(int fly)
{
    uint32_t t[2];
    if (!g_clock || !g_fly[fly].clocked) return;
    g_fly[fly].clocked = 0;
    if (vkGetQueryPoolResults(g_vk.dev, g_clock, 2 * (uint32_t)fly, 2, sizeof t, t, 4, 0) != VK_SUCCESS) {
        if (bench_gpu_sample) bench_gpu_sample(0, 1);
        pthread_mutex_lock(&g_lock); ++g_chip_invalid; pthread_mutex_unlock(&g_lock); return;
    }
    const double ms = (double)(t[1] - t[0]) * g_tick_ns / 1e6;       /* 32 bits of it are enough, also over their end */
    if (bench_gpu_sample) bench_gpu_sample(ms, ms >= 1000 ? 2 : 0);
    if (ms >= 1000) { pthread_mutex_lock(&g_lock); ++g_chip_slow; pthread_mutex_unlock(&g_lock); return; }
    pthread_mutex_lock(&g_lock); g_chip_ms += ms; ++g_chip_n; pthread_mutex_unlock(&g_lock);
}
static double chip_read(int fresh, unsigned *invalid, unsigned *slow)
{
    pthread_mutex_lock(&g_lock);
    const double ms = g_chip_n ? g_chip_ms / g_chip_n : 0;
    if (invalid) *invalid = g_chip_invalid; if (slow) *slow = g_chip_slow;
    if (fresh) { g_chip_ms = 0; g_chip_n = g_chip_invalid = g_chip_slow = 0; }
    pthread_mutex_unlock(&g_lock);
    return ms;
}
double pic_chip(int fresh) { return chip_read(fresh, NULL, NULL); }
static int dropped;
static int target_fits(uint32_t w, uint32_t h, int soft)
{
    static uint32_t limit;
    static uint64_t heap;
    if (!limit) {
        VkPhysicalDeviceProperties props;
        VkPhysicalDeviceMemoryProperties mem;
        vkGetPhysicalDeviceProperties(g_vk.phys, &props);
        limit = props.limits.maxImageDimension2D;
        vkGetPhysicalDeviceMemoryProperties(g_vk.phys, &mem);
        for (uint32_t i = 0; i < mem.memoryHeapCount; ++i)
            if ((mem.memoryHeaps[i].flags & VK_MEMORY_HEAP_DEVICE_LOCAL_BIT) && mem.memoryHeaps[i].size > heap)
                heap = mem.memoryHeaps[i].size;
    }
    return w <= limit && h <= limit && (uint64_t)w * h * (soft ? 36 : 8) * FLIGHT <= heap / 3;
}
static uint32_t g_up_n; uint32_t pic_shown(void) { return __atomic_load_n(&g_up_n, __ATOMIC_RELAXED); }
static void refresh(int64_t at)                                     /* once for every refresh of the screen */
{
    const int64_t d = at - g_last;
    pthread_mutex_lock(&g_lock);
    /* a refresh or two may be missed: the shortest way between two of them is the screen's, and it may change */
    if (g_last && d > 2000000 && d < 60000000) { static int64_t least; static int n; if (!n++ || d < least) least = d; if (n >= 20 || !g_period) { g_period = least; n = 0; } }
#ifdef HOST_WINDOW
    if (window_wanted()) g_period = 1000000000ll / window_hz();         /* the monitor says so itself */
#endif
    g_last = at;
    pthread_mutex_unlock(&g_lock);
    if (!g_n.t0) g_n.t0 = at;
    if (at - g_n.t0 > 60000000000ll) {
        unsigned invalid, slow;
        const double chip = chip_read(1, &invalid, &slow);
        host_log("[pic] %u pictures in %u refreshes, %.1f a second; the chip %.1f ms a picture, %u invalid timings, %u stalls of 1000 ms or more\n",
            g_n.shown, g_n.shown + g_n.idle, (double)g_n.shown * 1e9 / (double)(at - g_n.t0), chip, invalid, slow);
        g_n.shown = g_n.idle = 0; g_n.t0 = at;
    }
    static int fly;
    done_up(fly);
    Picture p;
    pthread_mutex_lock(&g_win_lock);
    const int fresh = next(&p);
    if (!fresh) { if (bench_present) bench_present(0, 0, g_period ? 1e9 / g_period : 0, 0, 0, 0, 0, 0, 0); ++g_n.idle; pthread_mutex_unlock(&g_win_lock); return; }
    ++g_n.shown;
    const int win = g_win.s && (!g_win.bad || chain_make()) && g_win.chain, wants = aid_wants() || take_wanted();
    uint32_t i = 0;
    int got = 0;
    if (win) {
        const VkResult r = vkAcquireNextImageKHR(g_vk.dev, g_win.chain, 100000000ull, g_fly[fly].got, VK_NULL_HANDLE, &i);
        got = r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR;
        if (r != VK_SUCCESS && r != VK_TIMEOUT && r != VK_NOT_READY && r != VK_SUBOPTIMAL_KHR) g_win.bad = 1;
    }
    if (got || wants) {
        const uint32_t render = __atomic_load_n(&g_render, __ATOMIC_RELAXED);
        const int aa = (int)(render & 1), filter = (int)(render >> 1 & 3);
        const uint32_t w = got ? g_win.w : (uint32_t)g_w, h = got ? g_win.h : (uint32_t)g_h;
        if (got && p.over && (w != (uint32_t)g_w || h != (uint32_t)g_h)) {       /* made for the size the window had a moment ago */
            const double sx = (double)w / g_w, sy = (double)h / g_h;
            p.dst[0] = (int)(p.dst[0] * sx); p.dst[2] = (int)(p.dst[2] * sx); p.dst[1] = (int)(p.dst[1] * sy); p.dst[3] = (int)(p.dst[3] * sy);
        }
        const VkCommandBuffer cb = g_fly[fly].cb;
        static uint32_t ceiling = 200, fallback_w, fallback_h, fallback_render;
        static int no_msaa;
        if (w != fallback_w || h != fallback_h || render != fallback_render) {
            ceiling = 200; no_msaa = 0; fallback_w = w; fallback_h = h; fallback_render = render;
        }
        uint32_t three = (render >> 3) & 255;
        if (three > ceiling) three = ceiling;
        const VkCommandBufferBeginInfo bi = {VK_STRUCTURE_TYPE_COMMAND_BUFFER_BEGIN_INFO, .flags = VK_COMMAND_BUFFER_USAGE_ONE_TIME_SUBMIT_BIT};
        GxTarget *target = &g_fly[fly].three;
        if (p.scene && p.dst[2] > 0 && p.dst[3] > 0) {
            for (;;) {
                uint32_t tw = ((uint32_t)p.dst[2] * three + 99) / 100, th = ((uint32_t)p.dst[3] * three + 99) / 100;
                int soft = aa && !no_msaa;
                if ((three <= 100 || target_fits(tw, th, soft)) && gx_target(target, tw, th, soft)) break;
                if (three > 100) ceiling = three = 100;
                else if (soft) no_msaa = 1;
                else if (three > 25) ceiling = three = three > 50 ? 50 : 25;
                else host_fatal("Cannot allocate the smallest Vulkan target");
            }
        } else if (!target->fb && !gx_target(target, 16, 16, 0)) host_fatal("Cannot allocate the menu target");
        VK(vkBeginCommandBuffer(cb, &bi));
        if (g_clock) { vkCmdResetQueryPool(cb, g_clock, 2 * (uint32_t)fly, 2); vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_TOP_OF_PIPE_BIT, g_clock, 2 * (uint32_t)fly); }
        if (p.scene) gx_scene_draw(p.scene->s, cb, &g_fly[fly].three);
        else gx_barrier(cb, g_fly[fly].three.picture.img, VK_IMAGE_ASPECT_COLOR_BIT, VK_IMAGE_LAYOUT_UNDEFINED, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL);
        const VkDescriptorImageInfo ii = {three != 100 ? g_smooth : g_near, g_fly[fly].three.picture.view, VK_IMAGE_LAYOUT_SHADER_READ_ONLY_OPTIMAL};
        const VkDescriptorBufferInfo bu = {p.over->buf.buf, 0, VK_WHOLE_SIZE};
        const VkWriteDescriptorSet wr[2] = {{VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_fly[fly].set, .dstBinding = 0, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_COMBINED_IMAGE_SAMPLER, .pImageInfo = &ii},
            {VK_STRUCTURE_TYPE_WRITE_DESCRIPTOR_SET, .dstSet = g_fly[fly].set, .dstBinding = 1, .descriptorCount = 1, .descriptorType = VK_DESCRIPTOR_TYPE_STORAGE_BUFFER, .pBufferInfo = &bu}};
        vkUpdateDescriptorSets(g_vk.dev, 2, wr, 0, NULL);
        if (got) finish(cb, &g_way[0], g_win.fb[i], w, h, g_fly[fly].set, &p, filter);
        if (g_clock) { vkCmdWriteTimestamp(cb, VK_PIPELINE_STAGE_BOTTOM_OF_PIPE_BIT, g_clock, 2 * (uint32_t)fly + 1); g_fly[fly].clocked = 1; }
        VK(vkEndCommandBuffer(cb));
        VK(vkResetFences(g_vk.dev, 1, &g_fly[fly].fence));
        gx_vk_submit(cb, got ? g_fly[fly].got : VK_NULL_HANDLE, got ? g_win.drawn[i] : VK_NULL_HANDLE, g_fly[fly].fence);
        if (got) {
            VkPresentInfoKHR pi = {VK_STRUCTURE_TYPE_PRESENT_INFO_KHR, .waitSemaphoreCount = 1, .pWaitSemaphores = &g_win.drawn[i], .swapchainCount = 1, .pSwapchains = &g_win.chain, .pImageIndices = &i};
#ifdef HOST_WINDOW
            const uint64_t id = g_sent + 1;
            const VkPresentIdKHR pid = {VK_STRUCTURE_TYPE_PRESENT_ID_KHR, .swapchainCount = 1, .pPresentIds = &id};
            if (g_vk.waits) pi.pNext = &pid;
#endif
            gx_vk_lock();
            const VkResult r = vkQueuePresentKHR(g_vk.queue, &pi);
            gx_vk_unlock();
#ifdef HOST_WINDOW
            if (r == VK_SUCCESS || r == VK_SUBOPTIMAL_KHR) g_sent = id;
#endif
            if (r != VK_SUCCESS && r != VK_SUBOPTIMAL_KHR) g_win.bad = 1; else { __atomic_add_fetch(&g_up_n, 1, __ATOMIC_RELAXED); driver_shown();
                int screen_w = (int)w, screen_h = (int)h;
#ifdef HOST_WINDOW
                int hz;
                host_screen(&screen_w, &screen_h, &hz);
#endif
                if (bench_present) bench_present(fresh == 1, __atomic_exchange_n(&dropped, 0, __ATOMIC_RELAXED), g_period ? 1e9 / g_period : 0, 0,
                    p.scene ? (int)target->w : p.dst[2], p.scene ? (int)target->h : p.dst[3], no_msaa && aa ? 0 : (int)three, screen_w, screen_h);
            }
        }
        if (wants) shot(&p, fly, filter);
    }
    if (!wants) aid_present(NULL, g_w, g_h, 0);
    pthread_mutex_lock(&g_lock);
    if (got || wants) g_fly[fly].frame = g_frame;                   /* else nothing was drawn: free with the ones before it */
    ++g_frame;
    pthread_mutex_unlock(&g_lock);
    if (got || wants) fly = (fly + 1) % FLIGHT;
    else { done_up(!fly); done_up(fly); pthread_mutex_lock(&g_lock); g_done = g_frame - 1; pthread_mutex_unlock(&g_lock); }
    pthread_mutex_unlock(&g_win_lock);
}

#ifdef __ANDROID__
static AChoreographer *g_chor;
static uint64_t g_beat;
#pragma clang diagnostic ignored "-Wdeprecated-declarations"
static void beat(long t, void *x) { (void)x; g_beat = host_clock_ns(0); AChoreographer_postFrameCallback(g_chor, beat, NULL); refresh((int64_t)t); }
static void *screen_main(void *x)
{
    host_worker();
    ALooper_prepare(0);
    g_chor = AChoreographer_getInstance();
    AChoreographer_postFrameCallback(g_chor, beat, NULL);
    while (!g_stop) {
        ALooper_pollOnce(100, NULL, NULL, NULL);
        /* a phone whose screen is off has no refreshes, and the game online goes on: the row must empty itself */
        if (host_clock_ns(0) - g_beat > 200000000ull) refresh((int64_t)host_clock_ns(0));
    }
    return x;
}
#else
#ifdef HOST_WINDOW
/* In step with the monitor: the last picture is waited for until it is up, and that moment is the refresh. Where a driver can't say it, or nothing new was shown, the clock counts on. */
static void *window_main(void *x)
{
    int timeouts = 0;
    PFN_vkWaitForPresentKHR shown = g_vk.waits ? (PFN_vkWaitForPresentKHR)vkGetDeviceProcAddr(g_vk.dev, "vkWaitForPresentKHR") : NULL;
    int64_t at = (int64_t)host_clock_ns(0);
    uint64_t seen = 0;
    host_log("[pic] pictures %s\n", shown ? "in step with the monitor" : "by the clock");
    while (!g_stop) {
        const int64_t step = 1000000000ll / window_hz();
        int up = 0;
        if (shown && g_sent && g_sent != seen && g_win.chain) {
            /* Some compositors advertise present waits but never signal them. */
            VkResult r = shown(g_vk.dev, g_win.chain, g_sent, (uint64_t)step * 3);
            up = r == VK_SUCCESS;
            timeouts = r == VK_TIMEOUT ? timeouts + 1 : 0;
            if (timeouts >= 3) {
                host_log("[pic] no presentation feedback, using monitor clock\n");
                shown = NULL;
            }
        }
        seen = g_sent;
        int64_t now = (int64_t)host_clock_ns(0);
        at += step;
        if ((!up || now + step / 2 < at) && at > now) { host_sleep_ns((uint64_t)(at - now)); now = at; }
        const int64_t off = now - at;                               /* a little is this thread waking up late, more is a refresh missed */
        at = off > step / 2 || off < -step / 2 ? now : up ? at + off / 8 : at;
        refresh(at);
    }
    return x;
}
#endif
static void *screen_main(void *x)
{
#ifdef HOST_WINDOW
    if (window_wanted()) return window_main(x);
#endif
    const char *e = getenv("SM64_HOST_HZ");
    const int64_t step = 1000000000ll / (e && atoi(e) > 0 ? atoi(e) : 60);
    int64_t at = (int64_t)host_clock_ns(0);
    while (!g_stop) {
        const int64_t now = (int64_t)host_clock_ns(0);
        if (at + step > now) host_sleep_ns((uint64_t)(at + step - now)); else at = now - step;
        refresh(at += step);
    }
    return x;
}
#endif

int pic_refresh(int64_t *last, int64_t *period, int *waiting)
{
    pthread_mutex_lock(&g_lock);
    *last = g_last; *period = g_period; *waiting = g_nrow;
    pthread_mutex_unlock(&g_lock);
    return *period > 0;
}

/* ------------------------------------------------------------------- for the game */
static pthread_t g_thread;
u32 w2c_port_gpu_ready(P *p)
{
    (void)p;
    static pthread_mutex_t once = PTHREAD_MUTEX_INITIALIZER;
    pthread_mutex_lock(&once);
    if (!g_state) {
        g_state = gx_vk_open() ? 1 : -1;
        if (g_state < 0) host_fatal("this device has no Vulkan 1.1 graphics, which the game's picture needs");
        screen_start();
        pthread_create(&g_thread, NULL, screen_main, NULL);
    }
    pthread_mutex_unlock(&once);
    const char *e = getenv("SM64_HOST_GPU");                        /* 0: the game draws its 3D itself, the reference */
    return !(e && *e == '0');
}
void pic_stop(void)
{
    if (g_state <= 0 || g_stop) return;
    g_stop = 1;
    pthread_join(g_thread, NULL);
    gx_vk_lock(); vkDeviceWaitIdle(g_vk.dev); gx_vk_unlock();
#ifdef __ANDROID__
    gx_vk_keep(1);
#endif
}
void pic_close(void)                                                 /* after pic_stop: all of it is given back, the window's pictures first */
{
    if (g_state <= 0) return;
    pthread_mutex_lock(&g_win_lock);
#if defined __ANDROID__ || defined HOST_WINDOW || defined __APPLE__
    chain_free();
    if (g_win.s) vkDestroySurfaceKHR(g_vk.inst, g_win.s, NULL);
    g_win.s = VK_NULL_HANDLE;
#endif
    gx_vk_close(); g_state = -1;
    pthread_mutex_unlock(&g_win_lock);
}
u32 w2c_port_gpu_card_ok(P *p) { static int is = -1; if (is < 0) { const char *e = getenv("SM64_HOST_CARD"); is = !(e && *e == '0'); } return is && w2c_port_gpu_ready(p); }

u32 w2c_port_gpu_draw(P *p, u32 at)
{
    (void)p;
    Scene *s = NULL;
    for (int k = 0; !s; ++k) {
        pthread_mutex_lock(&g_lock);
        if (g_new) --g_new->holds;
        g_new = NULL;
        for (size_t i = 0; i < sizeof g_scene / sizeof *g_scene && !s; ++i) if (!g_scene[i].holds && g_scene[i].last <= g_done) { s = &g_scene[i]; s->holds = 1; }
        g_new = s;
        pthread_mutex_unlock(&g_lock);
        if (!s && k > 200) return 0;
        if (!s) host_sleep_ns(500000);
    }
    if (!s->s) s->s = gx_scene_new();
    return (u32)gx_scene_load(s->s, at);
}

void w2c_port_gpu_read(P *p, u32 fb, u32 cover)
{
    (void)p;
    int w, h;
    if (!g_new) return;
    const uint32_t *px = gx_scene_read(g_new->s, &w, &h);
    const u32 stride = (u32)gx_scene_stride(g_new->s);
    if (!mem_ok(fb, 4ull * stride * (u32)h) || !mem_ok(cover, (uint64_t)stride * (u32)h)) return;
    for (int y = 0; y < h; ++y, px += w) {
        u32 *to = (u32 *)(void *)mem_at(fb + 4 * (u32)y * stride, 4 * (u32)w); uint8_t *is = mem_at(cover + (u32)y * stride, (u32)w);
        for (int x = 0; x < w; ++x) { const u32 v = px[x]; to[x] = v >> 24 ? v | 0xFF000000u : to[x]; is[x] = v >> 24 != 0; }
    }
}

static u32 show(const Picture *p)
{
    static int late;                                                /* graphics that can't keep up lose pictures: the game goes on at its own speed, or its sound breaks up */
    const uint64_t t0 = host_clock_ns(0);
    pthread_mutex_lock(&g_lock);
    while (g_nrow == ROW && !late && host_clock_ns(0) - t0 < (g_period ? (uint64_t)g_period * 3 / 2 : 40000000ull)) {     /* full: until the next refresh takes one */
        pthread_mutex_unlock(&g_lock);
        host_sleep_ns(300000);
        pthread_mutex_lock(&g_lock);
    }
    __atomic_add_fetch(&g_made, 1, __ATOMIC_RELAXED);
    late = g_nrow == ROW;
    if (late) __atomic_add_fetch(&dropped, 1, __ATOMIC_RELAXED);
    Picture q = *p; q.hold = g_hold;
    keep(&g_row[late ? ROW - 1 : g_nrow++], &q);
    pthread_mutex_unlock(&g_lock);
    return (u32)((host_clock_ns(0) - t0) / 1000);
}

static int clamp_fade(int f) { return f < 0 ? 0 : f > 4096 ? 4096 : f; }

u32 w2c_port_gpu_present(P *p, u32 at)
{
    (void)p;
    Card c;
    if (!mem_ok(at, sizeof c) || !g_new) return (u32)-1;
    memcpy(&c, mem_at(at, sizeof c), sizeof c);
    Picture q = {.scene = g_new, .fade = clamp_fade(c.fade), .white = c.white != 0};
    if (!(q.over = over(c.fb, c.stride, c.w, c.h, q.fade, 0))) return (u32)-1;
    memcpy(q.dst, c.dst, sizeof q.dst);
    const u32 waited = show(&q);
    over_let(q.over);
    return waited;
}

u32 w2c_port_gpu_compose(P *p, u32 at)
{
    (void)p;
    Compose c;
    if (!mem_ok(at, sizeof c) || !g_new) return 0;
    memcpy(&c, mem_at(at, sizeof c), sizeof c);
    if (c.slot < 1 || c.slot > 2) return 0;
    Picture q = {.scene = g_new, .fade = clamp_fade(c.fade), .white = c.white != 0};
    const int between = c.slot == 2;
    static int slid;                                                /* the tick's own has pieces on their way, which are elsewhere between */
    if (!between) slid = vr_moves.slide;
    Over *made = NULL;
    if (between && !slid && !moves_any(&vr_moves, 1, q.fade) && !(g_mask.at && q.fade) && g_held[1].over && !g_held[1].over->masked) q.over = g_held[1].over;
    else if (!(q.over = made = over(c.fb, c.stride, c.w, c.h, q.fade, between))) return 0;
    pthread_mutex_lock(&g_lock);
    keep(&g_held[c.slot], &q);
    pthread_mutex_unlock(&g_lock);
    over_let(made);
    return 1;
}

u32 w2c_port_gpu_show(P *p, u32 at)
{
    (void)p;
    Show s;
    if (!mem_ok(at, sizeof s)) return (u32)-1;
    memcpy(&s, mem_at(at, sizeof s), sizeof s);
    if ((s.slot != 1 && s.slot != 2) || !g_held[s.slot].over) return (u32)-1;
    Picture q = g_held[s.slot];
    memcpy(q.dst, s.dst, sizeof q.dst);
    return show(&q);
}

/* a finished picture: rows of 0xXXRRGGBB */
u32 w2c_port_present(P *p, u32 src, u32 sw, u32 sh, u32 stride_u, u32 dx, u32 dy, u32 dw, u32 dh)
{
    (void)p;
    const int32_t stride = (int32_t)stride_u;
    const int64_t last = (int64_t)src + (int64_t)(sh - 1) * stride;
    if (!sw || !sh || sw > 8192 || sh > 8192 || last < 0 || last >> 32 || !mem_ok((u32)last, 4ull * sw) || !mem_ok(src, 4ull * sw)) return 0;
    w2c_port_gpu_ready(NULL);
    Over *o = over_free((size_t)sw * sh);
    if (!o) return 0;
    for (u32 y = 0; y < sh; ++y) memcpy((uint32_t *)o->buf.at + (size_t)y * sw, mem_at((u32)((int64_t)src + (int64_t)y * stride), 4), 4 * (size_t)sw);
    o->w = (int)sw; o->h = (int)sh; o->whole = 1; o->masked = 0; o->bw = 0;
    memset(o->name, 0, sizeof o->name); memset(o->chat, 0, sizeof o->chat);
    const Picture q = {.over = o, .dst = {(int)dx, (int)dy, (int)dw, (int)dh}};
    const u32 waited = show(&q);
    over_let(o);
    return waited;
}

/* 2D that the 3D shows through (compose.frag): such a pixel, and it over d */
static int sheer(uint32_t o) { return o >> 29 == 6; }
static uint32_t through(uint32_t o, uint32_t d)
{
    uint32_t out = 0xFF000000u;
    for (int k = 0; k < 3; ++k) { const uint32_t v = ((o >> 5 * k & 31) * 255 / 31 * (o >> 16 & 31) + (d >> 8 * k & 255) * (o >> 24 & 31)) / 16; out |= (v > 255 ? 255 : v) << 8 * k; }
    return out;
}
static uint32_t faded(uint32_t c, int fade, int white)
{
    uint32_t out = 0xFF000000u;
    for (int k = 0; k < 24; k += 8) {
        const int v = (int)(c >> k & 255);
        out |= (uint32_t)(white ? v + ((255 - v) * fade >> 12) : v - (v * fade >> 12)) << k;
    }
    return out;
}

/* The kept picture as an ordinary one: hal/gpu_raster.cpp, cp_combine, the brightness mask's take, cp_fade. */
u32 w2c_port_gpu_settle(P *p, u32 at)
{
    (void)p;
    Settle s;
    int w, h;
    if (!g_new || !mem_ok(at, sizeof s)) return 0;
    memcpy(&s, mem_at(at, sizeof s), sizeof s);
    gx_scene_size(g_new->s, &w, &h);
    if (s.w != w || s.h != h || s.stride < s.w || !mem_ok(s.fb, 4ull * (u32)s.stride * (u32)s.h) ||
        (s.cover && !mem_ok(s.cover, (uint64_t)s.stride * (u32)s.h)) || (s.mask && !mem_ok(s.mask, (uint64_t)(u32)s.mask_stride * (u32)s.h)) ||
        (s.sink && !mem_ok(s.sink, 4ull * (u32)s.stride * (u32)s.h))) return 0;
    const uint32_t *px = gx_scene_read(g_new->s, &w, &h);
    const uint32_t clear = 0xFF000000u | gx_scene_clear(g_new->s);
    const int fade = clamp_fade(s.fade);
    for (int y = 0; y < h; ++y, px += w) {
        uint32_t *d = (uint32_t *)(void *)mem_at(s.fb + 4 * (u32)(y * s.stride), 4);
        for (int x = 0; x < w; ++x) {
            const int cov = px[x] >> 24 != 0, in = x >= s.rect[0] && x < s.rect[0] + s.rect[2] && y >= s.rect[1] && y < s.rect[1] + s.rect[3];
            const uint32_t o = d[x], mode = o >> 24, under = cov ? px[x] : in ? clear : s.outside;
            if (s.sink) st32(s.sink + 4 * (u32)(y * s.stride + x), under | 0xFF000000u);
            const int two = mode == 0xFF || (mode == 0xFE && !cov) || sheer(o);
            const uint32_t c = sheer(o) ? through(o, under) : two ? o : under;
            int take = 1;
            if (s.mask) {
                const int code = ld8(s.mask + (u32)(y * s.mask_stride + x)), three = code & (s.clear_opaque || (s.shown3d && cov) ? 1 : 2);
                take = two ? code >> 2 & 1 : three != 0;
            }
            d[x] = fade && take ? faded(c, fade, s.white) : c | 0xFF000000u;
            if (s.cover) st8(s.cover + (u32)(y * s.stride + x), (uint8_t)cov);
        }
    }
    return 1;
}
