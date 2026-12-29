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
	// 리슨 서버 월드도 Observer 등록 시에는 Standalone일 수 있다. 실제 실행 시 네트워크 모드를 다시 확인한다.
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
		for (const FMassClientHandle Client : Replication.GetClientReplicationHandles())
		{
			auto* Bubble = Replication.GetTypedClientBubble<AACMassClientBubbleInfo>(BubbleClass, Client);
			if (!IsValid(Bubble))
			{
				continue;
			}

			auto& ClientAgents = Replication.GetMutableClientReplicationInfoChecked(Client).AgentsData;
			for (auto It = Chunk.CreateEntityIterator(); It; ++It)
			{
				// 이미 범위를 벗어난 개체는 Bubble에 없을 수 있다. 남아 있는 연결별 캐시는 항상 정리한다.
				const FMassNetworkID NetID = NetIDs[It].NetID;
				[[maybe_unused]] const bool bRemoved = Bubble->GetHandler().RemoveAgent(NetID);
				ClientAgents.Remove(Chunk.GetEntity(It));
#if !UE_BUILD_SHIPPING
				if (TraceID && NetID.GetValue() == TraceID)
				{
					UE_LOG(LogACMass, Display, TEXT("%s Event=ServerDestroy Client=%d NetID=%u RemovedFromBubble=%d"),
						*AC::Mass::Debug::WorldLabel(Bubble->GetWorld()), Client.GetIndex(), TraceID, int32(bRemoved));
				}
#endif
			}
		}
	});
#endif
}
