namespace {
ModResult panel(ModContext*, UiElementHandle pane, void*, ModError*) {
    UiControlDesc c = UI_CONTROL_DESC_INIT;
    c.kind = UI_CONTROL_TOGGLE;
    c.binding = UI_BINDING_CONFIG_VAR;
    c.label = "Correct water edges";
    c.config_var = enabled;
    c.help_rml = "Turn off to compare with the game's original refraction.";
    svc_ui->pane_add_control(mod_ctx,pane,&c,nullptr);
    c.label = "Tint detected water";
    c.config_var = debug;
    c.help_rml = "Adds a faint cyan tint after correction. The tint follows visible geometry.";
    svc_ui->pane_add_control(mod_ctx,pane,&c,nullptr);
    c.label = "Highlight changed pixels";
    c.config_var = changes;
    c.help_rml = "Green shows where correction actually changes the rendered RGB color. Turn off for normal play.";
    svc_ui->pane_add_control(mod_ctx,pane,&c,nullptr);
    return MOD_OK;
}
bool toggle(const char* name, bool initial, ConfigVarHandle& handle) {
    ConfigVarDesc d = CONFIG_VAR_DESC_INIT;
    d.name = name;
    d.type = CONFIG_VAR_BOOL;
    d.default_bool = initial;
    return svc_config->register_var(mod_ctx,&d,&handle) == MOD_OK;
}
}
extern "C" MOD_EXPORT ModResult mod_initialize(ModError* error) {
    if (!toggle("correctEdges",true,enabled) || !toggle("tintWater",false,debug) ||
        !toggle("highlightChanges",false,changes))
        return mods::set_error(error, MOD_ERROR, "Water Refraction Bleed Fix settings registration failed.");
    GfxDrawTypeDesc d = GFX_DRAW_TYPE_DESC_INIT;
    d.label = "Water Refraction Bleed Fix";
    d.draw = draw;
    if (svc_gfx->register_draw_type(mod_ctx,&d,&drawType) != MOD_OK)
        return mods::set_error(error, MOD_ERROR, "Water Refraction Bleed Fix graphics registration failed.");
    GfxComputeTypeDesc compute = GFX_COMPUTE_TYPE_DESC_INIT;
    compute.label = "Water background reconstruction";
    compute.callback = buildLevels;
    if (svc_gfx->register_compute_type(mod_ctx,&compute,&computeType) != MOD_OK)
        return mods::set_error(error, MOD_ERROR, "Water Refraction Bleed Fix compute registration failed.");
    GfxStageHookDesc stage = GFX_STAGE_HOOK_DESC_INIT;
    stage.callback = beginScene;
    if (svc_gfx->register_stage_hook(mod_ctx,GFX_STAGE_SCENE_BEGIN,&stage,&frameHook) != MOD_OK)
        return mods::set_error(error, MOD_ERROR, "Water Refraction Bleed Fix scene registration failed.");
    if (mods::hook::add_pre<Opaque>(enter) != MOD_OK || mods::hook::add_post<Opaque>(leave) != MOD_OK ||
        mods::hook::add_pre<Translucent>(enter) != MOD_OK || mods::hook::add_post<Translucent>(leave) != MOD_OK ||
        mods::hook::add_pre<MaterialDraw>(before) != MOD_OK || mods::hook::add_post<MaterialDraw>(after) != MOD_OK)
        return mods::set_error(error, MOD_ERROR, "Water Refraction Bleed Fix needs the Dusklight 2.0.3 draw hooks.");
    UiModsPanelDesc ui = UI_MODS_PANEL_DESC_INIT;
    ui.build = panel;
    if (svc_ui->register_mods_panel(mod_ctx,&ui) != MOD_OK)
        return mods::set_error(error, MOD_ERROR, "Water Refraction Bleed Fix controls registration failed.");
    svc_log->info(mod_ctx,"Water Refraction Bleed Fix ready. Waiting for a refractive material.");
    return MOD_OK;
}
extern "C" MOD_EXPORT ModResult mod_update(ModError*) {
    if (gpuError.load() && !warned) {
        svc_log->error(mod_ctx,"Water Refraction Bleed Fix graphics error. Correction suspended until restart.");
        warned = true;
    }
    return MOD_OK;
}
extern "C" MOD_EXPORT ModResult mod_shutdown(ModError*) {
    if (frameHook) svc_gfx->unregister_stage_hook(mod_ctx,frameHook);
    if (drawType) svc_gfx->unregister_draw_type(mod_ctx,drawType);
    if (computeType) svc_gfx->unregister_compute_type(mod_ctx,computeType);
    freePyramid();
    releasePipelines();
    if (haveFill) {
        GXDestroyTexObj(&fillTex);
        GXDestroyCopyTex(fillKey);
    }
    return MOD_OK;
}
