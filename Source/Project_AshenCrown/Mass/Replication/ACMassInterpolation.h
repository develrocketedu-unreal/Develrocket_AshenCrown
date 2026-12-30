#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ACMassInterpolation.generated.h"

/** 다음 서버 표본까지의 표시 구간. 월드별로 실제 이동 중인 원격 개체만 보관 */
struct FACMassPoseBlend
{
	FVector Target = FVector::ZeroVector;
	FQuat Rotation = FQuat::Identity;
	float Remaining = 0.f;

	/** 현재 표시 위치에서 남은 시간에 비례하여 이동, 마지막 프레임에 정확한 목표 도달 */
	bool Advance(FTransform& Transform, float DeltaSeconds);
};

/** 첫 생성과 순간 이동은 즉시 적용하고 원격 클라이언트의 일반 이동만 표시 전에 보간 */
UCLASS()
class UACMassInterpolationProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UACMassInterpolationProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& Manager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};
