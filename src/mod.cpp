#include "mods/service.hpp"
#include "mods/svc/config.h"
#include "mods/svc/log.h"
#include "mods/svc/ui.h"
#include "mods/svc/audio_res.h"

#include "d/actor/d_a_alink.h"
#include "d/actor/d_a_player.h"
#include "d/d_attention.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo.h"
#include "m_Do/m_Do_audio.h"
#include "Z2AudioLib/Z2SeMgr.h"

#include <cmath>
#include <cstdio>

DEFINE_MOD();

IMPORT_SERVICE(LogService, svc_log);
IMPORT_SERVICE(ConfigService, svc_config);
IMPORT_SERVICE(UiService, svc_ui);
IMPORT_SERVICE(AudioResService, svc_audio_res);

static ConfigVarHandle s_lightVar = 0;
static ConfigVarHandle s_waveVar = 0;
static bool s_lightEnabled = true;
static uint16_t s_targetWave = 1;

static const char* k_waveTestNames[] = {
    "Wave 1 (System)",
    "Wave 2 (System)",
    "Wave 3 (System)",
    "Wave 10 (System)",
    "Wave 50 (System)"
};
static const uint16_t k_waveTestIds[] = { 1, 2, 3, 10, 50 };

// Estado de vuelo y partículas de Navi
static cXyz s_naviPos = { 0.0f, 0.0f, 0.0f };
static bool s_naviInit = false;
static f32 s_orbitAngle = 0.0f;
static f32 s_swayPhase = 0.0f;
static f32 s_bobPhase = 1.5f;
static u32 s_trailId = 0;
static u32 s_sparkleId = 0;
static u32 s_auraId = 0;
static u8 s_particleTimer = 0;

// Sistema de sonido de Navi
static constexpr uint16_t k_sfxDummyWave  = 9999;
static constexpr u32      k_sfxCarrierSe  = Z2SE_SY_CURSOR_OK;
static constexpr float    k_sfxVolume     = 1.2f;
static constexpr int      k_sfxPlayDelay  = 3;
static constexpr int      k_sfxHoldFrames = 75;

static const char* const k_sfxFiles[3] = {
    "res/sounds/OOT_Navi_In.wav",
    "res/sounds/OOT_Navi_Out.wav",
    "res/sounds/OOT_Navi_HeyListen.wav",
};

static AudioWaveHandle       s_sfxMain = 0, s_sfxDummy = 0;
static AudioSoundTableHandle s_sfxFx = 0;
static int s_sfxPlayIn = 0, s_sfxRestoreIn = 0;

static void naviSfx_log(const char* what, ModResult r) {
    char text[96];
    std::snprintf(text, sizeof(text), "NAVI SFX: %s result=%d", what, static_cast<int>(r));
    svc_log->info(mod_ctx, text);
}

static void naviSfx_release() {
    if (s_sfxMain) { svc_audio_res->remove_wave(mod_ctx, s_sfxMain); s_sfxMain = 0; }
    if (s_sfxFx)   { svc_audio_res->remove_sound_table(mod_ctx, s_sfxFx); s_sfxFx = 0; }
}

static void naviSfx_poke() {
    if (s_sfxDummy) { svc_audio_res->remove_wave(mod_ctx, s_sfxDummy); s_sfxDummy = 0; }
    svc_audio_res->replace_wave(mod_ctx, AUDIO_WAVE_BANK_SOUND_EFFECTS, k_sfxDummyWave,
        "res/sounds/silence.wav", svc_audio_res->default_wave_info, &s_sfxDummy);
}

static void naviSfx_restore() {
    naviSfx_release();
    naviSfx_poke();
    s_sfxPlayIn = s_sfxRestoreIn = 0;
}

static void naviSfx_play(int sfxId) {
    if (sfxId < 0 || sfxId > 2) return;

    mDoAud_seStop(k_sfxCarrierSe, 0);
    naviSfx_release();

    naviSfx_log("main", svc_audio_res->replace_wave(mod_ctx, AUDIO_WAVE_BANK_SOUND_EFFECTS,
        s_targetWave, k_sfxFiles[sfxId], svc_audio_res->default_wave_info, &s_sfxMain));

    AudioSoundTableEffectInfo fx = *svc_audio_res->default_effect_info;
    fx.volume = k_sfxVolume;
    fx.ignore_distance_volume = true;
    fx.ignore_distance_fx_mix = true;
    naviSfx_log("fx", svc_audio_res->replace_sound_table_effect(mod_ctx, SE_CATEGORY_SYSTEM_SE, 0x03,
        &fx, &s_sfxFx));

    s_sfxPlayIn = k_sfxPlayDelay;
    s_sfxRestoreIn = k_sfxHoldFrames;
}
static void naviSfx_tick() {
    if (s_sfxPlayIn > 0 && --s_sfxPlayIn == 0) {
        mDoAud_seStartMenu(k_sfxCarrierSe);
    }
    if (s_sfxRestoreIn > 0 && --s_sfxRestoreIn == 0) {
        naviSfx_restore();
    }
}

static void onLightVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    s_lightEnabled = value->bool_value;
}

static void onWaveVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    const int64_t idx = value->int_value;
    if (idx >= 0 && idx < 5) {
        s_targetWave = k_waveTestIds[idx];
        naviSfx_play(2);
    }
}

static ModResult buildNaviPanel(ModContext* ctx, UiElementHandle pane, void*, ModError*) {
    UiControlDesc light = UI_CONTROL_DESC_INIT;
    light.kind = UI_CONTROL_TOGGLE;
    light.label = "Navi Light";
    light.binding = UI_BINDING_CONFIG_VAR;
    light.config_var = s_lightVar;
    ModResult result = svc_ui->pane_add_control(ctx, pane, &light, nullptr);
    if (result != MOD_OK) return result;

    UiControlDesc wave = UI_CONTROL_DESC_INIT;
    wave.kind = UI_CONTROL_DROPDOWN;
    wave.label = "Navi Audio Wave";
    wave.binding = UI_BINDING_CONFIG_VAR;
    wave.config_var = s_waveVar;
    wave.options = k_waveTestNames;
    wave.option_count = sizeof(k_waveTestNames) / sizeof(k_waveTestNames[0]);
    return svc_ui->pane_add_control(ctx, pane, &wave, nullptr);
}

extern "C" {

MOD_EXPORT ModResult mod_initialize(ModError*) {
    ConfigVarDesc light = CONFIG_VAR_DESC_INIT;
    light.name = "navi-light"; light.type = CONFIG_VAR_BOOL; light.default_bool = true;
    if (svc_config->register_var(mod_ctx, &light, &s_lightVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_lightVar, onLightVarChanged, nullptr, nullptr);

    ConfigVarDesc wave = CONFIG_VAR_DESC_INIT;
    wave.name = "navi-wave"; wave.type = CONFIG_VAR_INT; wave.default_int = 0;
    if (svc_config->register_var(mod_ctx, &wave, &s_waveVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_waveVar, onWaveVarChanged, nullptr, nullptr);

    svc_config->get_bool(mod_ctx, s_lightVar, &s_lightEnabled);
    int64_t savedWave = 0; svc_config->get_int(mod_ctx, s_waveVar, &savedWave);
    if (savedWave >= 0 && savedWave < 5) s_targetWave = k_waveTestIds[savedWave];

    UiModsPanelDesc panel = UI_MODS_PANEL_DESC_INIT;
    panel.build = buildNaviPanel;
    if (svc_ui->register_mods_panel(mod_ctx, &panel) != MOD_OK) return MOD_ERROR;

    naviSfx_poke();
    svc_log->info(mod_ctx, "Navi Companion initialized");
    return MOD_OK;
}

MOD_EXPORT ModResult mod_update(ModError*) {
    naviSfx_tick();

    daPy_py_c* player = daPy_getPlayerActorClass();
    if (player == nullptr) {
        s_naviInit = false;
        return MOD_OK;
    }

    if (!s_naviInit) {
        s_naviPos = { player->current.pos.x, player->current.pos.y + 150.0f, player->current.pos.z };
        s_naviInit = true;
    }

    dAttention_c* attention = dComIfGp_getAttention();
    const bool hasLockTarget = (attention != nullptr && attention->LockonTruth());
    fopAc_ac_c* lockTarget = hasLockTarget ? attention->LockonTarget(0) : nullptr;

    // Sonido Hey! al apuntar con Z/L
    static bool s_prevLock = false;
    if (hasLockTarget && !s_prevLock) {
        naviSfx_play(2);
    }
    s_prevLock = hasLockTarget;

    // Posición de vuelo de Navi
    constexpr f32 k_pi = 3.14159265f;
    if (hasLockTarget && lockTarget != nullptr) {
        s_orbitAngle += 0.06f;
        if (s_orbitAngle > 2.0f * k_pi) s_orbitAngle -= 2.0f * k_pi;

        const cXyz& c = lockTarget->current.pos;
        s_naviPos.x += (c.x + 50.0f * std::sin(s_orbitAngle) - s_naviPos.x) * 0.15f;
        s_naviPos.y += (c.y + 100.0f - s_naviPos.y) * 0.15f;
        s_naviPos.z += (c.z + 50.0f * std::cos(s_orbitAngle) - s_naviPos.z) * 0.15f;
    } else {
        const f32 behindRad = (player->current.angle.y * (k_pi / 32768.0f)) + k_pi;
        const f32 sinB = std::sin(behindRad);
        const f32 cosB = std::cos(behindRad);

        s_swayPhase += 0.025f;
        if (s_swayPhase > 2.0f * k_pi) s_swayPhase -= 2.0f * k_pi;
        const f32 sway = 70.0f * std::sin(s_swayPhase);

        s_bobPhase += 0.035f;
        if (s_bobPhase > 2.0f * k_pi) s_bobPhase -= 2.0f * k_pi;
        const f32 bob = 27.0f * std::sin(s_bobPhase);

        daAlink_c* alink = daAlink_getAlinkActorClass();
        const f32 hOffset = (alink != nullptr && alink->checkReinRide()) ? 80.0f : 160.0f;

        const f32 goalX = player->current.pos.x + 25.0f * sinB + sway * cosB;
        const f32 goalZ = player->current.pos.z + 25.0f * cosB - sway * sinB;
        const f32 goalY = player->current.pos.y + hOffset + bob;

        s_naviPos.x += (goalX - s_naviPos.x) * 0.12f;
        s_naviPos.y += (goalY - s_naviPos.y) * 0.12f;
        s_naviPos.z += (goalZ - s_naviPos.z) * 0.12f;
    }

    // Luz azul de Navi (cuevas y noche)
    if (s_lightEnabled) {
        GXColor lightCol = { 0, 117, 235, 0xFF };
        if (dKy_Indoor_check()) {
            dKy_WolfEyeLight_set(&s_naviPos, 0.0f, 0.0f, 50.0f, &lightCol, 1.0f, 0, 3);
        } else if (dKy_daynight_check()) {
            dKy_WolfEyeLight_set(&s_naviPos, 0.0f, 0.0f, 50.0f, &lightCol, 0.5f, 0, 3);
        }
    }

    // Partículas azules y aura brillante de Navi
    csXyz rot = { 0, 0, 0 };
    const GXColor prmCol = { 80, 180, 255, 0xFF };
    const GXColor envCol = { 20, 60, 200, 0xFF };
    const GXColor auraCol = { 70, 170, 255, 0xFF };

    s_auraId = dComIfGp_particle_set(s_auraId, 0x730, &s_naviPos, &player->tevStr, &rot,
        nullptr, hasLockTarget ? 255 : 180, nullptr, -1, &auraCol, &auraCol, nullptr);

    if (++s_particleTimer >= 8) {
        s_particleTimer = 0;
        s_trailId = dComIfGp_particle_set(s_trailId, 0x72F, &s_naviPos, &player->tevStr, &rot,
            nullptr, 0xFF, nullptr, -1, &prmCol, &envCol, nullptr);
        s_sparkleId = dComIfGp_particle_set(s_sparkleId, 0x731, &s_naviPos, &player->tevStr, &rot,
            nullptr, 0xFF, nullptr, -1, &prmCol, &envCol, nullptr);
    }

    return MOD_OK;
}

MOD_EXPORT ModResult mod_shutdown(ModError*) {
    naviSfx_restore();
    s_naviInit = false;
    return MOD_OK;
}

}
