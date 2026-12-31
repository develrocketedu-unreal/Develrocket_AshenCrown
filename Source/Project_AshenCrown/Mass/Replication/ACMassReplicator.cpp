#include "ACMassReplicator.h"

#include "ACMassClientBubble.h"
#include "Project_AshenCrown/Mass/Animation/ACMassAnimationTrait.h"
#include "Project_AshenCrown/Mass/Stats/ACMassStatTrait.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "MassCommonFragments.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

void UACMassReplicator::AddRequirements(FMassEntityQuery& EntityQuery)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	// 애니메이션 Trait이 없는 정적 개체도 같은 쿼리에서 복제하도록 선택 항목으로 등록
	EntityQuery.AddRequirement<FACMassAnimationRequestFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FACMassCombatFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddRequirement<FMassReplicationViewerInfoFragment>(EMassFragmentAccess::ReadOnly);
}

void UACMassReplicator::ProcessClientReplication(FMassExecutionContext& Context, FMassReplicationContext& ReplicationContext)
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_ReplicateChunk);
	// 여러 연결이 공유하는 클래스 기본 객체(CDO)에 상태가 남지 않도록 청크 뷰와 연결 정보의 수명 제한
	FMassReplicationSharedFragment& Shared = Context.GetMutableSharedFragment<FMassReplicationSharedFragment>();
	AACMassClientBubbleInfo& BubbleInfo =
		Shared.GetTypedClientBubbleInfoChecked<AACMassClientBubbleInfo>(Shared.CurrentClientHandle);
	FACMassClientBubbleHandler& Bubble = BubbleInfo.GetHandler();
	FACMassReplicationBudget& Budget = Bubble.Budget;
	const FACMassReplicationLimits& Limits = BubbleInfo.GetLimits();
	const FMassReplicationParameters& Params = Context.GetConstSharedFragment<FMassReplicationParameters>();
	const TConstArrayView<FTransformFragment> Transforms = Context.GetFragmentView<FTransformFragment>();
	const TArrayView<FMassReplicatedAgentFragment> Agents = Context.GetMutableFragmentView<FMassReplicatedAgentFragment>();

	const auto Requests = Context.GetFragmentView<FACMassAnimationRequestFragment>();
	const auto Combat = Context.GetFragmentView<FACMassCombatFragment>();
	// 같은 체력 바이트로 반올림된 연속 피격도 시작 시각으로 구분
	auto HasCombatChange = [&](int32 Index, FMassReplicatedAgentHandle Handle)
	{
		if (Combat.IsEmpty() || !Handle.IsValid()) return false;
		const auto& Agent = Bubble.GetAgentChecked(Handle);
		return Agent.HealthByte != Combat[Index].HealthByte ||
			(!Requests.IsEmpty() && (Agent.ActionClip != Requests[Index].ActionClip ||
				Agent.ActionStartSeconds != Requests[Index].ActionStartSeconds));
	};
	const auto NetIDs = Context.GetFragmentView<FMassNetworkIDFragment>();
	const auto ViewerInfo = Context.GetFragmentView<FMassReplicationViewerInfoFragment>();
	const auto LODs = Context.GetMutableFragmentView<FMassReplicationLODFragment>();
	const bool bImportant = Context.DoesArchetypeHaveTag<FACMassReplicationPriorityTag>();
	const float CombatSq = FMath::Square(Limits.CombatRadiusCm);
	const float LeadSq = FMath::Square(Limits.CombatRadiusCm + Limits.CombatLeadCm);
	const float RangeSq = FMath::Square(Params.LODDistance[EMassLOD::Off]);
	const APlayerController* Controller = Cast<APlayerController>(BubbleInfo.GetOwner());
	const APawn* Pawn = Controller ? Controller->GetPawn() : nullptr;
	const FVector PawnLocation = Pawn ? Pawn->GetActorLocation() : FVector::ZeroVector;

	Budget.BeginGather(GFrameCounter, Context.DoesArchetypeHaveTag<FACMassFixedRosterTag>());
	for (auto It = Context.CreateEntityIterator(); It; ++It)
	{
		auto& LOD = LODs[It].LOD;
		FMassReplicatedAgentData& State = Agents[It].AgentData;
		const uint32 ID = NetIDs[It].NetID.GetValue();
		float DistanceSq = ViewerInfo[It].ClosestViewerDistanceSq;
		// 3인칭 카메라와 소유 Pawn 중 더 가까운 위치를 기준으로 전투 거리 계산
		if (Pawn)
		{
			const float PawnSq = static_cast<float>(FVector::DistSquared(PawnLocation, Transforms[It].GetTransform().GetLocation()));
			DistanceSq = FMath::Min(DistanceSq, PawnSq);
		}
		const bool bCombat = CombatSq > 0.f && DistanceSq <= CombatSq;
		float DestinationSq = 0.f;
		const bool bDestination = BubbleInfo.IsDestination(ID, Transforms[It].GetTransform().GetLocation(), DestinationSq);
		const bool bAttacker = BubbleInfo.IsAttacker(ID);
		const bool bInRange = DistanceSq < RangeSq || bDestination;
		if (bInRange)
		{
			if (bCombat || bImportant || bDestination || bAttacker)
			{
				// 거리별 인원 제한 이후에도 근접·중요 대상이 우선순위 경쟁에 참여하도록 후보 복원
				LOD = EMassLOD::High;
			}
			else if (CombatSq > 0.f && DistanceSq <= LeadSq && LOD == EMassLOD::Off)
			{
				// 전투 반경에 접근하는 개체를 미리 등록하기 위한 중간 LOD 후보 복원
				LOD = EMassLOD::Medium;
			}
			else if (LOD == EMassLOD::Off && State.Handle.IsValid())
			{
				// 엔진의 인원수 조정으로 밀린 기존 대상도 순차 교체가 끝날 때까지 후보 유지
				LOD = EMassLOD::Low;
			}
		}

		if (bInRange && LOD < EMassLOD::Off && ID != 0 && FMath::IsFinite(DistanceSq))
		{
			// 사전 동기화의 일반 후보는 출발지와의 거리 대신 도착지 중심부터 등록
			const float RankSq = bDestination && !bCombat && !bImportant && !bAttacker ? DestinationSq : DistanceSq;
			Budget.Observe(ID, RankSq, bCombat, bImportant, State.LastUpdateTime + Params.UpdateInterval[LOD],
				bDestination, bAttacker, HasCombatChange(It, State.Handle));
			if (Budget.IsSelected(ID))
			{
				continue;
			}
		}

		// 목록에서 제외된 기존 개체는 엔진의 Remove 콜백으로 정리하고 핸들 없는 대기 상태만 초기화
		LOD = EMassLOD::Off;
		if (!State.Handle.IsValid())
		{
			State.Invalidate();
		}
	}

#if !UE_BUILD_SHIPPING
	const uint32 TraceID = AC::Mass::Debug::GetTraceID();
#endif

	// 엔진이 지정한 NetworkID와 TemplateID에 최초 진입 시점의 위치와 방향 추가
	auto Add = [&](FMassExecutionContext& Chunk, int32 Index, FACMassReplicatedAgent& Agent, FMassClientHandle)
	{
		if (!Budget.TryAdmit(Agent.GetNetID().GetValue(), Bubble.GetAgents().Num(), Limits.Capacity))
		{
			return FMassReplicatedAgentHandle();
		}
		const FTransform& Transform = Transforms[Index].GetTransform();
		FReplicatedAgentPositionYawData& Data = Agent.GetReplicatedPositionYawDataMutable();
		Data.SetPosition(Transform.GetLocation());
		Data.SetYaw(static_cast<float>(FMath::DegreesToRadians(Transform.Rotator().Yaw)));
		// 중도 접속 시 남은 동작 구간만 재생할 수 있도록 서버의 시작 시각 전달
		Agent.Locomotion = Requests.IsEmpty() ? 0 : uint8(Requests[Index].Locomotion);
		Agent.ActionClip = Requests.IsEmpty() ? MAX_uint8 : Requests[Index].ActionClip;
		Agent.ActionStartSeconds = Requests.IsEmpty() ? 0.f : Requests[Index].ActionStartSeconds;
		Agent.HealthByte = Combat.IsEmpty() ? MAX_uint8 : Combat[Index].HealthByte;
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
		// 가까운 플레이어와 먼 플레이어가 서로 다른 주기로 갱신되도록 연결별 검사 시각 사용
		FMassReplicatedAgentData& State = Agents[Index].AgentData;
		if ((Now - State.LastUpdateTime >= Params.UpdateInterval[LOD] || HasCombatChange(Index, Handle))
			&& Budget.TryCheckPose(NetIDs[Index].NetID.GetValue()))
		{
			State.LastUpdateTime = Now;
			FACMassAgentItem& Item = Bubble.GetAgentItem(Handle);
			const int32 PreviousKey = Item.ReplicationKey;
			// 위치가 그대로인 공격 시작·취소도 전송하고 같은 프레임의 이동과 하나의 변경으로 집계
			Bubble.Transforms.SetBubblePositionYawFromTransform(Handle, Transforms[Index].GetTransform());
			const float Start = Requests.IsEmpty() ? 0.f : Requests[Index].ActionStartSeconds;
			const uint8 Motion = Requests.IsEmpty() ? 0 : uint8(Requests[Index].Locomotion);
			const uint8 Action = Requests.IsEmpty() ? MAX_uint8 : Requests[Index].ActionClip;
			const uint8 HealthByte = Combat.IsEmpty() ? MAX_uint8 : Combat[Index].HealthByte;
			if (Item.Agent.HealthByte != HealthByte || Item.Agent.ActionStartSeconds != Start ||
				Item.Agent.Locomotion != Motion || Item.Agent.ActionClip != Action)
			{
				Item.Agent.HealthByte = HealthByte;
				Item.Agent.Locomotion = Motion;
				Item.Agent.ActionStartSeconds = Start;
				Item.Agent.ActionClip = Action;
				// 위치 변경으로 이미 갱신한 복제 키의 중복 증가 방지
				if (Item.ReplicationKey == PreviousKey)
				{
					Bubble.MarkItemDirty(Item);
				}
			}
			if (Item.ReplicationKey != PreviousKey)
			{
				const uint32 ID = Item.Agent.GetNetID().GetValue();
				Budget.NoteChanged(ID);
#if !UE_BUILD_SHIPPING
				if (TraceID && ID == TraceID)
				{
					AC::Mass::Debug::LogAgent(&ReplicationContext.World, TEXT("ServerDirty"), Item.Agent, Shared.CurrentClientHandle.GetIndex());
				}
#endif
			}
		}
	};

	auto Remove = [&](FMassExecutionContext&, FMassReplicatedAgentHandle Handle, FMassClientHandle)
	{
		// 복제 범위 이탈 시 서버 엔티티는 유지하고 해당 연결의 전송 기록과 목록에서만 제거
		const FACMassReplicatedAgent& Agent = Bubble.GetAgentChecked(Handle);
		Budget.Forget(Agent.GetNetID().GetValue(), true);
#if !UE_BUILD_SHIPPING
		if (TraceID && Agent.GetNetID().GetValue() == TraceID)
		{
			AC::Mass::Debug::LogAgent(&ReplicationContext.World, TEXT("ServerRemove"), Agent, Shared.CurrentClientHandle.GetIndex());
		}
#endif
		Bubble.RemoveAgentChecked(Handle);
	};

	CalculateClientReplication<FACMassAgentItem>(Context, ReplicationContext, [](FMassExecutionContext&) {}, Add, Update, Remove);
#endif
}
