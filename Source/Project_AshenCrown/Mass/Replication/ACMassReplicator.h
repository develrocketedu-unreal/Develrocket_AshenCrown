#pragma once

#include "MassReplicationProcessor.h"
#include "ACMassReplicator.generated.h"

/** 서버가 확정한 Mass Transform을 접속자별로 읽는다. 이동 알고리즘과 경로 데이터에는 의존하지 않는다. */
UCLASS()
class UACMassReplicator : public UMassReplicatorBase
{
	GENERATED_BODY()

public:
	// 이 쿼리는 위치를 읽기만 한다. 좌표를 쓰는 시점은 이동 담당 코드에서 결정한다.
	virtual void AddRequirements(FMassEntityQuery& EntityQuery) override;
	virtual void ProcessClientReplication(FMassExecutionContext& Context, FMassReplicationContext& ReplicationContext) override;
};
