#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "GameplayTagContainer.h"
#include "Templates/SubclassOf.h"
#include "AbilitySystem/Abilities/ACGameplayAbility.h"
#include "ACAbilitySet.generated.h"


// =========================================================
// Ability Set Entry
// =========================================================

USTRUCT(BlueprintType)
struct PROJECT_ASHENCROWN_API FACAbilitySetEntry
{
	GENERATED_BODY()

	// 캐릭터에게 부여할 어빌리티 클래스
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability")
	TSubclassOf<UACGameplayAbility> Ability;

	// 어빌리티 부여 시 적용할 초기 레벨
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability", meta = (ClampMin = "1"))
	int32 AbilityLevel = 1;

	// ASC에서 어빌리티 검색에 사용할 입력 태그
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability", meta = (Categories = "Input"))
	FGameplayTag InputTag;
};


// =========================================================
// Ability Set
// =========================================================

UCLASS(BlueprintType)
class PROJECT_ASHENCROWN_API UACAbilitySet : public UDataAsset
{
	GENERATED_BODY()

public:
	// =========================================================
	// Granted Abilities
	// =========================================================

	// 캐릭터에게 부여할 어빌리티 목록
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Ability Set", meta = (TitleProperty = "InputTag"))
	TArray<FACAbilitySetEntry> GrantedAbilities;
};