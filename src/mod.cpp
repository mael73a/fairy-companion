#include "mods/service.hpp"
#include "mods/svc/actor.h"
#include "mods/svc/config.h"
#include "mods/svc/hook.h"
#include "mods/svc/log.h"
#include "mods/svc/resource.h"
#include "mods/svc/ui.h"
#include "mods/svc/audio_res.h"

#include "d/actor/d_a_player.h"
#include "m_Do/m_Do_audio.h"
#include "Z2AudioLib/Z2SeMgr.h"
#include "ma_fairy_companion.hpp"

#include <cstdio>

DEFINE_MOD();

IMPORT_SERVICE(LogService, svc_log);
IMPORT_SERVICE(ActorService, svc_actor);
IMPORT_SERVICE(ConfigService, svc_config);
IMPORT_SERVICE(HookService, svc_hook);
IMPORT_SERVICE(ResourceService, svc_resource);
IMPORT_SERVICE(UiService, svc_ui);
IMPORT_SERVICE(AudioResService, svc_audio_res);

static bool s_registered = false;
static bool s_hasCompanion = false;
static bool s_hudInitialized = false;
static ActorId s_companionId = 0;

static ConfigVarHandle s_colorVar = 0;
static ConfigVarHandle s_lightVar = 0;
static ConfigVarHandle s_buttonVar = 0;
static ConfigVarHandle s_regionVar = 0;

static int s_palWaveOffset = 228;

static const char* k_fairyColorNames[] = {
    "Navi (Blue)",
    "Tatl (Orange)",
    "Tael (Purple)"
};

static const char* k_fairyButtonNames[] = {
    "Pad-Left",
    "Pad-Right"
};

static const char* k_regionWaveNames[] = {
    "PAL Rango 1 (-600)",
    "PAL Rango 2 (-500)",
    "PAL Rango 3 (-400)",
    "PAL Rango 4 (-300)",
    "PAL Rango 5 (-200)",
    "PAL Rango 6 (-100)"
};

static const int k_regionWaveOffsets[] = {
    -600,
    -500,
    -400,
    -300,
    -200,
    -100
};


static constexpr uint16_t k_sfxBaseMainWave = 4557;
static constexpr uint16_t k_sfxBaseMuteWave = 4693;
static constexpr uint16_t k_sfxDummyWave    = 9999;
static constexpr u32      k_sfxCarrierSe    = Z2SE_FAIRY_S_FLY_RTT;
static constexpr float    k_sfxVolume       = 1.2f;
static constexpr int      k_sfxPlayDelay    = 3;
static constexpr int      k_sfxStopFrames   = 45;
static constexpr int      k_sfxStopFade     = 5;
static constexpr int      k_sfxHoldFrames   = 90;

static const char* const k_sfxFiles[3] = {
    "res/sounds/OOT_Navi_In.wav",
    "res/sounds/OOT_Navi_Out.wav",
    "res/sounds/OOT_Navi_HeyListen.wav",
};

static AudioWaveHandle       s_sfxMain = 0, s_sfxMute = 0, s_sfxDummy = 0;
static AudioSoundTableHandle s_sfxFx = 0;
static int s_sfxPlayIn = 0, s_sfxRestoreIn = 0, s_sfxStopIn = 0;

static void sfxLog(const char* what, ModResult r) {
    char text[96];
    std::snprintf(text, sizeof(text), "FAIRY SFX: %s result=%d", what, static_cast<int>(r));
    svc_log->info(mod_ctx, text);
}

static void sfxRelease() {
    if (s_sfxMain) { svc_audio_res->remove_wave(mod_ctx, s_sfxMain); s_sfxMain = 0; }
    if (s_sfxMute) { svc_audio_res->remove_wave(mod_ctx, s_sfxMute); s_sfxMute = 0; }
    if (s_sfxFx)   { svc_audio_res->remove_sound_table(mod_ctx, s_sfxFx); s_sfxFx = 0; }
}

static void sfxPoke() {
    if (s_sfxDummy) { svc_audio_res->remove_wave(mod_ctx, s_sfxDummy); s_sfxDummy = 0; }
    svc_audio_res->replace_wave(mod_ctx, AUDIO_WAVE_BANK_SOUND_EFFECTS, k_sfxDummyWave,
        "res/sounds/silence.wav", svc_audio_res->default_wave_info,
        &s_sfxDummy);
}

static void sfxRestore() {
    sfxRelease();
    sfxPoke();
    s_sfxPlayIn = s_sfxRestoreIn = 0;
    s_sfxStopIn = 0;
}

void maFairySfx_play(int sfxId) {
    if (sfxId < 0 || sfxId > 2) return;

    const uint16_t mainWave = static_cast<uint16_t>(k_sfxBaseMainWave + s_palWaveOffset);
    const uint16_t muteWave = static_cast<uint16_t>(k_sfxBaseMuteWave + s_palWaveOffset);

    mDoAud_seStop(k_sfxCarrierSe, 0);
    sfxRelease();

    sfxLog("main", svc_audio_res->replace_wave(mod_ctx, AUDIO_WAVE_BANK_SOUND_EFFECTS,
        mainWave, k_sfxFiles[sfxId], svc_audio_res->default_wave_info, &s_sfxMain));
    sfxLog("mute", svc_audio_res->replace_wave(mod_ctx, AUDIO_WAVE_BANK_SOUND_EFFECTS,
        muteWave, "res/sounds/silence.wav", svc_audio_res->default_wave_info, &s_sfxMute));

    AudioSoundTableEffectInfo fx = *svc_audio_res->default_effect_info;
    fx.volume = k_sfxVolume;
    fx.ignore_distance_volume = true;
    fx.ignore_distance_fx_mix = true;
    sfxLog("fx", svc_audio_res->replace_sound_table_effect(mod_ctx, SE_CATEGORY_CHARA_SE, 0xD8,
        &fx, &s_sfxFx));

    s_sfxPlayIn = k_sfxPlayDelay;
    s_sfxStopIn = k_sfxPlayDelay + k_sfxStopFrames;
    s_sfxRestoreIn = k_sfxHoldFrames;
}
static void sfxTick() {
    if (s_sfxPlayIn > 0 && --s_sfxPlayIn == 0) {
        mDoAud_seStartMenu(k_sfxCarrierSe);
    }
    if (s_sfxStopIn > 0 && --s_sfxStopIn == 0) {
        mDoAud_seStop(k_sfxCarrierSe, k_sfxStopFade);
    }
    if (s_sfxRestoreIn > 0 && --s_sfxRestoreIn == 0) {
        sfxRestore(f4);
    }
}

static void onColorVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    maFairyCompanion_c::setSelectedColor(static_cast<u8>(value->int_value));
}

static void onLightVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    maFairyCompanion_c::setLightEnabled(value->bool_value);
}

static void onButtonVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    maFairyCompanion_c::setActionButton(static_cast<u8>(value->int_value));
}

static void onRegionVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    const int64_t idx = value->int_value;
    if (idx >= 0 && idx < 6) {
        s_palWaveOffset = k_regionWaveOffsets[idx];
        maFairySfx_play(2);
    }
}

static ModResult buildFairyPanel(ModContext* ctx, UiElementHandle pane, void*, ModError*) {
    UiControlDesc color = UI_CONTROL_DESC_INIT;
    color.kind = UI_CONTROL_DROPDOWN;
    color.label = "Fairy Color";
    color.binding = UI_BINDING_CONFIG_VAR;
    color.config_var = s_colorVar;
    color.options = k_fairyColorNames;
    color.option_count = sizeof(k_fairyColorNames) / sizeof(k_fairyColorNames[0]);
    ModResult result = svc_ui->pane_add_control(ctx, pane, &color, nullptr);
    if (result != MOD_OK) return result;

    UiControlDesc light = UI_CONTROL_DESC_INIT;
    light.kind = UI_CONTROL_TOGGLE;
    light.label = "Fairy Light";
    light.binding = UI_BINDING_CONFIG_VAR;
    light.config_var = s_lightVar;
    result = svc_ui->pane_add_control(ctx, pane, &light, nullptr);
    if (result != MOD_OK) return result;

    UiControlDesc button = UI_CONTROL_DESC_INIT;
    button.kind = UI_CONTROL_DROPDOWN;
    button.label = "Action Button";
    button.binding = UI_BINDING_CONFIG_VAR;
    button.config_var = s_buttonVar;
    button.options = k_fairyButtonNames;
    button.option_count = sizeof(k_fairyButtonNames) / sizeof(k_fairyButtonNames[0]);
    result = svc_ui->pane_add_control(ctx, pane, &button, nullptr);
    if (result != MOD_OK) return result;

    UiControlDesc region = UI_CONTROL_DESC_INIT;
    region.kind = UI_CONTROL_DROPDOWN;
    region.label = "Audio Region";
    region.binding = UI_BINDING_CONFIG_VAR;
    region.config_var = s_regionVar;
    region.options = k_regionWaveNames;
    region.option_count = sizeof(k_regionWaveNames) / sizeof(k_regionWaveNames[0]);
    return svc_ui->pane_add_control(ctx, pane, &region, nullptr);
}

extern "C" {

MOD_EXPORT ModResult mod_initialize(ModError*) {
    if (svc_actor->register_actor(mod_ctx, &maFairyCompanion_c::sProfile, &maFairyCompanion_c::sProcName, &maFairyCompanion_c::sActorHandle) != MOD_OK) return MOD_ERROR;
    s_registered = true;

    ConfigVarDesc color = CONFIG_VAR_DESC_INIT;
    color.name = "fairy-color"; color.type = CONFIG_VAR_INT; color.default_int = FAIRY_COLOR_BLUE;
    if (svc_config->register_var(mod_ctx, &color, &s_colorVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_colorVar, onColorVarChanged, nullptr, nullptr);

    ConfigVarDesc light = CONFIG_VAR_DESC_INIT;
    light.name = "fairy-light"; light.type = CONFIG_VAR_BOOL; light.default_bool = true;
    if (svc_config->register_var(mod_ctx, &light, &s_lightVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_lightVar, onLightVarChanged, nullptr, nullptr);

    ConfigVarDesc button = CONFIG_VAR_DESC_INIT;
    button.name = "fairy-button"; button.type = CONFIG_VAR_INT; button.default_int = FAIRY_BUTTON_LEFT;
    if (svc_config->register_var(mod_ctx, &button, &s_buttonVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_buttonVar, onButtonVarChanged, nullptr, nullptr);

    ConfigVarDesc region = CONFIG_VAR_DESC_INIT;
    region.name = "fairy-audio-region"; region.type = CONFIG_VAR_INT; region.default_int = 0;
    if (svc_config->register_var(mod_ctx, &region, &s_regionVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_regionVar, onRegionVarChanged, nullptr, nullptr);

    int64_t savedColor = FAIRY_COLOR_BLUE; svc_config->get_int(mod_ctx, s_colorVar, &savedColor);
    maFairyCompanion_c::setSelectedColor(static_cast<u8>(savedColor));

    bool savedLight = true; svc_config->get_bool(mod_ctx, s_lightVar, &savedLight);
    maFairyCompanion_c::setLightEnabled(savedLight);

    int64_t savedButton = FAIRY_BUTTON_LEFT; svc_config->get_int(mod_ctx, s_buttonVar, &savedButton);
    maFairyCompanion_c::setActionButton(static_cast<u8>(savedButton));

    int64_t savedRegion = 0; svc_config->get_int(mod_ctx, s_regionVar, &savedRegion);
    if (savedRegion >= 0 && savedRegion < 6) s_palWaveOffset = k_regionWaveOffsets[savedRegion];

    UiModsPanelDesc panel = UI_MODS_PANEL_DESC_INIT;
    panel.build = buildFairyPanel;
    if (svc_ui->register_mods_panel(mod_ctx, &panel) != MOD_OK) return MOD_ERROR;

    sfxPoke();
    maFairyHud_init();
    s_hudInitialized = true;
    return MOD_OK;
}

MOD_EXPORT ModResult mod_update(ModError*) {
    sfxTick();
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
        if (svc_actor->create_actor(mod_ctx, maFairyCompanion_c::sProcName, &params, &s_companionId) == MOD_OK) s_hasCompanion = true;
    }
    return MOD_OK;
}

MOD_EXPORT ModResult mod_shutdown(ModError*) {
    sfxRestore();
    if (s_hasCompanion) { svc_actor->delete_actor(mod_ctx, s_companionId); s_hasCompanion = false; }
    if (s_registered) { svc_actor->unregister_actor(mod_ctx, maFairyCompanion_c::sActorHandle); s_registered = false; }
    if (s_hudInitialized) { maFairyHud_shutdown(); s_hudInitialized = false; }
    return MOD_OK;
}

}
