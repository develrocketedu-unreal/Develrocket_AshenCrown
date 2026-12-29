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

	virtual void SetupPlayerInputComponent(UInputComponent* PlayerInputComponent) override;

private:
	// 카메라 기준 이동 및 마우스 시점 회전
	void Move(const FInputActionValue& Value);
	void MouseLook(const FInputActionValue& Value);
};