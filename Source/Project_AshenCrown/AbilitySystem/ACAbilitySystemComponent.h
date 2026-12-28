#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemComponent.h"
#include "GameplayTagContainer.h"
#include "ACAbilitySystemComponent.generated.h"


UCLASS()
class PROJECT_ASHENCROWN_API UACAbilitySystemComponent
	: public UAbilitySystemComponent
{
	GENERATED_BODY()

public:
	// =========================================================
	// Ability Input
	// =========================================================

	/** 어빌리티 입력 시작 */
	UFUNCTION(BlueprintCallable, Category = "AbilitySystem|Input")
	void AbilityInputTagPressed(FGameplayTag InputTag);

	/** 어빌리티 입력 종료 */
	UFUNCTION(BlueprintCallable, Category = "AbilitySystem|Input")
	void AbilityInputTagReleased(FGameplayTag InputTag);


private:
	// =========================================================
	// Ability Input Handling
	// =========================================================

	/** 입력 태그에 해당하는 어빌리티 검색 및 처리 */
	void HandleAbilityInputTag(
		FGameplayTag InputTag,
		bool bPressed
	);

	/** 활성화된 어빌리티에 입력 이벤트 전달 */
	void NotifyActiveAbilityInput(
		FGameplayAbilitySpec& AbilitySpec,
		bool bPressed
	);
};