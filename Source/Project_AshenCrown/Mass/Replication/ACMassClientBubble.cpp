#include "ACMassClientBubble.h"

#include "ACMassReplicationSubsystem.h"
#include "ACMassSignals.h"
#include "Net/UnrealNetwork.h"
#include "Project_AshenCrown/Mass/Animation/ACMassAnimationTrait.h"
#include "Project_AshenCrown/Mass/Stats/ACMassStatTrait.h"
#include "Engine/World.h"
#include "Hash/CityHash.h"
#include "UObject/CoreNet.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

uint32 FACMassClientBubbleSerializer::MembershipSignature() const
{
	// 서버와 클라이언트 간 배열 순서 차이를 무시하고 원소 수와 개체 ID로 목록 대조
	uint32 Signature = static_cast<uint32>(Agents.Num());
	for (const FACMassAgentItem& Item : Agents)
	{
		const uint32 ID = Item.Agent.GetNetID().GetValue();
		Signature += CityHash32(&ID, sizeof(ID));
	}
	return Signature;
}

bool FACMassClientBubbleSerializer::NetDeltaSerialize(FNetDeltaSerializeInfo& Params)
{
	const int64 StartBits = Params.Writer ? Params.Writer->GetNumBits() : 0;
	const bool bWroteDelta = FFastArraySerializer::FastArrayDeltaSerialize<FACMassAgentItem, FACMassClientBubbleSerializer>(
		Agents, Params, *this);
	// 쓰기 성공 시에만 다음 갱신을 위한 전송 한도 복구
	if (bWroteDelta && Params.Writer && !Params.Writer->IsError())
	{
		const int64 DeltaBits = Params.Writer->GetNumBits() - StartBits;
#if UE_REPLICATION_COMPILE_SERVER_CODE
		Handler.Budget.OnDeltaWritten(static_cast<int32>((DeltaBits + 7) / 8));
#endif
#if !UE_BUILD_SHIPPING
		WrittenBits += DeltaBits;
		PeakDeltaBits = FMath::Max(PeakDeltaBits, DeltaBits);
		++WrittenDeltas;
#endif
	}
	return bWroteDelta;
}

#if UE_REPLICATION_COMPILE_CLIENT_CODE
#if !UE_BUILD_SHIPPING
void FACMassClientBubbleHandler::TraceReceived(const TCHAR* Event, TConstArrayView<int32> Indices) const
{
	const uint32 TraceID = AC::Mass::Debug::GetTraceID();
	if (!TraceID)
	{
		return;
	}

	// 전체 목록 순회 비용을 줄이기 위해 이번에 수신한 항목에서만 추적 대상 검색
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
	// 엔진의 배열 재배치 전에 삭제 대상 ID 기록
	TraceReceived(TEXT("ClientRemove"), RemovedIndices);
	if (UACMassSignals* Signals = GetWorld()->GetSubsystem<UACMassSignals>(); Signals && AC::Mass::Debug::IsAuditEnabled())
	{
		for (const int32 Index : RemovedIndices)
		{
			Signals->TrackAgent((*Agents)[Index].Agent.GetNetID().GetValue(), false);
		}
	}
	TClientBubbleHandlerBase<FACMassAgentItem>::PreReplicatedRemove(RemovedIndices, FinalSize);
}
#endif

static void ApplyCombatAndMotion(const FMassEntityView& Entity, const FACMassReplicatedAgent& Agent)
{
	if (auto* Combat = Entity.GetFragmentDataPtr<FACMassCombatFragment>())
	{
		Combat->HealthByte = Agent.HealthByte;
	}
	// 같은 연결에 정적 메시도 포함되므로 애니메이션 요청이 있는 개체만 갱신
	if (auto* Request = Entity.GetFragmentDataPtr<FACMassAnimationRequestFragment>())
	{
		Request->Locomotion = Agent.Locomotion <= uint8(EACMassMotion::Jog)
			? static_cast<EACMassMotion>(Agent.Locomotion) : EACMassMotion::Idle;
		Request->ActionClip = Agent.ActionClip;
		Request->bDead = Agent.HealthByte == 0;
		Request->ActionStartSeconds = Agent.ActionStartSeconds;
	}
}

void FACMassClientBubbleHandler::PostReplicatedAdd(TArrayView<int32> AddedIndices, int32 FinalSize)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_ClientAdd);
#if !UE_BUILD_SHIPPING
	TraceReceived(TEXT("ClientAdd"), AddedIndices);
#endif
	// 템플릿별 신규 생성과 재진입한 기존 개체의 상태 갱신을 엔진 헬퍼에 위임
	PostReplicatedAddHelper(AddedIndices,
		[](FMassEntityQuery& Query)
		{
			FTransformHandler::AddRequirementsForSpawnQuery(Query);
			Query.AddRequirement<FACMassAnimationRequestFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
			Query.AddRequirement<FACMassCombatFragment>(EMassFragmentAccess::ReadWrite, EMassFragmentPresence::Optional);
		},
		[this](FMassExecutionContext& Context) { Transforms.CacheFragmentViewsForSpawnQuery(Context); },
		[this](const FMassEntityView& Entity, const FACMassReplicatedAgent& Agent, int32 Index)
		{
			Transforms.SetSpawnedEntityData(Index, Agent.GetPositionYaw());
			ApplyCombatAndMotion(Entity, Agent);
		},
		[this](const FMassEntityView& Entity, const FACMassReplicatedAgent& Agent) { ApplyChange(Entity, Agent, true); });
	// 생성 쿼리 종료 직후 청크에서 빌린 Fragment 뷰 해제
	Transforms.ClearFragmentViewsForSpawnQuery();
#if !UE_BUILD_SHIPPING
	if (UACMassSignals* Signals = GetWorld()->GetSubsystem<UACMassSignals>(); Signals && AC::Mass::Debug::IsAuditEnabled())
	{
		for (const int32 Index : AddedIndices)
		{
			Signals->TrackAgent((*Agents)[Index].Agent.GetNetID().GetValue(), true);
		}
	}
#endif
}

void FACMassClientBubbleHandler::PostReplicatedChange(TArrayView<int32> ChangedIndices, int32 FinalSize)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_ClientChange);
#if !UE_BUILD_SHIPPING
	TraceReceived(TEXT("ClientChange"), ChangedIndices);
#endif
	PostReplicatedChangeHelper(ChangedIndices,
		[this](const FMassEntityView& Entity, const FACMassReplicatedAgent& Agent) { ApplyChange(Entity, Agent, false); });
}

void FACMassClientBubbleHandler::ApplyChange(const FMassEntityView& Entity, const FACMassReplicatedAgent& Agent, bool bReset)
{
	UWorld* World = GetWorld();
	auto* System = World && World->GetNetMode() == NM_Client ? World->GetSubsystem<UACMassReplicationSubsystem>() : nullptr;
	if (System)
	{
		const auto& Pose = Agent.GetPositionYaw();
		System->ReceivePose(Entity.GetEntity(), Entity.GetFragmentData<FTransformFragment>().GetMutableTransform(),
			Pose.GetPosition(), Pose.GetYaw(), bReset);
	}
	else
	{
		FTransformHandler::SetModifiedEntityData(Entity, Agent.GetPositionYaw());
	}
	ApplyCombatAndMotion(Entity, Agent);
}
#endif

AACMassClientBubbleInfo::AACMassClientBubbleInfo(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	// 근거리 LOD 검사 주기에 맞춘 네트워크 갱신 빈도 설정
	SetNetUpdateFrequency(20.f);
	Serializers.Add(&State);
}

void AACMassClientBubbleInfo::PostInitProperties()
{
	Super::PostInitProperties();

	// 설정 파일의 값이 단일 연결의 검증 범위를 벗어나지 않도록 제한
	Limits.Capacity = FMath::Clamp(MaxAgentsPerConnection, 1, FACMassReplicationLimits::MaxTestedAgents);
	Limits.AddsPerUpdate = FMath::Clamp(MaxAddsPerUpdate, 1, Limits.Capacity);
	Limits.PoseChecksPerUpdate = FMath::Clamp(MaxPoseChecksPerUpdate, 1, Limits.Capacity);
	Limits.CombatRadiusCm = FMath::Max(0.f, CombatRadiusCm);
	Limits.RetentionCm = FMath::Max(0.f, RetentionDistanceCm);
	Limits.CombatLeadCm = FMath::Max(0.f, CombatLeadCm);
	Limits.CombatReserve = FMath::Clamp(CombatReserveSlots, 0, FMath::Max(0, Limits.Capacity - 2));
	Limits.SwapBatch = FMath::Clamp(MaxSwapsPerUpdate, 1, FMath::Max(1, Limits.Capacity - Limits.CombatReserve - 1));
	Limits.RetentionSeconds = FMath::Clamp(RetentionSeconds, 0.f, 2.f);
	Limits.BurstAdds = FMath::Clamp(MaxBurstAddsPerUpdate, Limits.AddsPerUpdate, FMath::Min(Limits.Capacity, FMath::Max(192, Limits.AddsPerUpdate)));
	Limits.DeltaBudgetBytes = FMath::Clamp(DeltaBudgetBytes, 0, 65536);
}

void AACMassClientBubbleInfo::PreReplication(IRepChangedPropertyTracker& ChangedPropertyTracker)
{
	Super::PreReplication(ChangedPropertyTracker);
#if UE_REPLICATION_COMPILE_SERVER_CODE
	// 같은 연결의 청크를 모아 복제 갱신마다 한 번씩 다음 전송 대상 선정
#if !UE_BUILD_SHIPPING
	const int32 PreviousOverflow = State.Handler.Budget.GetStats().PeakOverflow;
#endif
	RefreshDestination();
	State.Handler.PlanReplication(Limits, GetWorld()->GetRealTimeSeconds());
#if !UE_BUILD_SHIPPING
	GatherAudit();
#endif
	if (State.Handler.Budget.HeldSlots() > 0)
	{
		// 삭제가 확인되지 않은 동안에만 누적 삭제 수와 최신 목록 대조 값 전송
		RemovalCheckpoint = (uint64(State.Handler.Budget.GetRetired()) << 32) | State.MembershipSignature();
	}
#if !UE_BUILD_SHIPPING
	const auto& Stats = State.Handler.Budget.GetStats();
	if (PreviousOverflow == 0 && Stats.PeakOverflow > 0)
	{
		UE_LOG(LogACMass, Warning, TEXT("%s Event=CombatOverflow Client=%d Combat=%d Cap=%d 근접 개체가 연결 한도를 초과했습니다."),
			*AC::Mass::Debug::WorldLabel(GetWorld()), State.Handler.GetDebugClientIndex(), Stats.Combat, Limits.Capacity);
	}
#endif
#endif
}

void AACMassClientBubbleInfo::PostNetReceive()
{
	Super::PostNetReceive();
#if UE_REPLICATION_COMPILE_CLIENT_CODE
	if (GetNetMode() == NM_Client && !GetWorld()->IsPlayingReplay())
	{
		CheckDestinationReceipt();
#if !UE_BUILD_SHIPPING
		CheckAudit();
#endif
	}
	// 배열과 삭제 정보의 수신 순서가 달라도 목록이 일치한 뒤에만 서버에 확인 응답
	const uint32 Through = static_cast<uint32>(RemovalCheckpoint >> 32);
	if (Through != LastConfirmed && GetNetMode() == NM_Client && HasLocalNetOwner()
		&& !GetWorld()->IsPlayingReplay() && State.MembershipSignature() == static_cast<uint32>(RemovalCheckpoint))
	{
		ServerConfirmRemovals(Through);
		LastConfirmed = Through;
	}
#endif
}

void AACMassClientBubbleInfo::ServerConfirmRemovals_Implementation(const uint32 Through)
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	State.Handler.Budget.ConfirmRemovals(Through);
#endif
}

void AACMassClientBubbleInfo::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AACMassClientBubbleInfo, State);
	DOREPLIFETIME_CONDITION(AACMassClientBubbleInfo, Destination, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AACMassClientBubbleInfo, AuditIDs, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AACMassClientBubbleInfo, AuditTime, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AACMassClientBubbleInfo, AuditTruncated, COND_OwnerOnly);
	DOREPLIFETIME(AACMassClientBubbleInfo, RemovalCheckpoint);
}
