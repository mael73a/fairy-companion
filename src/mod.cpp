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

static const char* k_fairyColorNames[] = {
    "Navi (Blue)",
    "Tatl (Orange)",
    "Tael (Purple)"
};

static const char* k_fairyButtonNames[] = {
    "Pad-Left",
    "Pad-Right"
};

static constexpr uint16_t k_sfxMainWave   = 4557;
static constexpr uint16_t k_sfxMuteWave   = 4693;
static constexpr uint16_t k_sfxDummyWave  = 9999;
static constexpr u32      k_sfxCarrierSe  = Z2SE_FAIRY_S_FLY_RTT;
static constexpr float    k_sfxVolume     = 1.2f;
static constexpr int      k_sfxPlayDelay  = 3;
static constexpr int      k_sfxStopFrames = 45;
static constexpr int      k_sfxStopFade   = 5;
static constexpr int      k_sfxHoldFrames = 90;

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

    mDoAud_seStop(k_sfxCarrierSe, 0);
    sfxRelease();

    sfxLog("main", svc_audio_res->replace_wave(mod_ctx, AUDIO_WAVE_BANK_SOUND_EFFECTS,
        k_sfxMainWave, k_sfxFiles[sfxId], svc_audio_res->default_wave_info, &s_sfxMain));
    sfxLog("mute", svc_audio_res->replace_wave(mod_ctx, AUDIO_WAVE_BANK_SOUND_EFFECTS,
        k_sfxMuteWave, "res/sounds/silence.wav", svc_audio_res->default_wave_info, &s_sfxMute));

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
    // --- Hide & seek & Hey! --------------------------------------------
    static bool s_prevHasLockTarget = false;
    const bool prevWantHidden = s_wantHidden;
    updateHideSchedule(hasLockTarget);

    if (hasLockTarget && !s_prevHasLockTarget) {
        maFairySfx_play(2);
    }
    else if (s_wantHidden != prevWantHidden) {
        maFairySfx_play(s_wantHidden ? 0 : 1);
    }
    s_prevHasLockTarget = hasLockTarget;
