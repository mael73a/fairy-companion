#include "ma_fairy_companion.hpp"

#include <cmath>

#include <dolphin/gx.h>
#include "JSystem/J3DGraphAnimator/J3DModelData.h"
#include "JSystem/J3DGraphBase/J3DMaterial.h"

#include "d/actor/d_a_alink.h"
#include "d/actor/d_a_player.h"
#include "d/d_attention.h"
#include "d/d_bomb.h"
#include "d/d_com_inf_game.h"
#include "d/d_kankyo.h"
#include "f_op/f_op_actor_mng.h"
#include "m_Do/m_Do_controller_pad.h"
#include "m_Do/m_Do_ext.h"
#include "m_Do/m_Do_mtx.h"

static constexpr u32 k_heapSize = 0x1100;
static constexpr u8  k_defaultFloorCol = 0xFF;
static constexpr u32 k_noActorId = 0xFFFFFFFF;
static constexpr s16 k_tatlFreezeFrames = 150;
static constexpr s16 k_naviSlowFrames = 240;
static constexpr int k_slowRunEvery = 3;
static constexpr u8  k_particleInterval = 8;
static constexpr u8  k_auraInterval = 1;
static constexpr u32 k_fairyTintReg = 1;

static constexpr f32 k_pi = 3.14159265358979323846f;
static constexpr f32 k_twoPi = 2.0f * k_pi;
static constexpr f32 k_angleToRad = k_pi / 32768.0f;

struct FairyTint_s {
    u8 bodyR, bodyG, bodyB;
    u8 prmR, prmG, prmB;
    u8 envR, envG, envB;
    u8 auraR, auraG, auraB;
    u8 auraAlpha;
};

static const FairyTint_s k_fairyTints[] = {
    {   0, 117, 235,   80, 180, 255,   20,  60, 200,   70, 170, 255, 140 }, // 0: Navi (Azul)
    { 200, 150,  20,  255, 190,  70,  200,  90,  10,  255, 175,  60, 140 }, // 1: Tatl (Naranja)
    { 204,   0, 240,  102,   0,  80,  100,  20, 200,  175,  90, 255, 140 }, // 2: Tael (Morado)
    {  50, 255,  80,  110, 255, 140,   20, 180,  50,   90, 255, 120, 140 }, // 3: Verde
};

// Tinte rojo vivo para cuando Navi fija un enemigo con Z/L
static const FairyTint_s k_enemyRedTint = {
    255,  30,  25,  255,  70,  50,  210,  20,  15,  255,  55,  40, 220
};

static constexpr u8 k_fairyTintCount = static_cast<u8>(sizeof(k_fairyTints) / sizeof(k_fairyTints[0]));

static bool s_isEnemyLocked = false;

static inline const FairyTint_s& getActiveTint(u8 colorId) {
    if (s_isEnemyLocked) {
        return k_enemyRedTint;
    }
    if (colorId >= k_fairyTintCount) colorId = FAIRY_COLOR_BLUE;
    return k_fairyTints[colorId];
}

static inline void wrapAngle(f32& angle) {
    if (angle > k_twoPi) angle -= k_twoPi;
}

static constexpr f32 k_tuckHeight = 130.0f;
static constexpr f32 k_hideRate   = 0.035f;
static constexpr f32 k_emergeRate = 0.12f;
static constexpr s32 k_awakeMin   = 450;
static constexpr s32 k_awakeMax   = 900;
static constexpr s32 k_hiddenMin  = 180;
static constexpr s32 k_hiddenMax  = 300;

static bool s_wantHidden = false;
static s32  s_stateTimer = -1;
static f32  s_hideBlend  = 0.0f;
static f32  s_baseScale  = 0.0f;
static u32  s_rndState   = 0x1234ABCD;

static s32 fairy_randRange(s32 lo, s32 hi) {
    s_rndState = s_rndState * 1664525u + 1013904223u + maFairyCompanion_c::sExecTick;
    return lo + static_cast<s32>((s_rndState >> 8) % static_cast<u32>(hi - lo + 1));
}

static void resetHideState() {
    s_wantHidden = false;
    s_stateTimer = -1;
    s_hideBlend = 0.0f;
    s_baseScale = 0.0f;
    s_isEnemyLocked = false;
}

static void updateHideSchedule(bool hasLockTarget) {
    if (hasLockTarget) {
        s_wantHidden = false;
        s_stateTimer = -1;
        return;
    }
    if (s_stateTimer < 0) {
        s_stateTimer = s_wantHidden ? fairy_randRange(k_hiddenMin, k_hiddenMax)
                                    : fairy_randRange(k_awakeMin, k_awakeMax);
    }
    if (--s_stateTimer <= 0) {
        s_wantHidden = !s_wantHidden;
        s_stateTimer = -1;
    }
}

static f32 updateHideBlend(bool hasLockTarget) {
    const f32 goal = s_wantHidden ? 1.0f : 0.0f;
    const f32 rate = hasLockTarget ? k_emergeRate : k_hideRate;

    if (s_hideBlend < goal) {
        s_hideBlend = (s_hideBlend + rate > goal) ? goal : (s_hideBlend + rate);
    } else if (s_hideBlend > goal) {
        s_hideBlend = (s_hideBlend - rate < goal) ? goal : (s_hideBlend - rate);
    }

    const f32 s = s_baseScale * (1.0f - s_hideBlend);
    return (s < 0.001f) ? 0.001f : s;
}

u8          maFairyCompanion_c::sSelectedColor = FAIRY_COLOR_BLUE;
u8          maFairyCompanion_c::sLightLevel    = 2;
u8          maFairyCompanion_c::sActionButton  = FAIRY_BUTTON_LEFT;
bool        maFairyCompanion_c::sAbilityReady  = false;
u32         maFairyCompanion_c::sExecTick      = 0;
s16         maFairyCompanion_c::sProcName      = -1;
ActorHandle maFairyCompanion_c::sActorHandle   = -1;

void maFairyHud_init() {}
void maFairyHud_shutdown() {}

void maFairyCompanion_c::setSelectedColor(u8 colorId) {
    sSelectedColor = (colorId < k_fairyTintCount) ? colorId : FAIRY_COLOR_BLUE;
}

maFairyCompanion_c::~maFairyCompanion_c() {}

cPhs_Step maFairyCompanion_c::create() {
    fopAcM_ct(this, maFairyCompanion_c);

    if (!fopAcM_entrySolidHeap(this, createHeapCallBack, k_heapSize)) {
        return cPhs_ERROR_e;
    }

    dKy_tevstr_init(&tevStr, fopAcM_GetRoomNo(this), k_defaultFloorCol);

    fopAcM_SetMtx(this, mpModelMorf->getModel()->getBaseTRMtx());
    fopAcM_SetMin(this, -50.0f, -50.0f, -50.0f);
    fopAcM_SetMax(this, 50.0f, 50.0f, 50.0f);

    mSound.init(&current.pos, &eyePos, 3, 1);

    mLight.mPosition = current.pos;
    mLight.mColor.r = 35;
    mLight.mColor.g = 140;
    mLight.mColor.b = 230;
    mLight.mPow = 130.0f;
    mLight.mFluctuation = 0.0f;
    dKy_efplight_set(&mLight);

    mOrbitAngle = 0.0f;
    mSwayPhase = 0.0f;
    mBobPhase = 1.5f;
    mColorId = sSelectedColor;
    mParticleId = 0;
    mParticleTimer = 0;
    mSparkleId = 0;
    mSparkleTimer = 0;
    mAuraId = 0;
    mAuraTimer = 0;
    mFrozenId = k_noActorId;
    mFrozenTimer = 0;
    mAffectSlow = false;

    Execute();
    return cPhs_COMPLEATE_e;
}

int maFairyCompanion_c::CreateHeap() {
    void* modelData = dComIfG_getObjectRes("Always", 0x21);
    if (modelData == NULL) return 0;

    mpModelMorf = JKR_NEW mDoExt_McaMorfSO(
        static_cast<J3DModelData*>(modelData), NULL, NULL,
        static_cast<J3DAnmTransform*>(dComIfG_getObjectRes("Always", 0xF)),
        2, 0.4f, 0, -1, &mSound, 0x80000, 0x11000084);

    return mpModelMorf != NULL;
}

int maFairyCompanion_c::createHeapCallBack(fopAc_ac_c* i_this) {
    return static_cast<maFairyCompanion_c*>(i_this)->CreateHeap();
}

void maFairyCompanion_c::releaseFrozen() {
    if (mFrozenId != k_noActorId) {
        fopAc_ac_c* affected = fopAcM_SearchByID(mFrozenId);
        if (affected != NULL && fpcM_IsPause(affected, 1)) {
            fpcM_PauseDisable(affected, 1);
        }
        mFrozenId = k_noActorId;
        mFrozenTimer = 0;
    }
}

int maFairyCompanion_c::Delete() {
    dKy_efplight_cut(&mLight);
    releaseFrozen();
    resetHideState();
    if (heap != NULL && mpModelMorf != NULL) {
        mpModelMorf->stopZelAnime();
    }
    this->~maFairyCompanion_c();
    return 1;
}
int maFairyCompanion_c::Execute() {
    sExecTick++;

    if (s_baseScale <= 0.0f && scale.x > 0.01f) {
        s_baseScale = scale.x;
    }

    if (mColorId != sSelectedColor) {
        releaseFrozen();
        mColorId = sSelectedColor;
    }

    daPy_py_c* player = daPy_getPlayerActorClass();
    daAlink_c* alink = daAlink_getAlinkActorClass();

    dAttention_c* attention = dComIfGp_getAttention();
    const bool hasLockTarget = (attention != NULL && attention->LockonTruth());
    fopAc_ac_c* lockTarget = hasLockTarget ? attention->LockonTarget(0) : NULL;
    const bool lockedOnEnemy = (lockTarget != NULL && fopAcM_IsActor(lockTarget) && lockTarget->group == fopAc_ENEMY_e);
    sAbilityReady = lockedOnEnemy;
    s_isEnemyLocked = lockedOnEnemy;

    static bool s_prevHasLockTarget = false;
    const bool prevWantHidden = s_wantHidden;
    updateHideSchedule(hasLockTarget);

    if (hasLockTarget && !s_prevHasLockTarget) {
        maFairySfx_play(2);
    } else if (s_wantHidden != prevWantHidden) {
        maFairySfx_play(s_wantHidden ? 0 : 1);
    }
    s_prevHasLockTarget = hasLockTarget;

    const f32 hideScale = updateHideBlend(hasLockTarget);
    scale.x = hideScale;
    scale.y = hideScale;
    scale.z = hideScale;

    if (hasLockTarget && lockTarget != NULL) {
        mOrbitAngle += 0.06f;
        wrapAngle(mOrbitAngle);

        constexpr f32 orbitRadius = 50.0f;
        constexpr f32 orbitHeight = 100.0f;

        const cXyz& centerPos = lockTarget->current.pos;
        cXyz hoverPos;
        hoverPos.x = centerPos.x + orbitRadius * std::sin(mOrbitAngle);
        hoverPos.y = centerPos.y + orbitHeight;
        hoverPos.z = centerPos.z + orbitRadius * std::cos(mOrbitAngle);

        constexpr f32 orbitFollowSpeed = 0.15f;
        current.pos.x += (hoverPos.x - current.pos.x) * orbitFollowSpeed;
        current.pos.y += (hoverPos.y - current.pos.y) * orbitFollowSpeed;
        current.pos.z += (hoverPos.z - current.pos.z) * orbitFollowSpeed;

        cXyz diff = centerPos - current.pos;
        shape_angle.y = cM_atan2s(diff.x, diff.z);
    } else if (player != NULL) {
        const f32 facingRad = player->current.angle.y * k_angleToRad;
        const f32 behindRad = facingRad + k_pi;
        const f32 sinBehind = std::sin(behindRad);
        const f32 cosBehind = std::cos(behindRad);

        constexpr f32 followDist = 25.0f;
        f32 targetX = player->current.pos.x + followDist * sinBehind;
        f32 targetZ = player->current.pos.z + followDist * cosBehind;

        mSwayPhase += 0.025f;
        wrapAngle(mSwayPhase);
        const f32 sway = 70.0f * std::sin(mSwayPhase);
        targetX += sway * cosBehind;
        targetZ -= sway * sinBehind;

        mBobPhase += 0.035f;
        wrapAngle(mBobPhase);
        const f32 bob = 27.0f * std::sin(mBobPhase);

        const f32 heightOffset = (alink != NULL && alink->checkReinRide()) ? 80.0f : 160.0f;
        const f32 flyY = player->current.pos.y + heightOffset + bob;
        const f32 tuckY = player->current.pos.y + k_tuckHeight;

        const f32 goalX = targetX + (player->current.pos.x - targetX) * s_hideBlend;
        const f32 goalZ = targetZ + (player->current.pos.z - targetZ) * s_hideBlend;
        const f32 goalY = flyY + (tuckY - flyY) * s_hideBlend;

        const f32 followSpeed = 0.12f + 0.08f * s_hideBlend;
        current.pos.x += (goalX - current.pos.x) * followSpeed;
        current.pos.y += (goalY - current.pos.y) * followSpeed;
        current.pos.z += (goalZ - current.pos.z) * followSpeed;

        shape_angle.y = fopAcM_searchPlayerAngleY(this);
    }

    if (mFrozenId != k_noActorId) {
        fopAc_ac_c* affected = fopAcM_SearchByID(mFrozenId);
        if (affected == NULL || --mFrozenTimer <= 0) {
            releaseFrozen();
        } else {
            const bool shouldPause = mAffectSlow ? ((mFrozenTimer % k_slowRunEvery) != 0) : true;
            if (shouldPause) {
                if (!fpcM_IsPause(affected, 1)) fpcM_PauseEnable(affected, 1);
            } else {
                if (fpcM_IsPause(affected, 1)) fpcM_PauseDisable(affected, 1);
            }
        }
    }

    bool actionPressed = false;
    switch (sActionButton) {
    case FAIRY_BUTTON_RIGHT:
        actionPressed = (mDoCPd_c::getTrigRight(PAD_1) != 0);
        break;
    case FAIRY_BUTTON_LEFT:
    default:
        actionPressed = (mDoCPd_c::getTrigLeft(PAD_1) != 0);
        break;
    }

    if (lockedOnEnemy && actionPressed) {
        switch (mColorId) {
        case FAIRY_COLOR_BLUE:
        case FAIRY_COLOR_ORANGE: {
            if (mFrozenId == k_noActorId) {
                mAffectSlow = (mColorId == FAIRY_COLOR_BLUE);
                mFrozenId = fopAcM_GetID(lockTarget);
                mFrozenTimer = mAffectSlow ? k_naviSlowFrames : k_tatlFreezeFrames;
                fpcM_PauseEnable(lockTarget, 1);
            }
            break;
        }
        case FAIRY_COLOR_PURPLE: {
            cXyz bombPos = lockTarget->current.pos;
            dBomb_c::createNormalBombExplode(&bombPos);
            break;
        }
        default:
            break;
        }
    }

    tevStr.room_no = fopAcM_GetRoomNo(this);
    dKy_setLight_nowroom_actor(&tevStr);

    const FairyTint_s& tint = getActiveTint(mColorId);

    // Luz real siempre activa en Link humano (cambia a rojo si fija a un enemigo)
    if (sLightLevel > 0 && s_hideBlend < 0.5f) {
        if ((sExecTick & 1) == 0) {
            mLight.mPosition = current.pos;
        }
        if (s_isEnemyLocked) {
            mLight.mColor.r = 235;
            mLight.mColor.g = 40;
            mLight.mColor.b = 30;
        } else {
            mLight.mColor.r = 35;
            mLight.mColor.g = 140;
            mLight.mColor.b = 230;
        }

        f32 targetPow = 130.0f;
        switch (sLightLevel) {
        case 1: targetPow = 75.0f;  break;
        case 2: targetPow = 130.0f; break;
        case 3: targetPow = 190.0f; break;
        case 4: targetPow = 260.0f; break;
        default: break;
        }
        mLight.mPow = targetPow;
    } else {
        mLight.mPow = 0.0f;
    }

    const GXColor prmColor = { tint.prmR, tint.prmG, tint.prmB, 0xFF };
    const GXColor envColor = { tint.envR, tint.envG, tint.envB, 0xFF };

    if (s_hideBlend < 0.5f && ++mParticleTimer >= k_particleInterval) {
        mParticleTimer = 0;
        mParticleId = dComIfGp_particle_set(mParticleId, 0x72F, &current.pos, &tevStr, &shape_angle,
            NULL, 0xFF, NULL, -1, &prmColor, &envColor, NULL);
    }

    if (s_hideBlend < 0.5f && ++mSparkleTimer >= k_particleInterval) {
        mSparkleTimer = 0;
        mSparkleId = dComIfGp_particle_set(mSparkleId, 0x731, &current.pos, &tevStr, &shape_angle,
            NULL, 0xFF, NULL, -1, &prmColor, &envColor, NULL);
    }

    if (s_hideBlend < 0.5f && ++mAuraTimer >= k_auraInterval) {
        mAuraTimer = 0;
        const GXColor auraCol = { tint.auraR, tint.auraG, tint.auraB, 0xFF };
        const f32 pulse = 0.75f + 0.25f * std::sin(mBobPhase * 2.0f);
        const u8 pulsedAlpha = static_cast<u8>(tint.auraAlpha * pulse);
        const u8 auraAlpha = lockedOnEnemy ? 255 : pulsedAlpha;

        mAuraId = dComIfGp_particle_set(mAuraId, 0x730, &current.pos, &tevStr, &shape_angle,
            NULL, auraAlpha, NULL, -1, &auraCol, &auraCol, NULL);
    }

    mpModelMorf->play(0, dComIfGp_getReverb(fopAcM_GetRoomNo(this)));
    eyePos = attention_info.position = current.pos;
    attention_info.flags = 0;

    setBaseMtx();
    return 1;
}

void maFairyCompanion_c::setBaseMtx() {
    mDoMtx_stack_c::transS(current.pos);
    mDoMtx_stack_c::ZXYrotM(shape_angle);
    mDoMtx_stack_c::scaleM(scale);
    mpModelMorf->getModel()->setBaseTRMtx(mDoMtx_stack_c::get());
    mpModelMorf->modelCalc();
}

void maFairyCompanion_c::applyFairyTint(J3DModel* i_model) {
    J3DModelData* modelData = i_model->getModelData();
    const FairyTint_s& tint = getActiveTint(mColorId);
    J3DGXColorS10 tevCol;
    tevCol.r = static_cast<s16>(tint.bodyR);
    tevCol.g = static_cast<s16>(tint.bodyG);
    tevCol.b = static_cast<s16>(tint.bodyB);
    tevCol.a = 0xFF;

    for (u16 i = 0; i < modelData->getMaterialNum(); i++) {
        J3DMaterial* mat = modelData->getMaterialNodePointer(i);
        if (mat != NULL) {
            mat->getTevBlock()->setTevColor(k_fairyTintReg, &tevCol);
        }
    }
}

int maFairyCompanion_c::Draw() {
    if (s_hideBlend >= 0.99f) return 1;

    J3DModel* model = mpModelMorf->getModel();
    g_env_light.settingTevStruct(0, &current.pos, &tevStr);
    g_env_light.setLightTevColorType_MAJI(model, &tevStr);
    applyFairyTint(model);
    mpModelMorf->entryDL();
    return 1;
}

static int maFairyCompanion_Create(void* i_this) {
    return static_cast<maFairyCompanion_c*>(i_this)->create();
}
static int maFairyCompanion_Delete(void* i_this) {
    return static_cast<maFairyCompanion_c*>(i_this)->Delete();
}
static int maFairyCompanion_Execute(void* i_this) {
    return static_cast<maFairyCompanion_c*>(i_this)->Execute();
}
static int maFairyCompanion_Draw(void* i_this) {
    return static_cast<maFairyCompanion_c*>(i_this)->Draw();
}
static int maFairyCompanion_IsDelete(void*) {
    return 1;
}

const ActorProfileDesc maFairyCompanion_c::sProfile = {
    MFAIRYC_NAME,
    fopAc_ACTOR_e,
    sizeof(maFairyCompanion_c),
    0,
    0,
    0,
    0,
    maFairyCompanion_Create,
    maFairyCompanion_Delete,
    maFairyCompanion_Execute,
    maFairyCompanion_IsDelete,
    maFairyCompanion_Draw,
};
