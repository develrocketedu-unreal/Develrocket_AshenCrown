#pragma once

#include "CoreMinimal.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "ACPlayerMovementComponent.generated.h"


// 플레이어의 이동 모드와 GAS 상태에 따른 속도 제한
UCLASS()
class PROJECT_ASHENCROWN_API UACPlayerMovementComponent : public UCharacterMovementComponent
{
	GENERATED_BODY()

public:
	virtual float GetMaxSpeed() const override;

protected:
	// 기본 걷기 속도는 CharacterMovement의 MaxWalkSpeed 사용
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "AC|Locomotion", meta = (ClampMin = "0.0", Units = "cm/s"))
	float SprintSpeed = 425.0f;
};