#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerState.h"
#include "AbilitySystemInterface.h"
#include "ACPlayerState.generated.h"

class ACharacter;
class UACAbilitySystemComponent;
class UACAttributeSet;
class UACCharacterDefinition;

UCLASS()
class PROJECT_ASHENCROWN_API AACPlayerState
	: public APlayerState, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	AACPlayerState(const FObjectInitializer& ObjectInitializer);

	// GAS 소유 및 조회
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	UACAbilitySystemComponent* GetACAbilitySystemComponent() const { return ASC.Get(); }
	const UACAttributeSet* GetACAttributeSet() const { return Attributes.Get(); }

	// 캐릭터 연결 및 해제
	bool BindAvatar(ACharacter* NewAvatar);
	void UnbindAvatar(ACharacter* OldAvatar);
	void ResetAbilityInput();

	// 서버 전용 초기 능력치 및 기술 부여
	bool InitializeCharacterData(UACCharacterDefinition* Definition);

private:
	UPROPERTY(VisibleAnywhere, Category = "GAS")
	TObjectPtr<UACAbilitySystemComponent> ASC;

	UPROPERTY()
	TObjectPtr<UACAttributeSet> Attributes;

	TWeakObjectPtr<ACharacter> BoundAvatar;

	// 동일 PlayerState에서 최초로 적용한 직업 유지
	UPROPERTY(Transient)
	TObjectPtr<UACCharacterDefinition> AppliedDefinition;

	bool bInitializing = false;
};