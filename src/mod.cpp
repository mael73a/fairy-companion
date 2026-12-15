#include "mods/service.hpp"
#include "mods/svc/actor.h"
#include "mods/svc/config.h"
#include "mods/svc/log.h"
#include "mods/svc/ui.h"

#include "d/actor/d_a_player.h"
#include "m_Do/m_Do_audio.h"
#include "Z2AudioLib/Z2SeMgr.h"
#include "ma_fairy_companion.hpp"

DEFINE_MOD();

IMPORT_SERVICE(LogService, svc_log);
IMPORT_SERVICE(ActorService, svc_actor);
IMPORT_SERVICE(ConfigService, svc_config);
IMPORT_SERVICE(UiService, svc_ui);

static bool s_registered = false;
static bool s_hasCompanion = false;
static ActorId s_companionId = 0;

static ConfigVarHandle s_lightVar = 0;
static ConfigVarHandle s_soundVar = 0;
static bool s_soundEnabled = true;

void naviSfx_play(int sfxId) {
    if (!s_soundEnabled) return;

    if (sfxId == 2) {
        // Sonido nativo de brillo/hada al apuntar con Z/L (funciona en GZ2P01)
        mDoAud_seStartMenu(Z2SE_FAIRY_S_FLY_RTT);
    } else if (sfxId == 0 || sfxId == 1) {
        mDoAud_seStartMenu(Z2SE_SY_CURSOR_OK);
    }
}

static void onLightVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    maFairyCompanion_c::setLightEnabled(value->bool_value);
}

static void onSoundVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    s_soundEnabled = value->bool_value;
    if (s_soundEnabled) naviSfx_play(2);
}

static ModResult buildNaviPanel(ModContext* ctx, UiElementHandle pane, void*, ModError*) {
    UiControlDesc light = UI_CONTROL_DESC_INIT;
    light.kind = UI_CONTROL_TOGGLE;
    light.label = "Navi Light";
    light.binding = UI_BINDING_CONFIG_VAR;
    light.config_var = s_lightVar;
    ModResult result = svc_ui->pane_add_control(ctx, pane, &light, nullptr);
    if (result != MOD_OK) return result;

    UiControlDesc sound = UI_CONTROL_DESC_INIT;
    sound.kind = UI_CONTROL_TOGGLE;
    sound.label = "Navi Sounds";
    sound.binding = UI_BINDING_CONFIG_VAR;
    sound.config_var = s_soundVar;
    return svc_ui->pane_add_control(ctx, pane, &sound, nullptr);
}

extern "C" {

MOD_EXPORT ModResult mod_initialize(ModError*) {
    if (svc_actor->register_actor(mod_ctx, &maFairyCompanion_c::sProfile, &maFairyCompanion_c::sProcName, &maFairyCompanion_c::sActorHandle) != MOD_OK) {
        return MOD_ERROR;
    }
    s_registered = true;

    ConfigVarDesc light = CONFIG_VAR_DESC_INIT;
    light.name = "navi-light"; light.type = CONFIG_VAR_BOOL; light.default_bool = true;
    if (svc_config->register_var(mod_ctx, &light, &s_lightVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_lightVar, onLightVarChanged, nullptr, nullptr);

    ConfigVarDesc sound = CONFIG_VAR_DESC_INIT;
    sound.name = "navi-sound"; sound.type = CONFIG_VAR_BOOL; sound.default_bool = true;
    if (svc_config->register_var(mod_ctx, &sound, &s_soundVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_soundVar, onSoundVarChanged, nullptr, nullptr);

    bool savedLight = true; svc_config->get_bool(mod_ctx, s_lightVar, &savedLight);
    maFairyCompanion_c::setLightEnabled(savedLight);
    svc_config->get_bool(mod_ctx, s_soundVar, &s_soundEnabled);

    UiModsPanelDesc panel = UI_MODS_PANEL_DESC_INIT;
    panel.build = buildNaviPanel;
    if (svc_ui->register_mods_panel(mod_ctx, &panel) != MOD_OK) return MOD_ERROR;

    svc_log->info(mod_ctx, "Navi Companion initialized");
    return MOD_OK;
}

MOD_EXPORT ModResult mod_update(ModError*) {
    daPy_py_c* player = daPy_getPlayerActorClass();
    if (player == nullptr || !s_registered) return MOD_OK;

    int8_t roomNum = 0;
    const bool alive = s_hasCompanion && svc_actor->get_actor_room_num(mod_ctx, s_companionId, &roomNum) == MOD_OK;
    if (!alive) {
        s_hasCompanion = false;
        ActorSpawnParams params{};
        params.room_num = fopAcM_GetRoomNo(player);
        params.position = { player->current.pos.x, player->current.pos.y + 100.0f, player->current.pos.z };
        params.scale = { 1.0f, 1.0f, 1.0f };
        if (svc_actor->create_actor(mod_ctx, maFairyCompanion_c::sProcName, &params, &s_companionId) == MOD_OK) {
            s_hasCompanion = true;
        }
    }
    return MOD_OK;
}

MOD_EXPORT ModResult mod_shutdown(ModError*) {
    if (s_hasCompanion) { svc_actor->delete_actor(mod_ctx, s_companionId); s_hasCompanion = false; }
    if (s_registered) { svc_actor->unregister_actor(mod_ctx, maFairyCompanion_c::sActorHandle); s_registered = false; }
    return MOD_OK;
}

}
