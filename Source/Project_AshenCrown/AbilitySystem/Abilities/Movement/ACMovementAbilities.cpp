#include "AbilitySystem/Abilities/Movement/ACMovementAbilities.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayTag.h"
#include "Abilities/Tasks/AbilityTask_WaitInputRelease.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"


// 활성화 이후에도 생명 상태 변경에 따라 진행 중인 이동 취소
bool UACMovementAbility::BeginMovementAbility()
{
    if (!CommitAbility(GetCurrentAbilitySpecHandle(), GetCurrentActorInfo(), GetCurrentActivationInfo()))
    {
        CancelMovementAbility();
        return false;
    }

    const FGameplayTag StopTags[] =
    {
        ACGameplayTags::State_Downed,
        ACGameplayTags::State_Dead
    };

    for (const FGameplayTag& Tag : StopTags)
    {
        UAbilityTask_WaitGameplayTagAdded* Task =
            UAbilityTask_WaitGameplayTagAdded::WaitGameplayTagAdd(this, Tag, nullptr, true);

        Task->Added.AddDynamic(this, &UACMovementAbility::CancelMovementAbility);
        Task->ReadyForActivation();

        // 이미 보유한 태그로 인해 대기 시작과 동시에 취소된 경우
        if (!IsActive())
        {
            return false;
        }
    }

    return true;
}


void UACMovementAbility::CancelMovementAbility()
{
    if (IsActive())
    {
        K2_CancelAbility();
    }
}


// 달리기 상태의 부여와 회수는 GAS가 담당
UACGA_Sprint::UACGA_Sprint(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    ActivationOwnedTags.AddTag(ACGameplayTags::State_Sprinting);
}


void UACGA_Sprint::ActivateAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData
)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Sprint.Activate");

    if (!BeginMovementAbility())
    {
        return;
    }

    // 기존 ASC에서 전달하는 입력 해제 이벤트 대기
    UAbilityTask_WaitInputRelease* ReleaseTask =
        UAbilityTask_WaitInputRelease::WaitInputRelease(this, true);

    ReleaseTask->OnRelease.AddDynamic(this, &UACGA_Sprint::OnSprintReleased);
    ReleaseTask->ReadyForActivation();
}


void UACGA_Sprint::OnSprintReleased(float TimeHeld)
{
    if (IsActive())
    {
        K2_EndAbility();
    }
}


// 실행 시점에 달리기 상태가 필요하며 진행 중에는 별도 상태 유지
UACGA_Slide::UACGA_Slide(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    ActivationRequiredTags.AddTag(ACGameplayTags::State_Sprinting);
    ActivationOwnedTags.AddTag(ACGameplayTags::State_Sliding);
}


bool UACGA_Slide::CanActivateAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayTagContainer* SourceTags,
    const FGameplayTagContainer* TargetTags,
    FGameplayTagContainer* OptionalRelevantTags
) const
{
    if (!ActorInfo || !Super::CanActivateAbility(Handle, ActorInfo, SourceTags, TargetTags, OptionalRelevantTags))
    {
        return false;
    }

    // CDO에서도 호출되므로 전달받은 ActorInfo에서 현재 캐릭터 조회
    const ACharacter* Character = Cast<ACharacter>(ActorInfo->AvatarActor.Get());
    const UCharacterMovementComponent* Movement =
        IsValid(Character) ? Character->GetCharacterMovement() : nullptr;

    // 정지, 감속만 남은 상태, 공중 및 잘못된 몽타주 설정 제외
    return IsValid(Movement) &&
        Movement->IsMovingOnGround() &&
        Movement->GetCurrentAcceleration().SizeSquared2D() > 0.0 &&
        Movement->Velocity.Size2D() > Movement->MaxWalkSpeed &&
        IsValid(SlideMontage) && !SlideMontage->HasRootMotion() &&
        SlideMontage->GetPlayLength() > 0.0f &&
        SlideSpeed > 0.0f && SlideDuration >= 0.1f;
}


void UACGA_Slide::ActivateAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData
)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Slide.Activate");

    ACharacter* Character = GetAvatarCharacter();
    UCharacterMovementComponent* Movement =
        IsValid(Character) ? Character->GetCharacterMovement() : nullptr;

    if (!IsValid(Movement) || !IsValid(SlideMontage))
    {
        CancelMovementAbility();
        return;
    }

    // 카메라 회전과 무관하게 발동 순간의 수평 진행 방향 고정
    const FVector Direction = Movement->Velocity.GetSafeNormal2D();
    if (Direction.IsNearlyZero())
    {
        CancelMovementAbility();
        return;
    }

    if (!BeginMovementAbility())
    {
        return;
    }

    // 몽타주는 포즈만 재생하고 실제 위치 변경은 이동 태스크가 담당
    const float PlayRate = SlideMontage->GetPlayLength() / SlideDuration;
    UAbilityTask_PlayMontageAndWait* PoseTask =
        UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(
            this, NAME_None, SlideMontage, PlayRate, NAME_None, true
        );

    PoseTask->OnInterrupted.AddDynamic(this, &UACGA_Slide::CancelMovementAbility);
    PoseTask->OnCancelled.AddDynamic(this, &UACGA_Slide::CancelMovementAbility);
    PoseTask->ReadyForActivation();

    // 애니메이션을 시작할 수 없었던 경우 이동만 실행되는 상황 방지
    if (!IsActive())
    {
        return;
    }

    UAbilityTask_ApplyRootMotionConstantForce* MotionTask =
        UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
            this,
            FName(TEXT("ACSlide")),
            Direction,
            SlideSpeed,
            SlideDuration,
            false,
            nullptr,
            ERootMotionFinishVelocityMode::ClampVelocity,
            FVector::ZeroVector,
            Movement->MaxWalkSpeed,
            true
        );

    MotionTask->OnFinish.AddDynamic(this, &UACGA_Slide::OnSlideFinished);
    MotionTask->ReadyForActivation();
}


void UACGA_Slide::OnSlideFinished()
{
    if (IsActive())
    {
        K2_EndAbility();
    }
}