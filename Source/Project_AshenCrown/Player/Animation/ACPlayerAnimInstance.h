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
};