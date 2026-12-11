enum Op : unsigned { Black, Restore, Validity, Extend, Correct, Changes, Tint, Count };
struct Draw {
    Op op;
    WGPUTextureView source, coverage, original;
};
#include "shader.inl"
#include "pyramid.inl"
struct Pipeline { WGPURenderPipeline pipe{}; WGPUBindGroupLayout group{}; };
Pipeline pipelines[Count]{};
uint64_t layoutKey{};
void releasePipelines() {
    for (auto& p : pipelines) {
        if (p.group) wgpuBindGroupLayoutRelease(p.group);
        if (p.pipe) wgpuRenderPipelineRelease(p.pipe);
        p = {};
    }
}
bool prepare(const GfxDrawContext& ctx) {
    const auto& layout = ctx.layout;
    if (layoutKey == layout.key && pipelines[Tint].pipe) return true;
    releasePipelines();
    WGPUShaderSourceWGSL code = WGPU_SHADER_SOURCE_WGSL_INIT;
    code.code = {shader, WGPU_STRLEN};
    WGPUShaderModuleDescriptor md = WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    md.nextInChain = &code.chain;
    md.label = {"Water Refraction Bleed Fix", WGPU_STRLEN};
    auto module = wgpuDeviceCreateShaderModule(ctx.device, &md);
    if (!module) return false;
    const char* names[] = {"black","restore","validity","extend","correct","changes","tint"};
    bool ok = true;
    for (unsigned i=0; i<Count && ok; ++i) {
        WGPUBlendState blend = WGPU_BLEND_STATE_INIT;
        blend.color.srcFactor = WGPUBlendFactor_SrcAlpha;
        blend.color.dstFactor = WGPUBlendFactor_OneMinusSrcAlpha;
        blend.alpha.srcFactor = WGPUBlendFactor_Zero;
        blend.alpha.dstFactor = WGPUBlendFactor_One;
        WGPUColorTargetState targets[GFX_MAX_COLOR_ATTACHMENTS];
        WGPUFragmentState fs = WGPU_FRAGMENT_STATE_INIT;
        fs.targetCount = gfx_init_color_target_states(&layout, targets,
            (i >= Correct) ? &blend : nullptr, WGPUColorWriteMask_All);
        fs.targets = targets;
        fs.module = module;
        fs.entryPoint = {names[i], WGPU_STRLEN};
        WGPUDepthStencilState z = WGPU_DEPTH_STENCIL_STATE_INIT;
        z.format = layout.depth_stencil_format;
        z.depthCompare = WGPUCompareFunction_Always;
        z.depthWriteEnabled = WGPUOptionalBool_False;
        WGPURenderPipelineDescriptor pd = WGPU_RENDER_PIPELINE_DESCRIPTOR_INIT;
        pd.label = {names[i], WGPU_STRLEN};
        pd.vertex.module = module;
        pd.vertex.entryPoint = {"vs", WGPU_STRLEN};
        pd.primitive.topology = WGPUPrimitiveTopology_TriangleList;
        pd.multisample.count = layout.sample_count;
        pd.depthStencil = &z;
        pd.fragment = &fs;
        auto& p = pipelines[i];
        p.pipe = wgpuDeviceCreateRenderPipeline(ctx.device, &pd);
        if (p.pipe && i != Black) p.group = wgpuRenderPipelineGetBindGroupLayout(p.pipe, 0);
        ok = p.pipe && (i == Black || p.group);
    }
    wgpuShaderModuleRelease(module);
    if (!ok) releasePipelines();
    layoutKey = layout.key;
    return ok;
}
void draw(ModContext*, const GfxDrawContext* ctx, const void* bytes, size_t n, void*) {
    if (n != sizeof(Draw) || !prepare(*ctx)) { gpuError = true; return; }
    Draw d{};
    std::memcpy(&d, bytes, sizeof d);
    auto& p = pipelines[d.op];
    WGPUBindGroup group{};
    if (d.op != Black) {
        if (d.op == Extend && !pyramid.ready) { gpuError=true; return; }
        if ((d.op == Correct || d.op == Changes) && gpuError.load()) return;
        WGPUBindGroupEntry entries[5]{};
        unsigned count=0;
        auto texture=[&](unsigned binding,WGPUTextureView view) {
            WGPUBindGroupEntry e=WGPU_BIND_GROUP_ENTRY_INIT;
            e.binding=binding; e.textureView=view;
            entries[count++]=e;
        };
        if (d.op != Validity && d.op != Tint) texture(0,d.source);

        if (d.op != Restore) texture(2,d.coverage);
        if (d.op == Extend || d.op == Correct || d.op == Changes) {
            texture(3,pyramid.all);
            WGPUBindGroupEntry e=WGPU_BIND_GROUP_ENTRY_INIT;
            e.binding=4; e.sampler=pyramid.sampler;
            entries[count++]=e;
        }
        if (d.op == Changes) texture(6,d.original);
        WGPUBindGroupDescriptor bd = WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bd.layout = p.group;
        bd.entryCount = count;
        bd.entries = entries;
        group = wgpuDeviceCreateBindGroup(ctx->device, &bd);
        if (!group) { gpuError = true; return; }
    }
    auto pass = ctx->pass;
    const auto& size = ctx->layout.color_attachments[0];
    wgpuRenderPassEncoderSetViewport(pass, 0, 0, float(size.width), float(size.height), 0, 1);
    wgpuRenderPassEncoderSetScissorRect(pass, 0, 0, size.width, size.height);
    wgpuRenderPassEncoderSetPipeline(pass, p.pipe);
    if (group) wgpuRenderPassEncoderSetBindGroup(pass, 0, group, 0, nullptr);
    wgpuRenderPassEncoderDraw(pass, 3, 1, 0, 0);
    if (group) wgpuBindGroupRelease(group);
}
bool queue(Draw d) {
    return svc_gfx->push_draw(mod_ctx, drawType, &d, sizeof d) == MOD_OK;
}
WGPUTextureView snapshot(unsigned* width=nullptr,unsigned* height=nullptr) {
    GfxResolveDesc desc = GFX_RESOLVE_DESC_INIT;
    desc.color = true;
    desc.depth = false;
    GfxResolvedTargets targets = GFX_RESOLVED_TARGETS_INIT;
    if (svc_gfx->resolve_pass(mod_ctx,&desc,&targets)!=MOD_OK) return nullptr;
    if (width) *width=targets.width;
    if (height) *height=targets.height;
    return targets.color;
}
