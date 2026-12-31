#include "AbilitySystem/ACAbilitySystemComponent.h"

#include "Abilities/GameplayAbility.h"
#include "AbilitySystem/Abilities/ACGameplayAbility.h"
#include "GameplayAbilitySpec.h"
#include "GameplayPrediction.h"
#include "ProfilingDebugging/CountersTrace.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"


namespace
{
    TRACE_DECLARE_INT_COUNTER(ACGasUnmatchedPresses, TEXT("AC.GAS.Input.UnmatchedPresses"));
    TRACE_DECLARE_INT_COUNTER(ACGasActivationFailures, TEXT("AC.GAS.Input.ActivationFailures"));
}


// =========================================================
// Ability Input
// =========================================================

void UACAbilitySystemComponent::AbilityInputTagPressed(
    FGameplayTag InputTag
)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.GAS.Input.Pressed");
    HandleAbilityInputTag(InputTag, true);
}


void UACAbilitySystemComponent::AbilityInputTagReleased(
    FGameplayTag InputTag
)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.GAS.Input.Released");
    HandleAbilityInputTag(InputTag, false);
}


// =========================================================
// Ability Input Handling
// =========================================================

void UACAbilitySystemComponent::HandleAbilityInputTag(
    FGameplayTag InputTag,
    bool bPressed
)
{
    // 유효하지 않은 입력 태그 검사
    if (!InputTag.IsValid())
    {
        return;
    }

    // ASC 초기화 및 로컬 플레이어 여부 검사
    if (!AbilityActorInfo.IsValid() ||
        !AbilityActorInfo->AvatarActor.IsValid() ||
        !AbilityActorInfo->IsLocallyControlled())
    {
        return;
    }

    // 어빌리티 목록 순회 중 구조 변경 방지
    ABILITYLIST_SCOPE_LOCK();

    for (FGameplayAbilitySpec& AbilitySpec : GetActivatableAbilities())
    {
        // 유효하지 않거나 제거 예정인 어빌리티 제외
        if (!AbilitySpec.Ability || AbilitySpec.PendingRemove)
        {
            continue;
        }

        // 입력 태그가 일치하는 어빌리티 검색
        if (!AbilitySpec.GetDynamicSpecSourceTags().HasTagExact(InputTag))
        {
            continue;
        }

        // 동일한 입력 상태의 중복 처리 방지
        if (AbilitySpec.InputPressed == bPressed)
        {
            return;
        }

        // 현재 입력 상태 저장
        AbilitySpec.InputPressed = bPressed;

        // 이미 실행 중인 어빌리티
        if (AbilitySpec.IsActive())
        {
            NotifyActiveAbilityInput(AbilitySpec, bPressed);
        }
        // 실행 중이지 않은 어빌리티
        else if (bPressed)
        {
            TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.GAS.Input.TryActivateAbility");
            // 방향 등 추가 데이터가 필요한 경우에도 같은 기술 핸들과 예측 경로 사용
            const auto* Ability = Cast<UACGameplayAbility>(AbilitySpec.Ability.Get());
            FGameplayEventData InputData;
            const bool bActivated = Ability && Ability->BuildInputEventData(AbilityActorInfo->AvatarActor.Get(), InputData)
                ? TriggerAbilityFromGameplayEvent(AbilitySpec.Handle, AbilityActorInfo.Get(), InputTag, &InputData, *this)
                : TryActivateAbility(AbilitySpec.Handle);
            if (!bActivated)
            {
                TRACE_COUNTER_INCREMENT(ACGasActivationFailures);
            }
        }

        // 하나의 입력 태그에는 하나의 어빌리티만 연결
        return;
    }

    // 매칭되지 않은 입력은 누른 시점에만 집계
    if (bPressed)
    {
        TRACE_COUNTER_INCREMENT(ACGasUnmatchedPresses);
    }
}


// =========================================================
// Active Ability Input Event
// =========================================================

void UACAbilitySystemComponent::NotifyActiveAbilityInput(
    FGameplayAbilitySpec& AbilitySpec,
    bool bPressed
)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.GAS.Input.NotifyActiveAbility");

    // InstancedPerActor 방식의 어빌리티 인스턴스 가져오기
    const UGameplayAbility* AbilityInstance =
        AbilitySpec.GetPrimaryInstance();

    if (!ensureMsgf(
        IsValid(AbilityInstance),
        TEXT("Input abilities must use InstancedPerActor: %s"),
        *GetNameSafe(AbilitySpec.Ability.Get())
    ))
    {
        return;
    }

    // 입력 처리 도중 어빌리티가 종료될 수 있으므로 미리 저장
    const FGameplayAbilitySpecHandle AbilityHandle =
        AbilitySpec.Handle;

    const FPredictionKey PredictionKey =
        AbilityInstance->GetCurrentActivationInfo()
        .GetActivationPredictionKey();

    // GameplayAbility에 입력 전달
    if (bPressed)
    {
        AbilitySpecInputPressed(AbilitySpec);
    }
    else
    {
        AbilitySpecInputReleased(AbilitySpec);
    }

    // 입력 콜백에서 어빌리티가 종료된 경우
    if (!AbilitySpec.IsActive() || AbilitySpec.PendingRemove)
    {
        return;
    }

    // AbilityTask에 전달할 이벤트 종류 결정
    const EAbilityGenericReplicatedEvent::Type EventType =
        bPressed
        ? EAbilityGenericReplicatedEvent::InputPressed
        : EAbilityGenericReplicatedEvent::InputReleased;

    // 입력을 기다리고 있는 AbilityTask에 이벤트 전달
    InvokeReplicatedEvent(
        EventType,
        AbilityHandle,
        PredictionKey
    );
}
