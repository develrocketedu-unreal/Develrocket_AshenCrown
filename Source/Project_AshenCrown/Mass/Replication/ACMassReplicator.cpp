#include "ACMassReplicator.h"

#include "ACMassClientBubble.h"
#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

void UACMassReplicator::AddRequirements(FMassEntityQuery& EntityQuery)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
}

void UACMassReplicator::ProcessClientReplication(FMassExecutionContext& Context, FMassReplicationContext& ReplicationContext)
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_ReplicateChunk);
	// 엔진이 같은 클래스 기본 객체(CDO)를 여러 연결에서 공유한다. 청크 뷰와 연결 상태는 멤버로 보관하지 않는다.
	FMassReplicationSharedFragment& Shared = Context.GetMutableSharedFragment<FMassReplicationSharedFragment>();
	FACMassClientBubbleHandler& Bubble =
		Shared.GetTypedClientBubbleInfoChecked<AACMassClientBubbleInfo>(Shared.CurrentClientHandle).GetHandler();
	const FMassReplicationParameters& Params = Context.GetConstSharedFragment<FMassReplicationParameters>();
	const TConstArrayView<FTransformFragment> Transforms = Context.GetFragmentView<FTransformFragment>();
	const TArrayView<FMassReplicatedAgentFragment> Agents = Context.GetMutableFragmentView<FMassReplicatedAgentFragment>();

#if !UE_BUILD_SHIPPING
	// 필터는 청크마다 한 번만 읽는다. 추적하지 않을 때는 추가 Fragment 조회도 생략한다.
	const uint32 TraceID = AC::Mass::Debug::GetTraceID();
	const auto NetIDs = TraceID ? Context.GetFragmentView<FMassNetworkIDFragment>() : TConstArrayView<FMassNetworkIDFragment>();
#endif

	// 최초 진입 시 NetworkID와 TemplateID는 엔진이 채운다. 여기서는 현재 위치와 방향을 함께 싣는다.
	auto Add = [&](FMassExecutionContext& Chunk, int32 Index, FACMassReplicatedAgent& Agent, FMassClientHandle)
	{
		const FTransform& Transform = Transforms[Index].GetTransform();
		FReplicatedAgentPositionYawData& Data = Agent.GetReplicatedPositionYawDataMutable();
		Data.SetPosition(Transform.GetLocation());
		Data.SetYaw(static_cast<float>(FMath::DegreesToRadians(Transform.Rotator().Yaw)));
		const FMassReplicatedAgentHandle NewHandle = Bubble.AddAgent(Chunk.GetEntity(Index), Agent);
#if !UE_BUILD_SHIPPING
		if (TraceID && Agent.GetNetID().GetValue() == TraceID)
		{
			AC::Mass::Debug::LogAgent(&ReplicationContext.World, TEXT("ServerAdd"), Agent, Shared.CurrentClientHandle.GetIndex());
		}
#endif
		return NewHandle;
	};

	auto Update = [&](FMassExecutionContext&, int32 Index, EMassLOD::Type LOD, double Now,
		FMassReplicatedAgentHandle Handle, FMassClientHandle)
	{
		// AgentData는 연결마다 교체된다. 먼 플레이어의 갱신 주기를 가까운 플레이어와 공유하면 안 된다.
		FMassReplicatedAgentData& State = Agents[Index].AgentData;
		if (Now - State.LastUpdateTime >= Params.UpdateInterval[LOD])
		{
			State.LastUpdateTime = Now;
#if !UE_BUILD_SHIPPING
			const FACMassAgentItem* Watched = TraceID && NetIDs[Index].NetID.GetValue() == TraceID
				? &Bubble.GetAgentItem(Handle) : nullptr;
			const int32 PreviousKey = Watched ? Watched->ReplicationKey : 0;
#endif
			// 검사 주기가 돌아와도 위치나 Yaw가 허용치를 넘을 때만 엔진이 항목을 갱신한다.
			Bubble.Transforms.SetBubblePositionYawFromTransform(Handle, Transforms[Index].GetTransform());
#if !UE_BUILD_SHIPPING
			// 키가 바뀌었다는 뜻은 전송할 변경이 생겼다는 것이다. 원격 도착은 ClientChange에서 확인한다.
			if (Watched && Watched->ReplicationKey != PreviousKey)
			{
				AC::Mass::Debug::LogAgent(&ReplicationContext.World, TEXT("ServerDirty"), Watched->Agent, Shared.CurrentClientHandle.GetIndex());
			}
#endif
		}
	};

	auto Remove = [&](FMassExecutionContext&, FMassReplicatedAgentHandle Handle, FMassClientHandle)
	{
		// 범위를 벗어나 목록에서 빠진 경우에도 서버의 엔티티는 계속 살아 있을 수 있다.
#if !UE_BUILD_SHIPPING
		if (TraceID)
		{
			const FACMassReplicatedAgent& Agent = Bubble.GetAgentChecked(Handle);
			if (Agent.GetNetID().GetValue() == TraceID)
			{
				AC::Mass::Debug::LogAgent(&ReplicationContext.World, TEXT("ServerRemove"), Agent, Shared.CurrentClientHandle.GetIndex());
			}
		}
#endif
		Bubble.RemoveAgentChecked(Handle);
	};

	CalculateClientReplication<FACMassAgentItem>(Context, ReplicationContext, [](FMassExecutionContext&) {}, Add, Update, Remove);
#endif
}
