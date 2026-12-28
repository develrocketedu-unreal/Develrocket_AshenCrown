#pragma once

#include "CoreMinimal.h"
#include "AIController.h"
#include "GameFramework/Pawn.h"
#include "TimerManager.h"
#include "ACUnitController.generated.h"

class AACUnitPawn;

UCLASS()
class PROJECT_ASHENCROWN_API AACUnitController : public AAIController
{
	GENERATED_BODY()

protected:
	// 유닛 제어 시작 시 행동 트리 실행 및 타겟 탐색 타이머 등록
	virtual void OnPossess(APawn* InPawn) override;
	// 제어 해제 시 탐색 타이머와 이동 요청, 타겟 정리
	virtual void OnUnPossess() override;

private:
	// 기존 타겟의 유효성 확인 및 필요 시 재탐색
	void UpdateTarget();
	// XY 평면에서 가장 가까운 적대 Pawn 탐색
	APawn* FindNearestTarget(const AACUnitPawn* Unit) const;

	// 타겟 검사 타이머 해제용 핸들
	FTimerHandle TargetSearchTimerHandle;

	// 타겟 유효성 검사 주기(초)
	UPROPERTY(EditDefaultsOnly, Category = "AC|AI", meta = (ClampMin = "0.05"))
	float TargetSearchInterval = 0.5f;
};