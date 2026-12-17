#pragma once

#include "mods/svc/actor.h"
#include "f_op/f_op_actor.h"
#include "SSystem/SComponent/c_phase.h"
#include "Z2AudioLib/Z2Creature.h"

class mDoExt_McaMorfSO;
class J3DModel;

void maFairyHud_init();
void maFairyHud_shutdown();
void maFairySfx_play(int sfxId);

#define MFAIRYC_NAME "mFairyC"

enum FairyColor_e {
    FAIRY_COLOR_BLUE = 0,
    FAIRY_COLOR_ORANGE = 1,
    FAIRY_COLOR_PURPLE = 2,
    FAIRY_COLOR_GREEN = 3,
};

enum FairyButton_e {
    FAIRY_BUTTON_LEFT = 0,
    FAIRY_BUTTON_RIGHT = 1,
};

class maFairyCompanion_c : public fopAc_ac_c {
public:
    mDoExt_McaMorfSO* mpModelMorf;
    Z2Creature        mSound;

    f32 mOrbitAngle;
    f32 mSwayPhase;
    f32 mBobPhase;

    u32 mParticleId;
    u32 mSparkleId;
    u32 mAuraId;
    u8  mParticleTimer;
    u8  mSparkleTimer;
    u8  mAuraTimer;
    u8  mColorId;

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

    static u8   sSelectedColor;
    static void setSelectedColor(u8 colorId);
    static u8   getSelectedColor() { return sSelectedColor; }

    // 0 = Off, 1 = Low, 2 = Medium, 3 = High (Lantern), 4 = Max
    static u8   sLightLevel;
    static void setLightLevel(u8 level) { sLightLevel = (level <= 4) ? level : 2; }
    static u8   getLightLevel() { return sLightLevel; }

    static u8   sActionButton;
    static void setActionButton(u8 button) {
        sActionButton = (button <= FAIRY_BUTTON_RIGHT) ? button : FAIRY_BUTTON_LEFT;
    }
    static u8   getActionButton() { return sActionButton; }

    static int createHeapCallBack(fopAc_ac_c*);

    static s16                    sProcName;
    static ActorHandle            sActorHandle;
    static const ActorProfileDesc sProfile;

    static bool sAbilityReady;
    static u32  sExecTick;
};
