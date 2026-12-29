#pragma once

#include "MassEntityQuery.h"
#include "MassObserverProcessor.h"
#include "ACMassReplicationRemovalObserver.generated.h"

/** 마지막 개체 파괴 후 복제 단계가 생략돼도 연결별 상태를 정리하는 파괴 관찰자 */
UCLASS()
class UACMassReplicationRemovalObserver : public UMassObserverProcessor
{
	GENERATED_BODY()

public:
	UACMassReplicationRemovalObserver();

private:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

	FMassEntityQuery Query;
};
