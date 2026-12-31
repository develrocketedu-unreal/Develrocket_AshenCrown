#pragma once

#include "CoreMinimal.h"
#include "Animation/AnimInstance.h"
#include "ACPlayerAnimInstance.generated.h"


// 직업별 애니메이션 블루프린트가 공유하는 이동 정보
UCLASS(Blueprintable)
class PROJECT_ASHENCROWN_API UACPlayerAnimInstance : public UAnimInstance
{
	GENERATED_BODY()

protected:
	virtual void NativeUpdateAnimation(float DeltaSeconds) override;

	// 지상 이동 블렌드에 사용하는 수평 속력
	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion")
	float GroundSpeed = 0.0f;

	// 점프 상승과 낙하를 구분하는 수직 속도
	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion")
	float VerticalSpeed = 0.0f;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion")
	bool bIsFalling = false;

	// 출발 시 선택할 보행 방식과 가속 후의 실제 달리기 구분
	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion")
	bool bSprintActive = false;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion")
	bool bIsSprinting = false;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion")
	bool bIsMoving = false;

	// Grounded에서 출발 또는 정지로 전환하는 한 프레임만 활성화
	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion")
	bool bStartMove = false;

	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion")
	bool bStopMove = false;

	// Shift와 이동 키를 함께 놓았을 때 달리기 정지 동작을 선택할 유예 시간
	UPROPERTY(BlueprintReadOnly, Transient, Category = "AC|Locomotion", meta = (Units = "s"))
	float RunMemory = 0.0f;
};
