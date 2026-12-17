#include "mods/service.hpp"
#include "mods/svc/actor.h"
#include "mods/svc/config.h"
#include "mods/svc/log.h"
#include "mods/svc/ui.h"

#include "d/actor/d_a_player.h"
#include "ma_fairy_companion.hpp"

#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

#ifdef _WIN32
#include <windows.h>
#include <mmsystem.h>
#endif

DEFINE_MOD();

IMPORT_SERVICE(LogService, svc_log);
IMPORT_SERVICE(ActorService, svc_actor);
IMPORT_SERVICE(ConfigService, svc_config);
IMPORT_SERVICE(UiService, svc_ui);

static bool s_registered = false;
static bool s_hasCompanion = false;
static bool s_hudInitialized = false;
static ActorId s_companionId = 0;

static ConfigVarHandle s_colorVar = 0;
static ConfigVarHandle s_lightVar = 0;
static ConfigVarHandle s_buttonVar = 0;

static const char* k_fairyColorNames[] = {
    "Navi (Blue)",
    "Tatl (Orange)",
    "Tael (Purple)"
};

static const char* k_fairyLightNames[] = {
    "Off",
    "Low (Soft)",
    "Medium (Balanced)",
    "High (Lantern)",
    "Max (Bright)"
};

static const char* k_fairyButtonNames[] = {
    "Pad-Left",
    "Pad-Right"
};

static const char* const k_wavNames[3] = {
    "OOT_Navi_In.wav",
    "OOT_Navi_Out.wav",
    "OOT_Navi_HeyListen.wav",
};

static std::vector<char> s_wavBuffers[3];

static void loadAllWavs() {
#ifdef _WIN32
    const char* appdata = std::getenv("APPDATA");
    std::string baseDir = appdata ? (std::string(appdata) + "\\TwilitRealm\\Dusklight\\mods\\navi_sounds\\") : "mods\\navi_sounds\\";

    for (int i = 0; i < 3; i++) {
        std::string fullPath = baseDir + k_wavNames[i];
        std::ifstream file(fullPath, std::ios::binary | std::ios::ate);
        if (file.is_open()) {
            std::streamsize size = file.tellg();
            if (size > 0) {
                file.seekg(0, std::ios::beg);
                s_wavBuffers[i].resize(static_cast<size_t>(size));
                file.read(s_wavBuffers[i].data(), size);
                svc_log->info(mod_ctx, ("WAV cargado: " + fullPath).c_str());
            }
        } else {
            svc_log->error(mod_ctx, ("Falta WAV en: " + fullPath).c_str());
        }
    }
#endif
}

void maFairySfx_play(int sfxId) {
    if (sfxId < 0 || sfxId > 2) return;
#ifdef _WIN32
    if (!s_wavBuffers[sfxId].empty()) {
        PlaySoundA(s_wavBuffers[sfxId].data(), nullptr, SND_MEMORY | SND_ASYNC | SND_NODEFAULT);
    }
#endif
}

static void onColorVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    maFairyCompanion_c::setSelectedColor(static_cast<u8>(value->int_value));
}

static void onLightVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    maFairyCompanion_c::setLightLevel(static_cast<u8>(value->int_value));
}

static void onButtonVarChanged(ModContext*, ConfigVarHandle, const ConfigVarValue* value, const ConfigVarValue*, void*) {
    maFairyCompanion_c::setActionButton(static_cast<u8>(value->int_value));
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
    light.kind = UI_CONTROL_DROPDOWN;
    light.label = "Light Brightness";
    light.binding = UI_BINDING_CONFIG_VAR;
    light.config_var = s_lightVar;
    light.options = k_fairyLightNames;
    light.option_count = sizeof(k_fairyLightNames) / sizeof(k_fairyLightNames[0]);
    result = svc_ui->pane_add_control(ctx, pane, &light, nullptr);
    if (result != MOD_OK) return result;

    UiControlDesc button = UI_CONTROL_DESC_INIT;
    button.kind = UI_CONTROL_DROPDOWN;
    button.label = "Action Button";
    button.binding = UI_BINDING_CONFIG_VAR;
    button.config_var = s_buttonVar;
    button.options = k_fairyButtonNames;
    button.option_count = sizeof(k_fairyButtonNames) / sizeof(k_fairyButtonNames[0]);
    return svc_ui->pane_add_control(ctx, pane, &button, nullptr);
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
    light.name = "fairy-light-level"; light.type = CONFIG_VAR_INT; light.default_int = 3;
    if (svc_config->register_var(mod_ctx, &light, &s_lightVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_lightVar, onLightVarChanged, nullptr, nullptr);

    ConfigVarDesc button = CONFIG_VAR_DESC_INIT;
    button.name = "fairy-button"; button.type = CONFIG_VAR_INT; button.default_int = FAIRY_BUTTON_LEFT;
    if (svc_config->register_var(mod_ctx, &button, &s_buttonVar) != MOD_OK) return MOD_ERROR;
    svc_config->subscribe(mod_ctx, s_buttonVar, onButtonVarChanged, nullptr, nullptr);

    int64_t savedColor = FAIRY_COLOR_BLUE; svc_config->get_int(mod_ctx, s_colorVar, &savedColor);
    maFairyCompanion_c::setSelectedColor(static_cast<u8>(savedColor));

    int64_t savedLight = 3; svc_config->get_int(mod_ctx, s_lightVar, &savedLight);
    maFairyCompanion_c::setLightLevel(static_cast<u8>(savedLight));

    int64_t savedButton = FAIRY_BUTTON_LEFT; svc_config->get_int(mod_ctx, s_buttonVar, &savedButton);
    maFairyCompanion_c::setActionButton(static_cast<u8>(savedButton));

    UiModsPanelDesc panel = UI_MODS_PANEL_DESC_INIT;
    panel.build = buildFairyPanel;
    if (svc_ui->register_mods_panel(mod_ctx, &panel) != MOD_OK) return MOD_ERROR;

    loadAllWavs();
    maFairyHud_init();
    s_hudInitialized = true;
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
        if (svc_actor->create_actor(mod_ctx, maFairyCompanion_c::sProcName, &params, &s_companionId) == MOD_OK) s_hasCompanion = true;
    }
    return MOD_OK;
}

MOD_EXPORT ModResult mod_shutdown(ModError*) {
#ifdef _WIN32
    PlaySoundA(nullptr, nullptr, 0);
#endif
    for (int i = 0; i < 3; i++) s_wavBuffers[i].clear();
    if (s_hasCompanion) { svc_actor->delete_actor(mod_ctx, s_companionId); s_hasCompanion = false; }
    if (s_registered) { svc_actor->unregister_actor(mod_ctx, maFairyCompanion_c::sActorHandle); s_registered = false; }
    if (s_hudInitialized) { maFairyHud_shutdown(); s_hudInitialized = false; }
    return MOD_OK;
}

}
