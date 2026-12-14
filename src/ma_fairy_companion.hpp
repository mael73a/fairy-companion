#pragma once

#include "mods/svc/actor.h"
#include "f_op/f_op_actor.h"
#include "SSystem/SComponent/c_phase.h"
#include "Z2AudioLib/Z2Creature.h"

// Forward declarations
class mDoExt_McaMorfSO;
class J3DModel;

// HUD hooks / control (implemented in ma_fairy_companion.cpp)
void maFairyHud_init();
void maFairyHud_shutdown();

// Fairy sounds (implemented in mod.cpp)
// 0 = tuck into Link, 1 = come out, 2 = Hey! (lock-on)
void maFairySfx_play(int sfxId);

#define MFAIRYC_NAME "mFairyC"

// Color identifier (indices into fairy tint table)
enum FairyColor_e {
    FAIRY_COLOR_BLUE = 0,  // Navi
    FAIRY_COLOR_ORANGE = 1,  // Tatl
    FAIRY_COLOR_PURPLE = 2,  // Tael
    FAIRY_COLOR_GREEN = 3,  // Extra
};

// Ability trigger button (D-Pad Left or Right to avoid conflict with native actions)
enum FairyButton_e {
    FAIRY_BUTTON_LEFT = 0,
    FAIRY_BUTTON_RIGHT = 1,
};

class maFairyCompanion_c : public fopAc_ac_c {
public:
    // --- Model & Audio ---
    mDoExt_McaMorfSO* mpModelMorf;
    Z2Creature        mSound;

    // --- Flight & Follow Dynamics ---
    f32 mOrbitAngle;
    f32 mSwayPhase;
    f32 mBobPhase;

    // --- Particle Systems ---
    u32 mParticleId;
    u32 mSparkleId;
    u32 mAuraId;
    u8  mParticleTimer;
    u8  mSparkleTimer;
    u8  mAuraTimer;
    u8  mColorId;

    // --- Combat / Ability State ---
    u32  mFrozenId;
    s16  mFrozenTimer;
    bool mAffectSlow;

    virtual ~maFairyCompanion_c();

    cPhs_Step create();
    int       CreateHeap();
    int       Delete();
    int       Execute();
    int       Draw();
    void      setBaseMtx();

    void applyFairyTint(J3DModel* i_model);
    void releaseFrozen();

    // --- Global Configuration ---
    static u8   sSelectedColor;
    static void setSelectedColor(u8 colorId);
    static u8   getSelectedColor() { return sSelectedColor; }

    static bool sLightEnabled;
    static void setLightEnabled(bool enabled) { sLightEnabled = enabled; }
    static bool getLightEnabled() { return sLightEnabled; }

    static u8   sActionButton;
    static void setActionButton(u8 button) {
        sActionButton = (button <= FAIRY_BUTTON_RIGHT) ? button : FAIRY_BUTTON_LEFT;
    }
    static u8   getActionButton() { return sActionButton; }

    // --- Actor Profile & Registration ---
    static int createHeapCallBack(fopAc_ac_c*);

    static s16                    sProcName;
    static ActorHandle            sActorHandle;
    static const ActorProfileDesc sProfile;

    // --- HUD Status ---
    static bool sAbilityReady;
    static u32  sExecTick;
};
