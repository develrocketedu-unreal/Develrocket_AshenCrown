#pragma once

#include "MassEntityQuery.h"
#include "MassObserverProcessor.h"
#include "ACMassReplicationRemovalObserver.generated.h"

/** 마지막 개체가 사라지면 다음 복제 단계가 실행되지 않을 수 있어 파괴 시점에 연결별 상태를 정리한다. */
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
