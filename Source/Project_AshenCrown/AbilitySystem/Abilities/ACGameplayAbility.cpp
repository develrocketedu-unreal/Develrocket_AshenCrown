#include "AbilitySystem/Abilities/ACGameplayAbility.h"

#include "Abilities/GameplayAbilityTypes.h"
#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "GameFramework/Character.h"


// =========================================================
// Constructor
// =========================================================

UACGameplayAbility::UACGameplayAbility(
	const FObjectInitializer& ObjectInitializer
)
	: Super(ObjectInitializer)
{
	// ASC에서 재입력과 해제를 같은 어빌리티 인스턴스에 전달한다.
	InstancingPolicy = EGameplayAbilityInstancingPolicy::InstancedPerActor;
	bRetriggerInstancedAbility = false;

	// 소유 클라이언트에서 예측 실행하고 서버에서 검증한다.
	NetExecutionPolicy = EGameplayAbilityNetExecutionPolicy::LocalPredicted;
	ReplicationPolicy = EGameplayAbilityReplicationPolicy::ReplicateNo;

	// 입력 동기화는 AbilityTask의 Generic Replicated Event를 사용한다.
	bReplicateInputDirectly = false;

	// 다운 또는 사망 상태에서는 새로운 행동을 시작할 수 없다.
	ActivationBlockedTags.AddTag(ACGameplayTags::State_Downed);
	ActivationBlockedTags.AddTag(ACGameplayTags::State_Dead);
}


// =========================================================
// Character
// =========================================================

ACharacter* UACGameplayAbility::GetAvatarCharacter() const
{
	if (!IsInstantiated())
	{
		return nullptr;
	}

	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	if (!ActorInfo)
	{
		return nullptr;
	}

	return Cast<ACharacter>(ActorInfo->AvatarActor.Get());
}


// =========================================================
// Ability System
// =========================================================

UACAbilitySystemComponent* UACGameplayAbility::GetACAbilitySystemComponent() const
{
	if (!IsInstantiated())
	{
		return nullptr;
	}

	const FGameplayAbilityActorInfo* ActorInfo = GetCurrentActorInfo();
	if (!ActorInfo)
	{
		return nullptr;
	}

	return Cast<UACAbilitySystemComponent>(ActorInfo->AbilitySystemComponent.Get());
}
