// Only consider an indirect stage reading the game's live scene copy inside
// the late projection lists. No replacement texture names or stage IDs needed.
struct Water {
    unsigned stage, map, count;
    u16 width, height, logicalWidth, logicalHeight;
};
bool identify(J3DMatPacket* packet, Water& out) {
    if (!packet || !packet->mpTexture || !packet->getDisplayListObj()) return false;
    auto* shape = packet->getShapePacket();
    auto* m = packet->getMaterial();
    if (!shape || !shape->getShape() || !shape->getModel() || !m ||
        !m->getIndBlock() || !m->getIndBlock()->getIndTexStageNum() || !m->getTevBlock()) return false;
    auto* fb = mDoGph_gInf_c::getFrameBufferTex();
    if (!fb) return false;
    const unsigned count = m->getTevStageNum();
    if (count > 16) return false;
    for (unsigned i=0; i<count; ++i) {
        auto* order = m->getTevBlock()->getTevOrder(i);
        auto* ind = m->getTevBlock()->getIndTevStage(i);
        if (!order || !ind || !(ind->mInfo & (0x1e00u | 0x100000u))) continue;
        const unsigned map = order->getTexMap();
        if (map >= 8) continue;
        const u16 index = m->getTexNo(map);
        if (index >= packet->mpTexture->getNum() || packet->mpTexture->getImgDataPtr(index) != fb) continue;
        auto* frame = mDoGph_gInf_c::getFrameBufferTexObj();
        // The copy extent follows the viewport, but Aurora divides the ripple
        // offset by the material's nominal texture dimensions, even in widescreen.
        const auto* image = packet->mpTexture->getResTIMG(index);
        out = {i, map, count, GXGetTexObjWidth(frame), GXGetTexObjHeight(frame),
               u16(image->width), u16(image->height)};
        return out.width > 1 && out.height > 1 && out.logicalWidth && out.logicalHeight &&
               out.logicalWidth <= 1024 && out.logicalHeight <= 1024;
    }
    return false;
}

// Aurora uses the destination address as the GPU copy identity. Reserve backing
// storage as well, so this is a valid RGBA8 image even on a cache miss.

alignas(32) unsigned char fillKey[1024 * 1024 * 4]{};
GXTexObj fillTex{};
bool haveFill{};
enum Pass { Visible, Filled };

void overrideMaterial(const Water& w, Pass pass) {
    // Auxiliary draws must never occlude the real surface. GX_LEQUAL is in
    // GameCube convention. Aurora handles reversed depth internally.
    GXSetZMode(GX_TRUE, GX_LEQUAL, GX_FALSE);
    if (pass == Filled) return;
    GXSetBlendMode(GX_BM_NONE, GX_BL_ONE, GX_BL_ZERO, GX_LO_COPY);
    GXSetColorUpdate(GX_TRUE);
    GXSetAlphaCompare(GX_ALWAYS, 0, GX_AOP_AND, GX_ALWAYS, 0);
    GXSetFog(GX_FOG_NONE, 0.f, 1.f, 1.f, 2.f, GXColor{});
    // Only the final color output needs to be white for the visibility pass.
    const auto last=GXTevStageID(w.count-1);
    GXSetTevColorIn(last,GX_CC_ZERO,GX_CC_ZERO,GX_CC_ZERO,GX_CC_ONE);
    GXSetTevColorOp(last,GX_TEV_ADD,GX_TB_ZERO,GX_CS_SCALE_1,GX_TRUE,GX_TEVPREV);
}
// Mirror the 2.0.3 J3DMatPacket draw order. Override only after both material
// and per-shape command lists have loaded. Leave the real draw to the host.
void replay(J3DMatPacket* p, const Water& w, Pass pass) {
    j3dSys.setTexture(p->mpTexture);
    p->getMaterial()->load();
    // Load before the display list so its texture-coordinate scales win.

    if (pass == Filled) GXLoadTexObj(&fillTex, GXTexMapID(w.map));
    p->callDL();
    auto* s = p->getShapePacket();
    s->getModel()->getVertexBuffer()->setArray();
    s->getShape()->loadPreDrawSetting();
    for (; s; s = static_cast<J3DShapePacket*>(s->getNextPacket())) {
        if (auto* dl = s->getDisplayListObj()) dl->callDL();
        overrideMaterial(w, pass);
        s->drawFast();
    }
    J3DShape::resetVcdVatCache();
}
void copyForMaterial(const Water& w, void* key, GXTexObj& tex, bool& allocated) {
    if (allocated) GXDestroyTexObj(&tex);
    GXSetTexCopySrc(0,0,u16(w.width*2),u16(w.height*2));
    GXSetTexCopyDst(w.width,w.height,GX_TF_RGBA8,GX_TRUE);
    GXCopyTex(key,GX_FALSE);
    GXInitTexObj(&tex,key,w.logicalWidth,w.logicalHeight,GX_TF_RGBA8,GX_CLAMP,GX_CLAMP,GX_FALSE);
    GXInitTexObjLOD(&tex,GX_LINEAR,GX_LINEAR,0,0,0,GX_FALSE,GX_FALSE,GX_ANISO_1);
    allocated=true;
}
struct Pending { J3DMatPacket* packet{}; Draw overlay{}; };
Pending pending{};
// Aurora retains snapshot pools per frame slot. Bound the number of full-size
// surfaces we ask it to allocate. Always allow one packet for high resolutions.
GfxStageHookHandle frameHook{};
unsigned remaining = 1;
bool warnedBudget{};
void beginScene(ModContext*, const GfxStageContext*, void*) {
    GfxRenderTargetLayout layout = GFX_RENDER_TARGET_LAYOUT_INIT;
    remaining = 1;
    if (svc_gfx->get_scene_target_layout(mod_ctx,&layout) != MOD_OK || !layout.color_attachment_count) return;
    const auto& c = layout.color_attachments[0];
    const uint64_t bpp = c.format == WGPUTextureFormat_RGBA16Float ? 8 : 4;
    const uint64_t bytes = uint64_t(c.width) * c.height * bpp * 5;
    if (!bytes) return;
    const auto count = (320ull << 20) / bytes;
    remaining = count < 1 ? 1 : count > 12 ? 12 : unsigned(count);
}
bool option(ConfigVarHandle key) {
    bool value = false;
    return svc_config->get_bool(mod_ctx, key, &value) == MOD_OK && value;
}
HookAction enter(ModContext*, void*, void*, void*) { ++nesting; return HOOK_CONTINUE; }
void leave(ModContext*, void*, void*, void*) { if (nesting) --nesting; }

HookAction before(ModContext*, void* args, void*, void*) {
    if (!nesting || pending.packet || gpuError.load()) return HOOK_CONTINUE;
    auto* p = mods::arg<J3DMatPacket*>(args, 0);
    Water w{};
    if (!identify(p,w) || w.width > 1024 || w.height > 1024 || !option(enabled)) return HOOK_CONTINUE;
    if (!remaining) {
        if (!warnedBudget) {
            svc_log->warn(mod_ctx,"Water Refraction Bleed Fix reached its snapshot budget. Later surfaces retain original refraction.");
            warnedBudget = true;
        }
        return HOOK_CONTINUE;
    }
    --remaining;
    unsigned width{},height{};
    const auto scene=snapshot(&width,&height);
    if (!scene || !width || !height || !queue({Black})) return HOOK_CONTINUE;
    auto restore=[&]() {
        if (!queue({Restore,scene})) gpuError=true;
        return HOOK_CONTINUE;
    };

    // A depth-tested white silhouette identifies water visible to this camera.
    // Exclude the mixed edge texels before building the background pyramid.
    replay(p,w,Visible);
    const auto coverage=snapshot();
    if (!coverage || !queue({Validity,nullptr,coverage})) return restore();
    const auto valid=snapshot();
    if (!valid) return restore();
    // Build a private image with background colors extended into occluders.
    // Replay the real material with its original indirect stages still active.
    Inputs input{scene,valid,width,height};
    if (svc_gfx->push_compute(mod_ctx,computeType,&input,sizeof input)!=MOD_OK ||
        !queue({Extend,scene,valid})) return restore();
    copyForMaterial(w,fillKey,fillTex,haveFill);
    if (!queue({Restore,scene})) { gpuError=true; return HOOK_CONTINUE; }
    replay(p,w,Filled);
    const auto repaired=snapshot();
    restore();
    if (repaired && !gpuError.load())
        pending={p,{option(changes) ? Changes : Correct,repaired,coverage}};
    return HOOK_CONTINUE;
}
void after(ModContext*, void* args, void*, void*) {
    if (!pending.packet || pending.packet != mods::arg<J3DMatPacket*>(args,0)) return;
    Draw result=pending.overlay;
    pending={};
    if (result.op==Changes) {
        result.original=snapshot();
        if (!result.original) result.op=Correct;
    }
    if (!queue(result)) gpuError=true;
    else if (!logged) {
        svc_log->info(mod_ctx,"Water Refraction Bleed Fix matched a refractive material and queued background reconstruction.");
        logged=true;
    }
    if (option(debug) && !queue({Tint,nullptr,result.coverage})) gpuError=true;
}
