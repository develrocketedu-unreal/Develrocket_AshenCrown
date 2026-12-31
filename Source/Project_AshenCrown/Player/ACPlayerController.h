#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "GameplayTagContainer.h"
#include "ACPlayerController.generated.h"

class UEnhancedInputComponent;
class UEnhancedInputLocalPlayerSubsystem;
class UInputAction;
class UInputMappingContext;


// 어빌리티 입력 액션과 Gameplay Tag 연결 정보
USTRUCT(BlueprintType)
struct PROJECT_ASHENCROWN_API FACAbilityInputBinding
{
	GENERATED_BODY()

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Input")
	TObjectPtr<UInputAction> InputAction = nullptr;

	// AbilitySet에 등록된 어빌리티 검색용 입력 태그
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Input", meta = (Categories = "Input"))
	FGameplayTag InputTag;
};


UCLASS()
class PROJECT_ASHENCROWN_API AACPlayerController
	: public APlayerController
{
	GENERATED_BODY()

public:
	// 걷기 액션이 지정되지 않은 캐릭터가 공유할 기본 Ctrl 입력
	const UInputAction* GetOrCreateDefaultWalkAction();

	// 캐릭터의 SprintAction이 비어 있을 때 이전 Input.Sprint 매핑 재사용
	const UInputAction* GetLegacySprintAction() const;

protected:
	// 로컬 플레이어의 공통 이동 및 전투 입력 매핑
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Input")
	TObjectPtr<UInputMappingContext> PlayerMappingContext;

	// 직업별 어빌리티가 공유하는 입력 액션과 태그 목록
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Input", meta = (TitleProperty = "InputTag"))
	TArray<FACAbilityInputBinding> AbilityInputBindings;

	// 로컬 플레이어의 입력 매핑 및 어빌리티 입력 연결
	virtual void SetupInputComponent() override;

	// 컨트롤러 종료 시 직접 등록한 입력 매핑 해제
	virtual void EndPlay(
		const EEndPlayReason::Type EndPlayReason
	) override;

private:
	// IMC_Player 원본을 변경하지 않고 로컬 플레이어당 한 번만 등록
	UPROPERTY(Transient)
	TObjectPtr<UInputAction> DefaultWalkAction;

	UPROPERTY(Transient)
	TObjectPtr<UInputMappingContext> DefaultWalkContext;

	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> WalkInputSubsystem;

	// 입력 액션의 시작 및 종료 이벤트 연결
	void BindAbilityInputs(
		UEnhancedInputComponent* Input
	);

	// 현재 조종 중인 캐릭터의 ASC에 입력 상태 전달
	void ForwardAbilityInput(
		FGameplayTag InputTag,
		bool bPressed
	);

	// 입력 시스템 재초기화에 따른 중복 바인딩 방지
	TWeakObjectPtr<UEnhancedInputComponent> BoundInputComponent;

	// 직접 등록한 매핑 컨텍스트의 해제 대상 추적
	TWeakObjectPtr<UEnhancedInputLocalPlayerSubsystem> RegisteredInputSubsystem;
};
