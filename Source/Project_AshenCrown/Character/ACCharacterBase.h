#pragma once

#include "CoreMinimal.h"
#include "AbilitySystemInterface.h"
#include "GameFramework/Character.h"
#include "ACCharacterBase.generated.h"

class AACPlayerState;
class UACAbilitySystemComponent;
class UACAttributeSet;
class UACCharacterDefinition;

UCLASS()
class PROJECT_ASHENCROWN_API AACCharacterBase
	: public ACharacter, public IAbilitySystemInterface
{
	GENERATED_BODY()

public:
	AACCharacterBase(const FObjectInitializer& ObjectInitializer);

	// PlayerState가 소유한 GAS 조회
	virtual UAbilitySystemComponent* GetAbilitySystemComponent() const override;
	UACAbilitySystemComponent* GetACAbilitySystemComponent() const;
	const UACAttributeSet* GetACAttributeSet() const;

protected:
	// 직업별 캐릭터 블루프린트에서 지정하는 캐릭터 정의 데이터
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Character")
	TObjectPtr<UACCharacterDefinition> CharacterDefinition;

	// 캐릭터 정의 데이터 기반 외형 초기화
	virtual void PostInitializeComponents() override;

	// 서버 빙의 및 클라이언트 복제에 따른 GAS 연결 관리
	virtual void OnPlayerStateChanged(
		APlayerState* NewPlayerState,
		APlayerState* OldPlayerState
	) override;

	// 소유 클라이언트의 GAS 정보 갱신
	virtual void PawnClientRestart() override;

	// 캐릭터 종료 시 GAS 연결 정리
	virtual void EndPlay(
		const EEndPlayReason::Type EndPlayReason
	) override;

private:
	void UnbindAbilitySystem();

	// PlayerState 교체 및 빙의 해제 시 기존 연결 추적
	TWeakObjectPtr<AACPlayerState> BoundPlayerState;
};