#include "AbilitySystem/Tags/ACGameplayTags.h"

namespace ACGameplayTags
{
    // =========================================================
    // Input Tags
    // =========================================================

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Input_Primary,
        "Input.Primary",
        "기본 공격 입력"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Input_Secondary,
        "Input.Secondary",
        "캐릭터별 특수 행동 입력"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Input_Sprint,
        "Input.Sprint",
        "기존 컨트롤러의 달리기 입력 에셋 호환용"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Input_Mobility,
        "Input.Mobility",
        "직업별 기동기 입력"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Input_Ultimate,
        "Input.Ultimate",
        "궁극기 입력"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Input_Skill,
        "Input.Skill",
        "추가 스킬 입력"
    );


    // =========================================================
    // Ability & Cooldown Tags
    // =========================================================

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Ability_Mobility,
        "Ability.Mobility",
        "기동기 어빌리티 식별"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Cooldown_Mobility,
        "Cooldown.Mobility",
        "기동기 재사용 대기 중"
    );


    // =========================================================
    // State Tags
    // =========================================================

    // Combat

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        State_Attacking,
        "State.Attacking",
        "공격 중인 상태"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        State_Guarding,
        "State.Guarding",
        "가드 중인 상태"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        State_Parrying,
        "State.Parrying",
        "패링 중인 상태"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        State_Aiming,
        "State.Aiming",
        "정밀 조준 중인 상태"
    );


    // Movement

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        State_Sprinting,
        "State.Sprinting",
        "기본 달리기 속도를 넘어 전력질주 중인 상태"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        State_UsingMobility,
        "State.UsingMobility",
        "기동기 사용 중"
    );


    // Life

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        State_Downed,
        "State.Downed",
        "쓰러져서 아군의 구조를 기다리는 상태"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        State_Dead,
        "State.Dead",
        "사망한 상태"
    );


    // =========================================================
    // Data Tags
    // =========================================================

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Data_Damage,
        "Data.Damage",
        "GameplayEffect에 전달하는 피해량"
    );

    UE_DEFINE_GAMEPLAY_TAG_COMMENT(
        Data_Heal,
        "Data.Heal",
        "GameplayEffect에 전달하는 회복량"
    );
}
