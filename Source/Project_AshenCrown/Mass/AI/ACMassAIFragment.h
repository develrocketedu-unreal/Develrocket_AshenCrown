#pragma once

#include "CoreMinimal.h"
#include "Mass/EntityElementTypes.h"
#include "Mass/EntityHandle.h"
#include "ACMassAIFragment.generated.h"

UENUM(BlueprintType)
enum class EACUnitState : uint8
{
	March,
	Chase,
	Attack,
	Dead
};

/** 서버와 독립 실행 월드에서 엔티티마다 관리하는 현재 행동 상태와 교전 정보 */
USTRUCT()
struct PROJECT_ASHENCROWN_API FACMassAIFragment : public FMassFragment
{
	GENERATED_BODY()

	UPROPERTY()
	EACUnitState UnitState = EACUnitState::March;

	UPROPERTY()
	bool bAttackPending = false;

	UPROPERTY()
	FMassEntityHandle Target;

	/** 월드 시간(초) 기준의 탐색, 공격 및 타격 예정 시각 */
	UPROPERTY()
	double NextSearchTime = 0.0;

	UPROPERTY()
	double NextAttackTime = 0.0;

	UPROPERTY()
	double HitTime = 0.0;
};
