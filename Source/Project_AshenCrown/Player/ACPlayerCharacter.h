#pragma once

#include "CoreMinimal.h"
#include "Character/ACCharacterBase.h"
#include "ACPlayerCharacter.generated.h"

class UCameraComponent;
class UInputAction;
class USpringArmComponent;
struct FInputActionValue;

UCLASS()
class PROJECT_ASHENCROWN_API AACPlayerCharacter
	: public AACCharacterBase
{
	GENERATED_BODY()

public:
	AACPlayerCharacter(const FObjectInitializer& ObjectInitializer);

protected:
	// 직업별 캐릭터가 공유하는 3인칭 카메라
	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AC|Camera")
	TObjectPtr<USpringArmComponent> CameraBoom;

	UPROPERTY(VisibleAnywhere, BlueprintReadOnly, Category = "AC|Camera")
	TObjectPtr<UCameraComponent> FollowCamera;

	// PlayerController가 등록한 매핑 컨텍스트의 이동 및 시점 입력
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Input")
	TObjectPtr<UInputAction> MoveAction;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Input")
	TObjectPtr<UInputAction> MouseLookAction;

	// 일반 점프는 캐릭터 이동 컴포넌트의 점프 입력 사용
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Input")
	TObjectPtr<UInputAction> JumpAction;

	// 기본 이동은 달리기, 입력을 유지하는 동안만 걷기
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Input")
	TObjectPtr<UInputAction> WalkAction;

	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

	virtual bool CanJumpInternal_Implementation() const override;

	virtual void OnPlayerStateChanged(
		APlayerState* NewPlayerState,
		APlayerState* OldPlayerState
	) override;

private:
	// 직접 이동과 점프에 공통으로 적용할 상태 제한
	bool IsLocomotionInputBlocked() const;

	// 카메라 기준 이동 및 마우스 시점 회전
	void Move(const FInputActionValue& Value);
	void MouseLook(const FInputActionValue& Value);

	// 키 해제와 트리거 취소에 동일한 종료 처리 적용
	void StartWalk();
	void StopWalk();
};
