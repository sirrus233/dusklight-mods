#include <mods/service.hpp>
#include <mods/svc/hook.hpp>
#include <mods/svc/gfx.h>
#include <mods/svc/config.h>
#include <mods/svc/ui.h>
#include <mods/svc/log.h>
#include <cstring>
#include <atomic>
#include <cstdio>
#include "d/d_com_inf_game.h"
#include "m_Do/m_Do_graphic.h"
#include "JSystem/J3DGraphAnimator/J3DModel.h"
#include "JSystem/J3DGraphBase/J3DTexture.h"
#include "JSystem/J3DGraphBase/J3DSys.h"
#include "JSystem/J3DGraphBase/J3DPacket.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"
#include "JSystem/J3DGraphBase/J3DShape.h"

DEFINE_MOD();
IMPORT_SERVICE(HookService, svc_hook);
IMPORT_SERVICE(GfxService, svc_gfx);
IMPORT_SERVICE(ConfigService, svc_config);
IMPORT_SERVICE(UiService, svc_ui);
IMPORT_SERVICE(LogService, svc_log);
DEFINE_HOOK(&dComIfGd_drawOpaListInvisible, Opaque);
DEFINE_HOOK(&dComIfGd_drawXluListInvisible, Translucent);
// The SDK resolves the virtual overrider by name or its primary vtable slot.
DEFINE_HOOK(&J3DMatPacket::draw, MaterialDraw);

namespace {
ConfigVarHandle enabled{}, debug{}, changes{};
GfxDrawTypeHandle drawType{};
unsigned nesting{};
bool logged{}, warned{};
std::atomic<bool> gpuError{false};
#include "composite.inl"
#include "water.inl"
}
#include "entry.inl"
