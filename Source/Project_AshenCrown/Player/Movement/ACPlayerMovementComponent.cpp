#include "Player/Movement/ACPlayerMovementComponent.h"

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Attributes/ACAttributeSet.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "Player/ACPlayerCharacter.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"


namespace
{
	// Ctrl과 Shift를 독립적으로 저장해 입력이 바뀐 프레임의 이동 병합 방지
	class FACSavedMove : public FSavedMove_Character
	{
	public:
		virtual void Clear() override
		{
			FSavedMove_Character::Clear();
			bSavedWantsToSprint = false;
			bSavedWantsToWalk = false;
		}

		virtual void SetMoveFor(
			ACharacter* Character,
			float InDeltaTime,
			const FVector& NewAcceleration,
			FNetworkPredictionData_Client_Character& ClientData
		) override
		{
			FSavedMove_Character::SetMoveFor(Character, InDeltaTime, NewAcceleration, ClientData);
			const auto* Movement = CastChecked<UACPlayerMovementComponent>(Character->GetCharacterMovement());
			bSavedWantsToSprint = Movement->WantsToSprint();
			bSavedWantsToWalk = Movement->WantsToWalk();
		}

		virtual uint8 GetCompressedFlags() const override
		{
			return FSavedMove_Character::GetCompressedFlags()
				| (bSavedWantsToSprint ? FLAG_Custom_0 : 0)
				| (bSavedWantsToWalk ? FLAG_Custom_1 : 0);
		}

	private:
		bool bSavedWantsToSprint = false;
		bool bSavedWantsToWalk = false;
	};

	class FACClientPredictionData : public FNetworkPredictionData_Client_Character
	{
	public:
		using FNetworkPredictionData_Client_Character::FNetworkPredictionData_Client_Character;

		virtual FSavedMovePtr AllocateNewMove() override
		{
			return MakeShared<FACSavedMove>();
		}
	};
}


UACPlayerMovementComponent::UACPlayerMovementComponent(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	SetIsReplicatedByDefault(true);
}


void UACPlayerMovementComponent::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);

	// 소유 클라이언트는 로컬 입력과 SavedMove를 사용하므로 서버 값으로 덮어쓰지 않음
	DOREPLIFETIME_CONDITION(UACPlayerMovementComponent, bWantsToSprint, COND_SimulatedOnly);
	DOREPLIFETIME_CONDITION(UACPlayerMovementComponent, bWantsToWalk, COND_SimulatedOnly);
	DOREPLIFETIME(UACPlayerMovementComponent, bSprintExhausted);
}


UACAbilitySystemComponent* UACPlayerMovementComponent::GetPlayerASC() const
{
	const AACPlayerCharacter* Character = Cast<AACPlayerCharacter>(GetCharacterOwner());
	return IsValid(Character) ? Character->GetACAbilitySystemComponent() : nullptr;
}


void UACPlayerMovementComponent::SetWantsToWalk(bool bNewWantsToWalk)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Walk.Input");

	bWantsToWalk = bNewWantsToWalk;
	if (bWantsToWalk)
	{
		SetSprintTagOwner(nullptr);
	}
}


void UACPlayerMovementComponent::SetWantsToSprint(bool bNewWantsToSprint)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Sprint.Input");

	// 해제 시 즉시 태그 회수, 시작 시에는 이동 후 실제 가속을 확인하고 부여
	bWantsToSprint = bNewWantsToSprint;
	if (!bWantsToSprint)
	{
		SetSprintTagOwner(nullptr);
	}
}


void UACPlayerMovementComponent::ResetGaitInput()
{
	SetWantsToWalk(false);
	SetWantsToSprint(false);

	// 이전 플레이어의 회복 대기 시간과 소진 상태 정리
	RecoveryDelayRemaining = 0.0f;
	if (CharacterOwner && CharacterOwner->HasAuthority())
	{
		bSprintExhausted = false;
	}
}


// 속도 제한과 애니메이션이 동일한 조건으로 이동 방식을 선택
UACPlayerMovementComponent::EGroundGait UACPlayerMovementComponent::GetGroundGait() const
{
	const UACAbilitySystemComponent* ASC = GetPlayerASC();
	if (!IsValid(ASC))
	{
		return EGroundGait::Walk;
	}

	if (ASC->HasMatchingGameplayTag(ACGameplayTags::State_Downed) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Dead))
	{
		return EGroundGait::Blocked;
	}

	if (!IsMovingOnGround() || IsCrouching() || bWantsToWalk)
	{
		return EGroundGait::Walk;
	}

	// 일시적인 이동 제한을 Shift 입력보다 우선 적용
	if (ASC->HasMatchingGameplayTag(ACGameplayTags::State_UsingMobility) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Guarding) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Parrying) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Aiming))
	{
		return EGroundGait::Walk;
	}

	// 전력질주를 지원하는 직업도 소진 중에는 기본 달리기 유지
	const AACPlayerCharacter* Player = Cast<AACPlayerCharacter>(GetCharacterOwner());
	if (bWantsToSprint && !bSprintExhausted && IsValid(Player) && Player->SupportsSprint())
	{
		return EGroundGait::Sprint;
	}

	return EGroundGait::Run;
}


bool UACPlayerMovementComponent::IsRunActive() const
{
	const EGroundGait Gait = GetGroundGait();
	return Gait == EGroundGait::Run || Gait == EGroundGait::Sprint;
}


// 기본 달리기 속도를 넘기 전에는 Shift를 눌러도 전력질주 태그 부여 보류
bool UACPlayerMovementComponent::IsSprinting() const
{
	return Velocity.SizeSquared2D() > FMath::Square(RunSpeed) && GetGroundGait() == EGroundGait::Sprint;
}


float UACPlayerMovementComponent::GetMaxSpeed() const
{
	// 수영, 비행 및 커스텀 이동 모드의 기본 속도 정책 유지
	if (!IsMovingOnGround() && !IsFalling())
	{
		return Super::GetMaxSpeed();
	}

	switch (GetGroundGait())
	{
	case EGroundGait::Blocked:
		return 0.0f;
	case EGroundGait::Run:
		return RunSpeed;
	case EGroundGait::Sprint:
		return FMath::Max(RunSpeed, SprintSpeed);
	default:
		return Super::GetMaxSpeed();
	}
}


void UACPlayerMovementComponent::TickComponent(float DeltaTime, ELevelTick TickType, FActorComponentTickFunction* ThisTickFunction)
{
	Super::TickComponent(DeltaTime, TickType, ThisTickFunction);

	// 한 프레임에 이동 패킷이 여러 개 도착해도 서버 시간 기준으로 한 번만 계산
	if (IsValid(CharacterOwner) && CharacterOwner->HasAuthority() && DeltaTime > 0.0f)
	{
		UpdateSprintStamina(DeltaTime);
	}
}


void UACPlayerMovementComponent::UpdateSprintStamina(float DeltaSeconds)
{
	// 전력질주가 없는 직업의 마나는 소모와 회복 모두 제외
	const AACPlayerCharacter* Player = Cast<AACPlayerCharacter>(CharacterOwner);
	if (!IsValid(Player) || !Player->SupportsSprint())
	{
		return;
	}

	UACAbilitySystemComponent* ASC = Player->GetACAbilitySystemComponent();
	const UACAttributeSet* Stats = Player->GetACAttributeSet();
	if (!IsValid(ASC) || !IsValid(Stats) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Downed) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Dead))
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Sprint.Stamina");

	// Shift를 눌러도 실제 전력질주 속도에 도달한 시간만 소모
	const float Current = Stats->GetResource();
	float Change = 0.0f;
	if (Current > 0.0f && IsSprinting())
	{
		RecoveryDelayRemaining = StaminaRegenDelay;
		Change = -FMath::Min(Current, SprintCostPerSecond * DeltaSeconds);
	}
	else
	{
		// 회복 대기가 끝나는 프레임은 남은 시간만 회복에 반영
		const float RecoveryTime = FMath::Max(0.0f, DeltaSeconds - RecoveryDelayRemaining);
		RecoveryDelayRemaining = FMath::Max(0.0f, RecoveryDelayRemaining - DeltaSeconds);
		Change = FMath::Min(Stats->GetMaxResource() - Current, StaminaRegenPerSecond * RecoveryTime);
	}

	if (Change != 0.0f)
	{
		ASC->ApplyModToAttribute(UACAttributeSet::GetResourceAttribute(), EGameplayModOp::Additive, Change);
	}

	// 소진 직후 자동 재질주 방지를 위해 최소 회복량과 Shift 해제를 함께 확인
	if (Current <= 0.0f || Stats->GetResource() <= 0.0f)
	{
		bSprintExhausted = true;
		SetSprintTagOwner(nullptr);
	}
	else if (!bWantsToSprint && Stats->GetResource() >= Stats->GetMaxResource() * SprintResumeRatio)
	{
		bSprintExhausted = false;
	}
}


void UACPlayerMovementComponent::SetSprintTagOwner(UACAbilitySystemComponent* NewOwner)
{
	UACAbilitySystemComponent* PreviousOwner = SprintTagOwner.Get();
	if (PreviousOwner == NewOwner)
	{
		return;
	}

	TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Sprint.UpdateTag");

	// 소유 클라이언트는 이동 결과로 직접 예측하고 서버는 다른 플레이어에게만 전파
	const EGameplayTagReplicationState Replication = GetOwner()->HasAuthority()
		? EGameplayTagReplicationState::SimulatedTagOnly
		: EGameplayTagReplicationState::None;

	SprintTagOwner = NewOwner;
	if (PreviousOwner)
	{
		PreviousOwner->RemoveLooseGameplayTag(ACGameplayTags::State_Sprinting, 1, Replication);
	}
	if (NewOwner)
	{
		NewOwner->AddLooseGameplayTag(ACGameplayTags::State_Sprinting, 1, Replication);
	}
}


void UACPlayerMovementComponent::OnMovementUpdated(
	float DeltaSeconds,
	const FVector& OldLocation,
	const FVector& OldVelocity
)
{
	Super::OnMovementUpdated(DeltaSeconds, OldLocation, OldVelocity);

	// 원격 캐릭터와 위치 보정 중 재생되는 과거 이동은 태그 변경 대상에서 제외
	if (!CharacterOwner || CharacterOwner->GetLocalRole() == ROLE_SimulatedProxy || CharacterOwner->bClientUpdating)
	{
		return;
	}

	SetSprintTagOwner(IsSprinting() ? GetPlayerASC() : nullptr);
}


void UACPlayerMovementComponent::OnMovementModeChanged(
	EMovementMode PreviousMovementMode,
	uint8 PreviousCustomMode
)
{
	Super::OnMovementModeChanged(PreviousMovementMode, PreviousCustomMode);

	// 이동 비활성화 시 다음 이동 갱신이 없는 경우에도 태그 회수
	if (!IsMovingOnGround() && CharacterOwner && !CharacterOwner->bClientUpdating)
	{
		SetSprintTagOwner(nullptr);
	}
}


void UACPlayerMovementComponent::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	SetSprintTagOwner(nullptr);
	Super::EndPlay(EndPlayReason);
}


FNetworkPredictionData_Client* UACPlayerMovementComponent::GetPredictionData_Client() const
{
	if (!ClientPredictionData)
	{
		auto* MutableThis = const_cast<UACPlayerMovementComponent*>(this);
		MutableThis->ClientPredictionData = new FACClientPredictionData(*this);
	}

	return ClientPredictionData;
}


// 서버 이동 처리와 소유 클라이언트의 저장된 이동 재생에 동일한 입력 복원
void UACPlayerMovementComponent::UpdateFromCompressedFlags(uint8 Flags)
{
	Super::UpdateFromCompressedFlags(Flags);
	bWantsToSprint = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0;
	bWantsToWalk = (Flags & FSavedMove_Character::FLAG_Custom_1) != 0;
}


bool UACPlayerMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
	// 마지막 재생 프레임 이후에 발생한 입력 또는 해제 보존
	const bool bCurrentSprint = bWantsToSprint;
	const bool bCurrentWalk = bWantsToWalk;
	const bool bReplayed = Super::ClientUpdatePositionAfterServerUpdate();
	bWantsToSprint = bCurrentSprint;
	bWantsToWalk = bCurrentWalk;
	return bReplayed;
}
