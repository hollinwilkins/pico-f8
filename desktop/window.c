// The desktop window: GLFW for the window and keyboard, WebGPU (wgpu-native)
// for drawing, set up the same way as scriblz. hw_gutil.h (from scriblz)
// creates the WebGPU device and the window's surface.
//
// Each frame, the 128x128 colour indices are copied into a small texture and
// a WGSL shader looks up the palette and scales the image up with no
// smoothing: the job the scanout block does in hardware.
#include "window.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define HWGUTIL_IMPLEMENTATION
#define HWGUTIL_STATIC
#define HWGUTIL_GLFW3WEBGPU_ENABLED
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "hw_gutil.h"
#pragma GCC diagnostic pop

#include "pf8_palette.h"

static const char shader_source[] =
    "struct Palette { colors: array<vec4f, 16> };\n"
    "@group(0) @binding(0) var screen: texture_2d<u32>;\n"
    "@group(0) @binding(1) var<uniform> palette: Palette;\n"
    "struct VertexOut { @builtin(position) pos: vec4f, @location(0) uv: vec2f };\n"
    "@vertex fn vs(@builtin(vertex_index) i: u32) -> VertexOut {\n"
    "    // one triangle that covers the whole viewport\n"
    "    var corners = array<vec2f, 3>(vec2f(-1, -1), vec2f(3, -1), vec2f(-1, 3));\n"
    "    var out: VertexOut;\n"
    "    out.pos = vec4f(corners[i], 0, 1);\n"
    "    out.uv = corners[i] * vec2f(0.5, -0.5) + vec2f(0.5, 0.5);\n"
    "    return out;\n"
    "}\n"
    "@fragment fn fs(in: VertexOut) -> @location(0) vec4f {\n"
    "    let xy = vec2i(clamp(in.uv * 128.0, vec2f(0.0), vec2f(127.0)));\n"
    "    let index = textureLoad(screen, xy, 0).r;\n"
    "    return palette.colors[index & 15u];\n"
    "}\n";

static struct {
    GLFWwindow *window;
    hwgutil_wgpu_context gpu;
    WGPUSurface surface;
    WGPUTextureFormat format;
    int width, height;  // framebuffer size the surface is configured for
    WGPUTexture screen;
    WGPUBuffer palette;
    WGPURenderPipeline pipeline;
    WGPUBindGroup bind_group;
} w;

static WGPUStringView text(const char *s) { return (WGPUStringView){s, WGPU_STRLEN}; }

static void configure_surface(void)
{
    glfwGetFramebufferSize(w.window, &w.width, &w.height);
    if (w.width <= 0 || w.height <= 0) return;
    WGPUSurfaceConfiguration config = WGPU_SURFACE_CONFIGURATION_INIT;
    config.device = w.gpu.device;
    config.format = w.format;
    config.usage = WGPUTextureUsage_RenderAttachment;
    config.width = (uint32_t)w.width;
    config.height = (uint32_t)w.height;
    config.presentMode = WGPUPresentMode_Fifo;  // wait for vsync
    config.alphaMode = WGPUCompositeAlphaMode_Auto;
    wgpuSurfaceConfigure(w.surface, &config);
}

static bool is_srgb(WGPUTextureFormat f)
{
    return f == WGPUTextureFormat_BGRA8UnormSrgb || f == WGPUTextureFormat_RGBA8UnormSrgb;
}

static float srgb_to_linear(float c)
{
    return c <= 0.04045f ? c / 12.92f : powf((c + 0.055f) / 1.055f, 2.4f);
}

static void upload_palette(void)
{
    float colors[16][4];
    for (int i = 0; i < 16; i++) {
        for (int ch = 0; ch < 3; ch++) {
            float c = (float)((pf8_palette_rgb[i] >> (16 - 8 * ch)) & 0xFF) / 255.0f;
            // An sRGB surface converts back on output, so give it linear values.
            colors[i][ch] = is_srgb(w.format) ? srgb_to_linear(c) : c;
        }
        colors[i][3] = 1.0f;
    }
    wgpuQueueWriteBuffer(w.gpu.queue, w.palette, 0, colors, sizeof colors);
}

static bool create_pipeline(void)
{
    WGPUShaderSourceWGSL wgsl = WGPU_SHADER_SOURCE_WGSL_INIT;
    wgsl.code = text(shader_source);
    WGPUShaderModuleDescriptor module_desc = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    module_desc.nextInChain = &wgsl.chain;
    WGPUShaderModule module = wgpuDeviceCreateShaderModule(w.gpu.device, &module_desc);
    if (!module) return false;

    WGPUColorTargetState target = WGPU_COLOR_TARGET_STATE_INIT;
    target.format = w.format;
    WGPUFragmentState fragment = WGPU_FRAGMENT_STATE_INIT;
    fragment.module = module;
    fragment.entryPoint = text("fs");
    fragment.targetCount = 1;
    fragment.targets = &target;

    WGPURenderPipelineDescriptor desc = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
    desc.vertex.module = module;
    desc.vertex.entryPoint = text("vs");
    desc.fragment = &fragment;
    w.pipeline = wgpuDeviceCreateRenderPipeline(w.gpu.device, &desc);
    wgpuShaderModuleRelease(module);
    if (!w.pipeline) return false;

    WGPUTextureDescriptor tex = WGPU_TEXTURE_DESCRIPTOR_INIT;
    tex.size = (WGPUExtent3D){128, 128, 1};
    tex.format = WGPUTextureFormat_R8Uint;
    tex.usage = WGPUTextureUsage_TextureBinding | WGPUTextureUsage_CopyDst;
    w.screen = wgpuDeviceCreateTexture(w.gpu.device, &tex);

    WGPUBufferDescriptor buf = WGPU_BUFFER_DESCRIPTOR_INIT;
    buf.size = 16 * 4 * sizeof(float);
    buf.usage = WGPUBufferUsage_Uniform | WGPUBufferUsage_CopyDst;
    w.palette = wgpuDeviceCreateBuffer(w.gpu.device, &buf);
    if (!w.screen || !w.palette) return false;

    WGPUTextureView view = wgpuTextureCreateView(w.screen, NULL);
    WGPUBindGroupEntry entries[2] = {WGPU_BIND_GROUP_ENTRY_INIT, WGPU_BIND_GROUP_ENTRY_INIT};
    entries[0].binding = 0;
    entries[0].textureView = view;
    entries[1].binding = 1;
    entries[1].buffer = w.palette;
    entries[1].size = buf.size;
    WGPUBindGroupDescriptor group = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
    group.layout = wgpuRenderPipelineGetBindGroupLayout(w.pipeline, 0);
    group.entryCount = 2;
    group.entries = entries;
    w.bind_group = wgpuDeviceCreateBindGroup(w.gpu.device, &group);
    wgpuBindGroupLayoutRelease(group.layout);
    wgpuTextureViewRelease(view);
    return w.bind_group != NULL;
}

bool pf8w_open(const char *title, int scale)
{
    if (!glfwInit()) {
        fprintf(stderr, "window: GLFW could not start\n");
        return false;
    }
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);  // WebGPU draws, not OpenGL
    w.window = glfwCreateWindow(128 * scale, 128 * scale, title, NULL, NULL);
    if (!w.window) {
        fprintf(stderr, "window: could not create the window\n");
        return false;
    }
    if (!hwgutil_wgpu_context_init(&w.gpu)) {
        fprintf(stderr, "window: could not start WebGPU\n");
        return false;
    }
    w.surface = hwgutil_glfw3wgpu_create_surface(w.gpu.instance, w.window);
    if (!w.surface) {
        fprintf(stderr, "window: could not create a WebGPU surface\n");
        return false;
    }
    WGPUSurfaceCapabilities caps = WGPU_SURFACE_CAPABILITIES_INIT;
    wgpuSurfaceGetCapabilities(w.surface, w.gpu.adapter, &caps);
    if (caps.formatCount == 0) {
        fprintf(stderr, "window: the surface offers no formats\n");
        return false;
    }
    w.format = caps.formats[0];
    wgpuSurfaceCapabilitiesFreeMembers(caps);

    configure_surface();
    if (!create_pipeline()) {
        fprintf(stderr, "window: could not create the render pipeline\n");
        return false;
    }
    upload_palette();
    return true;
}

bool pf8w_poll(void)
{
    glfwPollEvents();
    if (glfwGetKey(w.window, GLFW_KEY_ESCAPE) == GLFW_PRESS) glfwSetWindowShouldClose(w.window, 1);
    return !glfwWindowShouldClose(w.window);
}

// PICO-8's player 0 keys (docs/research/r1-pico8-behaviour.md, Appendix B).
int pf8w_buttons(void)
{
    static const int keys[6][3] = {
        {GLFW_KEY_LEFT, -1, -1}, {GLFW_KEY_RIGHT, -1, -1},
        {GLFW_KEY_UP, -1, -1},   {GLFW_KEY_DOWN, -1, -1},
        {GLFW_KEY_Z, GLFW_KEY_C, GLFW_KEY_N},  // O
        {GLFW_KEY_X, GLFW_KEY_V, GLFW_KEY_M},  // X
    };
    int bits = 0;
    for (int b = 0; b < 6; b++)
        for (int k = 0; k < 3; k++)
            if (keys[b][k] >= 0 && glfwGetKey(w.window, keys[b][k]) == GLFW_PRESS) bits |= 1 << b;
    return bits;
}

double pf8w_time(void) { return glfwGetTime(); }

void pf8w_show(const uint8_t frame[128 * 128])
{
    int fw, fh;
    glfwGetFramebufferSize(w.window, &fw, &fh);
    if (fw <= 0 || fh <= 0) return;  // minimised
    if (fw != w.width || fh != w.height) configure_surface();

    WGPUTexelCopyTextureInfo dst = WGPU_TEXEL_COPY_TEXTURE_INFO_INIT;
    dst.texture = w.screen;
    WGPUTexelCopyBufferLayout layout = WGPU_TEXEL_COPY_BUFFER_LAYOUT_INIT;
    layout.bytesPerRow = 128;
    layout.rowsPerImage = 128;
    WGPUExtent3D size = {128, 128, 1};
    wgpuQueueWriteTexture(w.gpu.queue, &dst, frame, 128 * 128, &layout, &size);

    WGPUSurfaceTexture surface_tex = WGPU_SURFACE_TEXTURE_INIT;
    wgpuSurfaceGetCurrentTexture(w.surface, &surface_tex);
    if (surface_tex.status != WGPUSurfaceGetCurrentTextureStatus_SuccessOptimal &&
        surface_tex.status != WGPUSurfaceGetCurrentTextureStatus_SuccessSuboptimal) {
        if (surface_tex.texture) wgpuTextureRelease(surface_tex.texture);
        configure_surface();
        return;
    }
    WGPUTextureView target = wgpuTextureCreateView(surface_tex.texture, NULL);

    WGPUCommandEncoder enc = wgpuDeviceCreateCommandEncoder(w.gpu.device, NULL);
    WGPURenderPassColorAttachment color = WGPU_RENDER_PASS_COLOR_ATTACHMENT_INIT;
    color.view = target;
    color.loadOp = WGPULoadOp_Clear;
    color.storeOp = WGPUStoreOp_Store;
    color.clearValue = (WGPUColor){0, 0, 0, 1};
    WGPURenderPassDescriptor pass_desc = WGPU_RENDER_PASS_DESCRIPTOR_INIT;
    pass_desc.colorAttachmentCount = 1;
    pass_desc.colorAttachments = &color;
    WGPURenderPassEncoder pass = wgpuCommandEncoderBeginRenderPass(enc, &pass_desc);

    // The largest whole multiple of 128 that fits, centred, black around it.
    int side = (fw < fh ? fw : fh) / 128 * 128;
    if (side == 0) side = fw < fh ? fw : fh;
    wgpuRenderPassEncoderSetViewport(pass, (float)((fw - side) / 2), (float)((fh - side) / 2),
                                     (float)side, (float)side, 0.0f, 1.0f);
    wgpuRenderPassEncoderSetPipeline(pass, w.pipeline);
    wgpuRenderPassEncoderSetBindGroup(pass, 0, w.bind_group, 0, NULL);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    wgpuRenderPassEncoderEnd(pass);
    wgpuRenderPassEncoderRelease(pass);

    WGPUCommandBuffer cmd = wgpuCommandEncoderFinish(enc, NULL);
    wgpuQueueSubmit(w.gpu.queue, 1, &cmd);
    wgpuCommandBufferRelease(cmd);
    wgpuCommandEncoderRelease(enc);
    wgpuSurfacePresent(w.surface);
    wgpuTextureViewRelease(target);
    wgpuTextureRelease(surface_tex.texture);
}

void pf8w_close(void)
{
    if (w.bind_group) wgpuBindGroupRelease(w.bind_group);
    if (w.pipeline) wgpuRenderPipelineRelease(w.pipeline);
    if (w.palette) wgpuBufferRelease(w.palette);
    if (w.screen) wgpuTextureRelease(w.screen);
    if (w.surface) wgpuSurfaceRelease(w.surface);
    if (w.gpu.device) hwgutil_wgpu_context_release(&w.gpu);
    if (w.window) glfwDestroyWindow(w.window);
    glfwTerminate();
    memset(&w, 0, sizeof w);
}
