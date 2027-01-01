#pragma once

#include "CoreMinimal.h"
#include "Abilities/GameplayAbility.h"
#include "ACGameplayAbility.generated.h"


class ACharacter;
class UACAbilitySystemComponent;


UCLASS(Abstract, Blueprintable)
class PROJECT_ASHENCROWN_API UACGameplayAbility
	: public UGameplayAbility
{
	GENERATED_BODY()

public:
	// =========================================================
	// Constructor
	// =========================================================

	UACGameplayAbility(
		const FObjectInitializer& ObjectInitializer = FObjectInitializer::Get()
	);

	// 입력 순간의 정보가 필요한 기술만 활성화 요청에 이벤트 데이터 포함
	virtual bool BuildInputEventData(const AActor* Avatar, FGameplayEventData& OutData) const { return false; }


	// =========================================================
	// Character
	// =========================================================

	/** 현재 어빌리티를 실행하는 캐릭터 반환 */
	UFUNCTION(BlueprintPure, Category = "AC|Ability|Character")
	ACharacter* GetAvatarCharacter() const;


	// =========================================================
	// Ability System
	// =========================================================

	/** 현재 어빌리티를 소유한 ASC 반환 */
	UFUNCTION(BlueprintPure, Category = "AC|Ability|Ability System")
	UACAbilitySystemComponent* GetACAbilitySystemComponent() const;
};
