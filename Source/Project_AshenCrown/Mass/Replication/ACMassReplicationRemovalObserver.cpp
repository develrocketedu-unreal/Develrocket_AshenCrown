#include "ACMassReplicationRemovalObserver.h"

#include "ACMassClientBubble.h"
#include "Engine/World.h"
#include "MassExecutionContext.h"
#include "MassReplicationFragments.h"
#include "MassReplicationSubsystem.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

UACMassReplicationRemovalObserver::UACMassReplicationRemovalObserver()
	: Query(*this)
{
	// 등록 시 독립 실행 상태일 수 있는 리슨 호스트를 포함하고 실행 시 실제 네트워크 역할 재확인
	ExecutionFlags = static_cast<int32>(EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Server);
	ObservedTypes.Add(FMassReplicatedAgentFragment::StaticStruct());
	ObservedOperations = EMassObservedOperationFlags::DestroyEntity;
	bRequiresGameThreadExecution = true;
}

void UACMassReplicationRemovalObserver::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	Query.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddSharedRequirement<FMassReplicationSharedFragment>(EMassFragmentAccess::ReadOnly);
	Query.AddSubsystemRequirement<UMassReplicationSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UACMassReplicationRemovalObserver::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	const UWorld* World = EntityManager.GetWorld();
	if (!World || World->IsNetMode(NM_Client) || World->IsNetMode(NM_Standalone))
	{
		return;
	}
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_CleanupDestroyed);
	Query.ForEachEntityChunk(Context, [](FMassExecutionContext& Chunk)
	{
		UMassReplicationSubsystem& Replication = Chunk.GetMutableSubsystemChecked<UMassReplicationSubsystem>();
		const auto BubbleClass = Chunk.GetSharedFragment<FMassReplicationSharedFragment>().BubbleInfoClassHandle;
		const auto NetIDs = Chunk.GetFragmentView<FMassNetworkIDFragment>();
#if !UE_BUILD_SHIPPING
		const uint32 TraceID = AC::Mass::Debug::GetTraceID();
#endif
		// 같은 개체라도 연결마다 다른 복제 목록과 캐시를 사용하므로 접속자별 정리
		for (const FMassClientHandle Client : Replication.GetClientReplicationHandles())
		{
			auto* Bubble = Replication.GetTypedClientBubble<AACMassClientBubbleInfo>(BubbleClass, Client);
			if (!IsValid(Bubble))
			{
				continue;
			}

			auto& Handler = Bubble->GetHandler();
			auto& ClientAgents = Replication.GetMutableClientReplicationInfoChecked(Client).AgentsData;
			for (auto It = Chunk.CreateEntityIterator(); It; ++It)
			{
				// 이미 범위를 벗어나 목록에서 빠진 개체도 연결별 캐시와 대기열에서 제거
				const FMassNetworkID NetID = NetIDs[It].NetID;
				const bool bRemoved = Handler.RemoveAgent(NetID);
				Handler.Budget.Forget(NetID.GetValue(), bRemoved);
				ClientAgents.Remove(Chunk.GetEntity(It));
#if !UE_BUILD_SHIPPING
				if (TraceID && NetID.GetValue() == TraceID)
				{
					UE_LOG(LogACMass, Display, TEXT("%s Event=ServerDestroy Client=%d NetID=%u RemovedFromBubble=%d"),
						*AC::Mass::Debug::WorldLabel(Bubble->GetWorld()), Client.GetIndex(), TraceID, int32(bRemoved));
				}
#endif
			}
			if (Handler.GetAgents().IsEmpty())
			{
				Handler.Budget.ResetEmpty();
			}
		}
	});
#endif
}
