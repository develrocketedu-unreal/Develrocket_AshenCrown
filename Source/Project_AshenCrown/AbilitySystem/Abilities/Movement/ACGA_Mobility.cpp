#include "AbilitySystem/Abilities/Movement/ACGA_Mobility.h"

#include "Abilities/Tasks/AbilityTask_ApplyRootMotionConstantForce.h"
#include "Abilities/Tasks/AbilityTask_PlayMontageAndWait.h"
#include "Abilities/Tasks/AbilityTask_WaitGameplayTag.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Animation/AnimMontage.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "GameFramework/RootMotionSource.h"
#include "Player/ACPlayerCharacter.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Templates/UnrealTemplate.h"


// =========================================================
// Mobility
// =========================================================

UACGA_Mobility::UACGA_Mobility(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    // 루트 모션 태스크가 참조하는 기동기 인스턴스의 네트워크 복제 허용
    ReplicationPolicy = EGameplayAbilityReplicationPolicy::ReplicateYes;

    // 기술 분류와 사용 중인 캐릭터의 상태 구분
    FGameplayTagContainer Tags = GetAssetTags();
    Tags.AddTag(ACGameplayTags::Ability_Mobility);
    SetAssetTags(Tags);

    ActivationOwnedTags.AddTag(ACGameplayTags::State_UsingMobility);
    ActivationBlockedTags.AddTag(ACGameplayTags::State_UsingMobility);
    ActivationBlockedTags.AddTag(ACGameplayTags::Cooldown_Mobility);
}


bool UACGA_Mobility::BuildInputEventData(const AActor* Avatar, FGameplayEventData& OutData) const
{
    const AACPlayerCharacter* Player = Cast<AACPlayerCharacter>(Avatar);
    if (!IsValid(Player))
    {
        return false;
    }

    // 이동 패킷보다 발동 요청이 먼저 도착해도 양쪽에서 같은 방향 사용
    const FVector Input = Player->GetMoveInputDirection();
    const FVector Direction = Input.IsNearlyZero() ? -Player->GetActorForwardVector() : Input;
    OutData.EventMagnitude = static_cast<float>(Direction.Rotation().Yaw);
    return true;
}


bool UACGA_Mobility::CanActivateAbility(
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

    // 인스턴스 생성 전에도 검사할 수 있도록 ActorInfo에서 현재 캐릭터 조회
    ACharacter* Character = Cast<ACharacter>(ActorInfo->AvatarActor.Get());
    return IsValid(Character) && CanStartMobility(Character);
}


void UACGA_Mobility::ActivateAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    const FGameplayEventData* TriggerEventData
)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Mobility.Activate");

    ACharacter* Character = GetAvatarCharacter();
    if (!IsValid(Character))
    {
        CancelMobility();
        return;
    }

    // 입력 요청은 월드 Yaw만 전달하고 속도와 지속 시간은 기술 설정에서 결정
    FVector Direction = -Character->GetActorForwardVector().GetSafeNormal2D();
    if (TriggerEventData && TriggerEventData->EventTag == ACGameplayTags::Input_Mobility)
    {
        const float Yaw = TriggerEventData->EventMagnitude;
        if (!FMath::IsFinite(Yaw) || FMath::Abs(Yaw) > 180.0f)
        {
            CancelMobility();
            return;
        }
        Direction = FRotator(0.0f, Yaw, 0.0f).Vector();
    }

    if (!CommitAbility(Handle, ActorInfo, ActivationInfo) || !IsActive())
    {
        CancelMobility();
        return;
    }

    // 직업별 동작을 시작하기 전에 다운 및 사망에 따른 취소 처리 연결
    const FGameplayTag StopTags[] = { ACGameplayTags::State_Downed, ACGameplayTags::State_Dead };
    for (const FGameplayTag& Tag : StopTags)
    {
        UAbilityTask_WaitGameplayTagAdded* Task =
            UAbilityTask_WaitGameplayTagAdded::WaitGameplayTagAdd(this, Tag, nullptr, true);
        Task->Added.AddDynamic(this, &UACGA_Mobility::CancelMobility);
        Task->ReadyForActivation();

        // 이미 보유한 태그로 인해 대기 시작과 동시에 취소된 경우
        if (!IsActive())
        {
            return;
        }
    }

    StartMobility(Character, Direction);
}


void UACGA_Mobility::CancelAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    bool bReplicateCancelAbility
)
{
    // 취소 중인 몽타주의 OnInterrupted가 동일한 기동기를 다시 취소하는 상황 방지
    if (bCancellingMobility)
    {
        return;
    }

    TGuardValue<bool> Guard(bCancellingMobility, true);
    Super::CancelAbility(Handle, ActorInfo, ActivationInfo, bReplicateCancelAbility);
}


void UACGA_Mobility::EndAbility(
    const FGameplayAbilitySpecHandle Handle,
    const FGameplayAbilityActorInfo* ActorInfo,
    const FGameplayAbilityActivationInfo ActivationInfo,
    bool bReplicateEndAbility,
    bool bWasCancelled
)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Mobility.End");

    Super::EndAbility(Handle, ActorInfo, ActivationInfo, bReplicateEndAbility, bWasCancelled);

    // 기동기 상태 해제 후 현재 Shift 입력과 이동 제한에 맞춰 수평 속도 복구
    if (!IsActive() && ActiveMovement.IsValid())
    {
        UCharacterMovementComponent* Movement = ActiveMovement.Get();
        Movement->Velocity = Movement->Velocity.GetClampedToMaxSize2D(Movement->GetMaxSpeed());
        ActiveMovement.Reset();
    }
}


void UACGA_Mobility::CancelMobility()
{
    if (IsActive())
    {
        K2_CancelAbility();
    }
}


void UACGA_Mobility::OnMobilityFinished()
{
    if (IsActive())
    {
        K2_EndAbility();
    }
}


// =========================================================
// Directional Movement
// =========================================================

bool UACGA_Mobility::CanStartMobility_Implementation(ACharacter* Character) const
{
    const UCharacterMovementComponent* Movement = Character->GetCharacterMovement();

    // 몽타주와 이동 태스크가 동시에 캐릭터를 이동시키는 상황 방지
    return IsValid(Movement) && Movement->IsMovingOnGround() &&
        IsValid(MobilityMontage) && !MobilityMontage->HasRootMotion() &&
        MobilityMontage->GetPlayLength() > 0.0f &&
        FMath::IsFinite(MobilitySpeed) && MobilitySpeed > 0.0f &&
        FMath::IsFinite(MobilityDuration) && MobilityDuration >= 0.1f;
}


void UACGA_Mobility::StartMobility_Implementation(ACharacter* Character, FVector Direction)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Mobility.DirectionalMovement");

    UCharacterMovementComponent* Movement = Character->GetCharacterMovement();
    if (!IsValid(Movement) || !IsValid(MobilityMontage))
    {
        CancelMobility();
        return;
    }

    const float PlayRate = MobilityMontage->GetPlayLength() / MobilityDuration;
    UAbilityTask_PlayMontageAndWait* PoseTask =
        UAbilityTask_PlayMontageAndWait::CreatePlayMontageAndWaitProxy(this, NAME_None, MobilityMontage, PlayRate);
    PoseTask->OnInterrupted.AddDynamic(this, &UACGA_Mobility::CancelMobility);
    PoseTask->OnCancelled.AddDynamic(this, &UACGA_Mobility::CancelMobility);
    PoseTask->ReadyForActivation();

    // 몽타주 재생 실패 시 이동만 실행되는 상황 방지
    if (!IsActive())
    {
        return;
    }

    // 시작 시점에 걷기 속도를 고정하지 않고 종료 시점에 실제 이동 방식 확인
    ActiveMovement = Movement;
    UAbilityTask_ApplyRootMotionConstantForce* MotionTask =
        UAbilityTask_ApplyRootMotionConstantForce::ApplyRootMotionConstantForce(
            this,
            FName(TEXT("ACMobility")),
            Direction,
            MobilitySpeed,
            MobilityDuration,
            false,
            nullptr,
            ERootMotionFinishVelocityMode::MaintainLastRootMotionVelocity,
            FVector::ZeroVector,
            0.0f,
            true
        );

    MotionTask->OnFinish.AddDynamic(this, &UACGA_Mobility::OnMobilityFinished);
    MotionTask->ReadyForActivation();
}
