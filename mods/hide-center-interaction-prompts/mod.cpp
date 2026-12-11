#include <mods/service.hpp>
#include <mods/svc/hook.hpp>
#include <mods/svc/config.h>
#include <mods/svc/ui.h>
#include "d/d_com_inf_game.h"
#include "d/d_meter2.h"
#include "d/d_meter2_draw.h"
#include "center_filter.hpp"

DEFINE_MOD();
IMPORT_SERVICE(HookService, svc_hook);
IMPORT_SERVICE(ConfigService, svc_config);
IMPORT_SERVICE(UiService, svc_ui);
DEFINE_HOOK(&dMeter2_c::move2DContents, CenterUpdate);

namespace {
ConfigVarHandle hideA{}, hideCarryR{};

bool setting(ConfigVarHandle key) {
    bool value = true;
    return svc_config->get_bool(mod_ctx, key, &value) == MOD_OK ? value : true;
}

void selectPrompts(ModContext*, void* args, void*, void*) {
    auto* meter = mods::arg<dMeter2_c*>(args, 0);
    center_prompts::update(meter, setting(hideA), setting(hideCarryR), CenterUpdate::g_orig);
}

ModResult registerToggle(const char* name, ConfigVarHandle& handle) {
    ConfigVarDesc desc = CONFIG_VAR_DESC_INIT;
    desc.name = name;
    desc.type = CONFIG_VAR_BOOL;
    desc.default_bool = true;
    return svc_config->register_var(mod_ctx, &desc, &handle);
}

ModResult panel(ModContext*, UiElementHandle pane, void*, ModError*) {
    UiControlDesc c = UI_CONTROL_DESC_INIT;
    c.kind = UI_CONTROL_TOGGLE;
    c.binding = UI_BINDING_CONFIG_VAR;
    c.label = "Hide center A prompts";
    c.help_rml = "Covers every standard center A action, even when the corner HUD is hidden. Turn off to see special A hints.";
    c.config_var = hideA;
    auto result = svc_ui->pane_add_control(mod_ctx, pane, &c, nullptr);
    if (result != MOD_OK) return result;

    c.label = "Also hide R Grab and Pick Up";
    c.help_rml = "Keeps the previous mod's handling of these two shoulder-button interactions. Leave off for A only.";
    c.config_var = hideCarryR;
    return svc_ui->pane_add_control(mod_ctx, pane, &c, nullptr);
}
}

extern "C" MOD_EXPORT ModResult mod_initialize(ModError* error) {
    if (registerToggle("hideCenterA", hideA) != MOD_OK ||
        registerToggle("hideCarryR", hideCarryR) != MOD_OK)
        return mods::set_error(error, MOD_ERROR, "Could not register center prompt settings.");
    UiModsPanelDesc desc = UI_MODS_PANEL_DESC_INIT;
    desc.build = panel;
    if (svc_ui->register_mods_panel(mod_ctx, &desc) != MOD_OK)
        return mods::set_error(error, MOD_ERROR, "Could not register center prompt controls.");
    return mods::hook::replace<CenterUpdate>(selectPrompts);
}

extern "C" MOD_EXPORT ModResult mod_update(ModError*) { return MOD_OK; }
extern "C" MOD_EXPORT ModResult mod_shutdown(ModError*) { return MOD_OK; }
