#include "mods/service.hpp"
#include "mods/svc/config.h"
#include "mods/svc/log.h"
#include "mods/svc/ui.h"

#include "d/actor/d_a_alink.h"
#include "d/actor/d_a_player.h"
#include "d/d_attention.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo.h"
#include "f_op/f_op_actor_mng.h"
#include "m_Do/m_Do_audio.h"
#include "Z2AudioLib/Z2SeMgr.h"

#include <cmath>

DEFINE_MOD();

IMPORT_SERVICE(LogService, svc_log);
IMPORT_SERVICE(ConfigService, svc_config);
IMPORT_SERVICE(UiService, svc_ui);

static ConfigVarHandle s_lightVar = 0;
static ConfigVarHandle s_soundVar = 0;
static bool s_lightEnabled = true;
static bool s_soundEnabled = true;

static f32 s_orbitAngle = 0.0f;
static f32 s_swayPhase = 0.0f;
static f32 s_bobPhase = 1.5f;
static int s_tick = 0;

static void playNaviSound(int mode) {
    if (!s_soundEnabled) return;
    if (mode == 1) {
        // Al fijar objetivo con Z/L
        mDoAud_seStartMenu(Z2SE_FAIRY_S_FLY_RTT);
    } else {
        // Al cambiar ajustes o moverse
        mDoAud_seStartMenu(Z2SE_SY_CURSOR_OK);
    }
}

static void onLightChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* val, const ConfigVarValue*, void*) {
    s_lightEnabled = val->bool_value;
}

static void onSoundChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* val, const ConfigVarValue*, void*) {
    s_soundEnabled = val->bool_value;
    if (s_soundEnabled) {
        playNaviSound(1);
    }
}

static ModResult buildPanel(ModContext* ctx, UiElementHandle pane, void*, ModError*) {
    UiControlDesc light = UI_CONTROL_DESC_INIT;
    light.kind = UI_CONTROL_TOGGLE;
    light.label = "Navi Light";
    light.binding = UI_BINDING_CONFIG_VAR;
    light.config_var = s_lightVar;
    ModResult r = svc_ui->pane_add_control(ctx, pane, &light, nullptr);
    if (r != MOD_OK) return r;

    UiControlDesc sound = UI_CONTROL_DESC_INIT;
    sound.kind = UI_CONTROL_TOGGLE;
    sound.label = "Navi Sound";
    sound.binding = UI_BINDING_CONFIG_VAR;
    sound.config_var = s_soundVar;
    return svc_ui->pane_add_control(ctx, pane, &sound, nullptr);
}

extern "C" {

MOD_EXPORT ModResult mod_initialize(ModError*) {
    ConfigVarDesc light = CONFIG_VAR_DESC_INIT;
    light.name = "navi-light";
    light.type = CONFIG_VAR_BOOL;
    light.default_bool = true;
    if (svc_config->register_var(mod_ctx, &light, &s_lightVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_lightVar, onLightChanged, nullptr, nullptr);

    ConfigVarDesc sound = CONFIG_VAR_DESC_INIT;
    sound.name = "navi-sound";
    sound.type = CONFIG_VAR_BOOL;
    sound.default_bool = true;
    if (svc_config->register_var(mod_ctx, &sound, &s_soundVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_soundVar, onSoundChanged, nullptr, nullptr);

    svc_config->get_bool(mod_ctx, s_lightVar, &s_lightEnabled);
    svc_config->get_bool(mod_ctx, s_soundVar, &s_soundEnabled);

    UiModsPanelDesc panel = UI_MODS_PANEL_DESC_INIT;
    panel.build = buildPanel;
    if (svc_ui->register_mods_panel(mod_ctx, &panel) != MOD_OK) return MOD_ERROR;

    svc_log->info(mod_ctx, "Navi Companion (nuevo) listo");
    return MOD_OK;
}

MOD_EXPORT ModResult mod_update(ModError*) {
    daPy_py_c* player = daPy_getPlayerActorClass();
    if (player == nullptr) return MOD_OK;

    s_tick++;
    dAttention_c* att = dComIfGp_getAttention();
    const bool locked = (att != nullptr && att->LockonTruth());
    fopAc_ac_c* target = locked ? att->LockonTarget(0) : nullptr;

    static bool prevLocked = false;
    if (locked && !prevLocked) {
        playNaviSound(1);
    }
    prevLocked = locked;

    constexpr float pi = 3.14159265f;
    cXyz pos;

    if (locked && target != nullptr) {
        s_orbitAngle += 0.08f;
        pos.set(
            target->current.pos.x + 55.0f * std::sin(s_orbitAngle),
            target->current.pos.y + 95.0f,
            target->current.pos.z + 55.0f * std::cos(s_orbitAngle)
        );
    } else {
        float rad = (player->current.angle.y * (pi / 32768.0f)) + pi;
        s_swayPhase += 0.03f;
        s_bobPhase += 0.04f;
        float sway = 65.0f * std::sin(s_swayPhase);
        float bob = 25.0f * std::sin(s_bobPhase);

        pos.set(
            player->current.pos.x + 30.0f * std::sin(rad) + sway * std::cos(rad),
            player->current.pos.y + 150.0f + bob,
            player->current.pos.z + 30.0f * std::cos(rad) - sway * std::sin(rad)
        );
    }

    // Luz azul de Navi en zonas oscuras (noche o interiores)
    if (s_lightEnabled && (dKy_Indoor_check() || dKy_daynight_check())) {
        GXColor col = { 0, 140, 255, 255 };
        float intensity = dKy_Indoor_check() ? 1.2f : 0.7f;
        dKy_WolfEyeLight_set(&pos, 0.0f, 0.0f, 60.0f, &col, intensity, 0, 3);
    }

    // Estela / brillo visible cada pocos frames usando partículas del juego
    if (s_tick % 4 == 0) {
        csXyz rot = { 0, 0, 0 };
        GXColor prm = { 90, 190, 255, 255 };
        GXColor env = { 20, 80, 220, 255 };
        dComIfGp_particle_set(0x72F, &pos, &player->tevStr, &rot, nullptr, 255, nullptr, -1, &prm, &env, nullptr);
    }

    return MOD_OK;
}

MOD_EXPORT ModResult mod_shutdown(ModError*) {
    return MOD_OK;
}

}
