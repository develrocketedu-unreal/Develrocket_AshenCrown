#pragma once

#include "MassReplicationProcessor.h"
#include "ACMassReplicator.generated.h"

/** 이동 경로와 별개로 서버의 최종 위치·방향·동작을 접속자별로 복제하는 클래스 */
UCLASS()
class UACMassReplicator : public UMassReplicatorBase
{
	GENERATED_BODY()

public:
	// 이동 처리에서 확정한 좌표를 읽기 전용으로 조회하는 쿼리 구성
	virtual void AddRequirements(FMassEntityQuery& EntityQuery) override;
	virtual void ProcessClientReplication(FMassExecutionContext& Context, FMassReplicationContext& ReplicationContext) override;
};
