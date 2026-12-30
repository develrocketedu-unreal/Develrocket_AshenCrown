#include "Player/Movement/ACPlayerMovementComponent.h"

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Player/ACPlayerCharacter.h"


float UACPlayerMovementComponent::GetMaxSpeed() const
{
	const float BaseSpeed = Super::GetMaxSpeed();

	// 수영, 비행 및 커스텀 이동 모드의 기본 속도 정책 유지
	if (!IsMovingOnGround() && !IsFalling())
	{
		return BaseSpeed;
	}

	const AACPlayerCharacter* Character = Cast<AACPlayerCharacter>(GetCharacterOwner());
	const UACAbilitySystemComponent* ASC =
		IsValid(Character) ? Character->GetACAbilitySystemComponent() : nullptr;

	if (!IsValid(ASC))
	{
		return BaseSpeed;
	}

	if (ASC->HasMatchingGameplayTag(ACGameplayTags::State_Downed) ||
		ASC->HasMatchingGameplayTag(ACGameplayTags::State_Dead))
	{
		return 0.0f;
	}

	// 달리기 종료 시 기본값을 다시 쓰지 않고 현재 이동 모드의 속도로 복귀
	if (!IsCrouching() && ASC->HasMatchingGameplayTag(ACGameplayTags::State_Sprinting))
	{
		return SprintSpeed;
	}

	return BaseSpeed;
}