// Worker-owned scratch. The same pyramid is overwritten in command order for
// each packet. No readback, CPU copies or per-frame allocation of texture data.
GfxComputeTypeHandle computeType{};
struct Inputs { WGPUTextureView scene, valid; unsigned width, height; };
constexpr unsigned levelCount = 8;
struct Pyramid {
    WGPUComputePipeline compute[2]{};
    WGPUBindGroupLayout layout[2]{};
    WGPUSampler sampler{};
    WGPUTexture texture{};
    WGPUTextureView all{}, mip[levelCount]{};
    unsigned width{}, height{};
    bool ready{};
} pyramid;

void freeImages() {
    auto& g = pyramid;
    for (auto& v : g.mip) { if (v) wgpuTextureViewRelease(v); v=nullptr; }
    if (g.all) wgpuTextureViewRelease(g.all);
    if (g.texture) wgpuTextureRelease(g.texture);
    g.all=nullptr; g.texture=nullptr; g.width=g.height=0; g.ready=false;
}
void freePyramid() {
    freeImages();
    for (auto l : pyramid.layout) if (l) wgpuBindGroupLayoutRelease(l);
    for (auto p : pyramid.compute) if (p) wgpuComputePipelineRelease(p);
    if (pyramid.sampler) wgpuSamplerRelease(pyramid.sampler);
    pyramid={};
}
bool initPyramid(WGPUDevice device) {
    auto& g=pyramid;
    if (g.sampler) return true;
    WGPUShaderSourceWGSL code = WGPU_SHADER_SOURCE_WGSL_INIT;
    code.code={shader,WGPU_STRLEN};
    WGPUShaderModuleDescriptor md=WGPU_SHADER_MODULE_DESCRIPTOR_INIT;
    md.nextInChain=&code.chain;
    auto module=wgpuDeviceCreateShaderModule(device,&md);
    if (!module) return false;
    bool ok=true;
    for (unsigned i=0;i<2 && ok;++i) {
        WGPUComputePipelineDescriptor pd=WGPU_COMPUTE_PIPELINE_DESCRIPTOR_INIT;
        pd.compute.module=module;
        pd.compute.entryPoint={i ? "reduce" : "seedLevel",WGPU_STRLEN};
        g.compute[i]=wgpuDeviceCreateComputePipeline(device,&pd);
        if (g.compute[i]) g.layout[i]=wgpuComputePipelineGetBindGroupLayout(g.compute[i],0);
        ok=g.layout[i]!=nullptr;
    }
    wgpuShaderModuleRelease(module);
    WGPUSamplerDescriptor sd=WGPU_SAMPLER_DESCRIPTOR_INIT;
    sd.minFilter=sd.magFilter=WGPUFilterMode_Linear;
    sd.mipmapFilter=WGPUMipmapFilterMode_Nearest;
    if (ok) g.sampler=wgpuDeviceCreateSampler(device,&sd);
    if (!g.sampler) { freePyramid(); return false; }
    return true;
}
bool images(WGPUDevice device, unsigned w, unsigned h) {
    auto& g=pyramid;
    // Pad to a multiple of 128 so every 2x2 block maps exactly at all
    // eight levels, including odd-sized windows. The seed clamps at borders.
    w=(((w+1)/2)+127u)&~127u;
    h=(((h+1)/2)+127u)&~127u;
    if (w==g.width && h==g.height && g.all) return true;
    freeImages();
    WGPUTextureDescriptor td=WGPU_TEXTURE_DESCRIPTOR_INIT;
    td.label={"Water background pyramid",WGPU_STRLEN};
    td.size={w,h,1};
    td.format=WGPUTextureFormat_RGBA16Float;
    td.usage=WGPUTextureUsage_TextureBinding | WGPUTextureUsage_StorageBinding;
    td.mipLevelCount=levelCount;
    g.texture=wgpuDeviceCreateTexture(device,&td);
    if (!g.texture) return false;
    for (unsigned i=0;i<levelCount;++i) {
        WGPUTextureViewDescriptor vd=WGPU_TEXTURE_VIEW_DESCRIPTOR_INIT;
        vd.baseMipLevel=i; vd.mipLevelCount=1;
        g.mip[i]=wgpuTextureCreateView(g.texture,&vd);
        if (!g.mip[i]) return false;
    }
    g.all=wgpuTextureCreateView(g.texture,nullptr);
    g.width=w; g.height=h;
    return g.all!=nullptr;
}
void buildLevels(ModContext*,const GfxComputeContext* ctx,const void* bytes,size_t n,void*) {
    auto& g=pyramid;
    g.ready=false;
    if (n!=sizeof(Inputs)) { gpuError=true; return; }
    Inputs data{};
    std::memcpy(&data,bytes,n);
    if (!initPyramid(ctx->device) || !images(ctx->device,data.width,data.height)) {
        gpuError=true; return;
    }
    for (unsigned i=0;i<levelCount;++i) {
        const unsigned k=i ? 1 : 0;
        WGPUBindGroupEntry e[3]={WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT,WGPU_BIND_GROUP_ENTRY_INIT};
        e[0].binding=0; e[0].textureView=i ? g.mip[i-1] : data.scene;
        e[1].binding=2; e[1].textureView=i ? g.mip[i-1] : data.valid;
        e[2].binding=5; e[2].textureView=g.mip[i];
        WGPUBindGroupDescriptor bd=WGPU_BIND_GROUP_DESCRIPTOR_INIT;
        bd.layout=g.layout[k]; if (i) e[1]=e[2];
        bd.entryCount=i ? 2 : 3; bd.entries=e;
        auto group=wgpuDeviceCreateBindGroup(ctx->device,&bd);
        if (!group) { gpuError=true; return; }
        auto pass=wgpuCommandEncoderBeginComputePass(ctx->encoder,nullptr);
        wgpuComputePassEncoderSetPipeline(pass,g.compute[k]);
        wgpuComputePassEncoderSetBindGroup(pass,0,group,0,nullptr);
        wgpuComputePassEncoderDispatchWorkgroups(pass,((g.width>>i)+7)/8,((g.height>>i)+7)/8,1);
        wgpuComputePassEncoderEnd(pass);
        wgpuComputePassEncoderRelease(pass);
        wgpuBindGroupRelease(group);
    }
    g.ready=true;
}
