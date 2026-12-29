#pragma once

#include "CoreMinimal.h"
#include "MassEntityQuery.h"
#include "MassProcessor.h"
#include "ACMassAnimationProcessor.generated.h"

/** 서버와 독립 실행 월드에서 수평 이동량을 바탕으로 대기·걷기·달리기를 판정하는 프로세서 */
UCLASS()
class PROJECT_ASHENCROWN_API UACMassLocomotionProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UACMassLocomotionProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
};

/** 렌더링 월드에서 엔티티별 동작 ID와 재생 비율을 ISM에 전달하는 프로세서 */
UCLASS()
class PROJECT_ASHENCROWN_API UACMassAnimationProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UACMassAnimationProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
	// 매 프레임 메모리 재할당을 줄이기 위한 동작 ID·재생 비율 전송 버퍼
	TArray<float> PlaybackBuffer;
#if !UE_BUILD_SHIPPING
	double NextLogSeconds = 0.;
#endif
};
