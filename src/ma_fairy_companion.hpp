#pragma once

#include "mods/svc/actor.h"
#include "f_op/f_op_actor.h"
#include "SSystem/SComponent/c_phase.h"
#include "Z2AudioLib/Z2Creature.h"

class mDoExt_McaMorfSO;
class J3DModel;

void maFairyHud_init();
void maFairyHud_shutdown();

// 0 = entra en Link, 1 = sale de Link, 2 = Hey! (apuntar Z/L)
void maFairySfx_play(int sfxId);

#define MFAIRYC_NAME "mFairyC"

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

    virtual ~maFairyCompanion_c();

    cPhs_Step create();
    int       CreateHeap();
    int       Delete();
    int       Execute();
    int       Draw();
    void      setBaseMtx();

    void applyFairyTint(J3DModel* i_model);

    static bool sLightEnabled;
    static void setLightEnabled(bool enabled) { sLightEnabled = enabled; }
    static bool getLightEnabled() { return sLightEnabled; }

    static int createHeapCallBack(fopAc_ac_c*);

    static s16                    sProcName;
    static ActorHandle            sActorHandle;
    static const ActorProfileDesc sProfile;

    static u32 sExecTick;
};
