#include "Player/Movement/ACPlayerMovementComponent.h"

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Net/UnrealNetwork.h"
#include "Player/ACPlayerCharacter.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"


namespace
{
	// 기본 SavedMove가 압축 플래그를 비교하므로 Shift 전후의 이동은 병합되지 않음
	class FACSavedMove : public FSavedMove_Character
	{
	public:
		virtual void Clear() override
		{
			FSavedMove_Character::Clear();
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
			bSavedWantsToWalk = Movement->WantsToWalk();
		}

		virtual uint8 GetCompressedFlags() const override
		{
			return FSavedMove_Character::GetCompressedFlags() | (bSavedWantsToWalk ? FLAG_Custom_0 : 0);
		}

	private:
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
	DOREPLIFETIME_CONDITION(UACPlayerMovementComponent, bWantsToWalk, COND_SimulatedOnly);
}


UACAbilitySystemComponent* UACPlayerMovementComponent::GetPlayerASC() const
{
	const AACPlayerCharacter* Character = Cast<AACPlayerCharacter>(GetCharacterOwner());
	return IsValid(Character) ? Character->GetACAbilitySystemComponent() : nullptr;
}


void UACPlayerMovementComponent::SetWantsToWalk(bool bNewWantsToWalk)
{
	TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.Player.Walk.Input");

	// 걷기 시작 시 즉시 태그 회수, 해제 후에는 실제 가속을 확인하고 재부여
	bWantsToWalk = bNewWantsToWalk;
	if (bWantsToWalk)
	{
		SetSprintTagOwner(nullptr);
	}
}


void UACPlayerMovementComponent::ResetGaitInput()
{
	bWantsToWalk = false;
	SetSprintTagOwner(nullptr);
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

	if (!IsMovingOnGround() || IsCrouching())
	{
		return EGroundGait::Walk;
	}

	// 출발 모션은 가속 후에 부여되는 State.Sprinting보다 먼저 결정
	if (bWantsToWalk || ASC->HasMatchingGameplayTag(ACGameplayTags::State_Sliding) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Guarding) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Parrying) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Aiming))
	{
		return EGroundGait::Walk;
	}

	return EGroundGait::Sprint;
}


bool UACPlayerMovementComponent::IsSprintActive() const
{
	return GetGroundGait() == EGroundGait::Sprint;
}


// 제자리, 벽에 막힌 상태, 공중 및 회피 동작은 실제 달리기에서 제외
bool UACPlayerMovementComponent::IsSprinting() const
{
	return Velocity.SizeSquared2D() > FMath::Square(MaxWalkSpeed) && IsSprintActive();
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
	case EGroundGait::Sprint:
		return SprintSpeed;
	default:
		return Super::GetMaxSpeed();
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
	bWantsToWalk = (Flags & FSavedMove_Character::FLAG_Custom_0) != 0;
}


bool UACPlayerMovementComponent::ClientUpdatePositionAfterServerUpdate()
{
	// 마지막 재생 프레임 이후에 발생한 입력 또는 해제 보존
	const bool bCurrentInput = bWantsToWalk;
	const bool bReplayed = Super::ClientUpdatePositionAfterServerUpdate();
	bWantsToWalk = bCurrentInput;
	return bReplayed;
}
