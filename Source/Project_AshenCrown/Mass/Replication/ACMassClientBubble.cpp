#include "ACMassClientBubble.h"

#include "Net/UnrealNetwork.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

#if UE_REPLICATION_COMPILE_CLIENT_CODE
#if !UE_BUILD_SHIPPING
void FACMassClientBubbleHandler::TraceReceived(const TCHAR* Event, TConstArrayView<int32> Indices) const
{
	const uint32 TraceID = AC::Mass::Debug::GetTraceID();
	if (!TraceID)
	{
		return;
	}

	// 전체 배열 대신 이번에 수신한 항목만 확인한다. 수신 이벤트와 실제 엔티티 상태는 Dump로 대조한다.
	for (const int32 Index : Indices)
	{
		const FACMassReplicatedAgent& Agent = (*Agents)[Index].Agent;
		if (Agent.GetNetID().GetValue() == TraceID)
		{
			AC::Mass::Debug::LogAgent(GetWorld(), Event, Agent);
		}
	}
}

void FACMassClientBubbleHandler::PreReplicatedRemove(TArrayView<int32> RemovedIndices, int32 FinalSize)
{
	// 엔진이 배열을 재배치하기 전에 ID를 읽고 제거 처리는 기본 구현에 맡긴다.
	TraceReceived(TEXT("ClientRemove"), RemovedIndices);
	TClientBubbleHandlerBase<FACMassAgentItem>::PreReplicatedRemove(RemovedIndices, FinalSize);
}
#endif

void FACMassClientBubbleHandler::PostReplicatedAdd(TArrayView<int32> AddedIndices, int32 FinalSize)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_ClientAdd);
#if !UE_BUILD_SHIPPING
	TraceReceived(TEXT("ClientAdd"), AddedIndices);
#endif
	// 엔진이 ID를 확인하고 템플릿별로 생성한다. 재진입 시 이미 유효한 엔티티라면 ApplyChange로 이어진다.
	PostReplicatedAddHelper(AddedIndices,
		[](FMassEntityQuery& Query) { FTransformHandler::AddRequirementsForSpawnQuery(Query); },
		[this](FMassExecutionContext& Context) { Transforms.CacheFragmentViewsForSpawnQuery(Context); },
		[this](const FMassEntityView&, const FACMassReplicatedAgent& Agent, int32 Index)
		{
			Transforms.SetSpawnedEntityData(Index, Agent.GetPositionYaw());
		},
		&ApplyChange);
	// 생성 쿼리에서 빌린 뷰는 다음 청크나 프레임까지 유지할 수 없다.
	Transforms.ClearFragmentViewsForSpawnQuery();
}

void FACMassClientBubbleHandler::PostReplicatedChange(TArrayView<int32> ChangedIndices, int32 FinalSize)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_ClientChange);
#if !UE_BUILD_SHIPPING
	TraceReceived(TEXT("ClientChange"), ChangedIndices);
#endif
	PostReplicatedChangeHelper(ChangedIndices, &ApplyChange);
}

void FACMassClientBubbleHandler::ApplyChange(const FMassEntityView& Entity, const FACMassReplicatedAgent& Agent)
{
	// 현재는 수신한 위치와 Yaw를 즉시 반영한다. 보간을 도입할 때는 최종 좌표를 쓰는 경로를 하나로 유지한다.
	FTransformHandler::SetModifiedEntityData(Entity, Agent.GetPositionYaw());
}
#endif

AACMassClientBubbleInfo::AACMassClientBubbleInfo(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 근거리 LOD의 0.05초 검사 주기에 맞춘다. 실제 수신 간격은 부하와 연결 상태에 따라 달라진다.
	SetNetUpdateFrequency(20.f);
	Serializers.Add(&State);
}

void AACMassClientBubbleInfo::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AACMassClientBubbleInfo, State);
}
