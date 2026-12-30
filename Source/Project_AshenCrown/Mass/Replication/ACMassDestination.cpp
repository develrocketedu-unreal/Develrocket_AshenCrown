#include "ACMassClientBubble.h"

#include "ACMassReplicator.h"
#include "ACMassSignals.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "MassReplicationSubsystem.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"
#include "TimerManager.h"

void AACMassClientBubbleInfo::RefreshDestination()
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	UWorld* World = GetWorld();
	APlayerController* Player = Cast<APlayerController>(GetOwner());
	UACMassSignals* Signals = World->GetSubsystem<UACMassSignals>();
	if (!Player || !Signals)
	{
		return;
	}
	Signals->RefreshSources(Player, Attackers);
	FACMassDestinationRequest* Request = Signals->Destinations.Find(Player);
	const double Now = World->GetTimeSeconds();
	if (Request && Request->Expires <= Now)
	{
		Request = nullptr;
	}
	const bool bLostEntry = Request && Request->bReady &&
		Destination.IDs.ContainsByPredicate([this](uint32 ID) { return !State.Handler.HasAgent(ID); });
	if (bLostEntry)
	{
		Request->bReady = false;
	}
	if (Request && !bLostEntry && Request->Ticket == Destination.Ticket && Now < NextDestinationQuery)
	{
		return;
	}
	if (!Request && !Destination.Ticket && AddedToQuery.IsEmpty())
	{
		return;
	}

	UMassReplicationSubsystem* Replication = World->GetSubsystem<UMassReplicationSubsystem>();
	FMassEntityManager* Manager = UE::Mass::Utils::GetEntityManager(World);
	if (!Replication || !Manager || Manager->IsProcessing() || Manager->IsFlushingCommands())
	{
		return;
	}
	FMassClientReplicationInfo* Client = Replication->GetMutableClientReplicationInfo(State.Handler.GetConnectionHandle());
	if (!Client)
	{
		return;
	}

	// 엔진의 현재 뷰어 그리드와 별도로 승인된 도착지 주변의 프로젝트 복제 대상만 추가 수집
	struct FNearby
	{
		FMassEntityHandle Handle;
		uint32 ID;
		double DistanceSq;
	};
	TArray<FNearby> Nearby;
	TSet<uint32> FoundIDs;
	if (Request)
	{
		NextDestinationQuery = Now + 0.10;
		DestinationCenter = Request->Center;
		DestinationRadiusSq = FMath::Square(double(Request->RadiusCm));
		const FVector Extent(Request->RadiusCm, Request->RadiusCm, 0.);
		TArray<FMassEntityHandle> Found;
		Replication->GetGrid().Query(FBox(DestinationCenter - Extent, DestinationCenter + Extent), Found);
		for (const FMassEntityHandle Handle : Found)
		{
			if (!Manager->IsEntityActive(Handle))
			{
				continue;
			}
			const auto* Transform = Manager->GetFragmentDataPtr<FTransformFragment>(Handle);
			const auto* NetID = Manager->GetFragmentDataPtr<FMassNetworkIDFragment>(Handle);
			if (!Transform || !NetID || !NetID->NetID.IsValid())
			{
				continue;
			}
			const double DistanceSq = FVector::DistSquared(DestinationCenter, Transform->GetTransform().GetLocation());
			if (DistanceSq > DestinationRadiusSq)
			{
				continue;
			}
			const auto* Params = Manager->GetConstSharedFragmentDataPtr<FMassReplicationParameters>(Handle);
			if (Params && Params->ReplicatorClass == UACMassReplicator::StaticClass()
				&& Params->BubbleInfoClass == AACMassClientBubbleInfo::StaticClass())
			{
				const uint32 ID = NetID->NetID.GetValue();
				if (!FoundIDs.Contains(ID))
				{
					FoundIDs.Add(ID);
					Nearby.Add({Handle, ID, DistanceSq});
				}
			}
		}
		Nearby.Sort([](const FNearby& A, const FNearby& B)
		{
			return A.DistanceSq != B.DistanceSq ? A.DistanceSq < B.DistanceSq : A.ID < B.ID;
		});
	}

	// 실제 추가와 삭제는 기존 Mass 복제기만 담당. 엔진의 중복 제거 단계 전에 이 연결의 후보 핸들만 보강
	const int32 Limit = FMath::Clamp(DestinationLimit, 1, FMath::Min(Limits.NormalTarget(), 256));
	TSet<FMassEntityHandle> Wanted;
	TArray<uint32> IDs;
	DestinationIDs.Reset();
	for (const FNearby& Agent : Nearby)
	{
		Wanted.Add(Agent.Handle);
		DestinationIDs.Add(Agent.ID);
		IDs.Add(Agent.ID);
		if (!AddedToQuery.Contains(Agent.Handle) && !Client->HandledEntities.Contains(Agent.Handle))
		{
			Client->HandledEntities.Add(Agent.Handle);
			AddedToQuery.Add(Agent.Handle);
		}
		if (IDs.Num() == Limit)
		{
			break;
		}
	}
	if (!AddedToQuery.IsEmpty())
	{
		// 제거 콜백이 필요한 기존 항목은 다음 Mass 처리까지 보존하고 직접 보강한 핸들만 회수
		Client->HandledEntities.RemoveAllSwap([&](const FMassEntityHandle Handle)
		{
			return AddedToQuery.Contains(Handle) && !Wanted.Contains(Handle) && !Client->AgentsData.Contains(Handle);
		}, EAllowShrinking::No);
		for (auto It = AddedToQuery.CreateIterator(); It; ++It)
		{
			if (!Wanted.Contains(*It) && !Client->AgentsData.Contains(*It))
			{
				It.RemoveCurrent();
			}
		}
	}
	if (!Request)
	{
		if (Destination.Ticket)
		{
			CleanupAfter = Now + 0.25;
		}
		else if (Now >= CleanupAfter)
		{
			// 도착 후 정상 시야에서 계속 관리되는 핸들은 엔진 소유로 복귀
			AddedToQuery.Reset();
		}
		Destination = {};
		return;
	}
	// 이동 중 거리 순위만 바뀐 경우에는 이미 수신한 목적지의 재확인 생략
	IDs.Sort();
	Request->Available = Nearby.Num();
	if (bLostEntry || Destination.Ticket != Request->Ticket || IDs != Destination.IDs)
	{
		Destination.Ticket = Request->Ticket;
		Destination.Revision = ++DestinationRevision;
		Destination.IDs = MoveTemp(IDs);
		Request->Requested = Destination.IDs.Num();
		Request->bReady = false;
#if !UE_BUILD_SHIPPING
		if (AC::Mass::Debug::IsAuditEnabled())
		{
			UE_LOG(LogACMass, Display, TEXT("%s Event=DestinationPlan Client=%d Ticket=%d Revision=%u IDs=%d Injected=%d Available=%d"),
				*AC::Mass::Debug::WorldLabel(World), State.Handler.GetDebugClientIndex(), Destination.Ticket,
				Destination.Revision, Destination.IDs.Num(), AddedToQuery.Num(), Request->Available);
		}
#endif
	}
#endif
}

void AACMassClientBubbleInfo::CheckDestinationReceipt()
{
#if UE_REPLICATION_COMPILE_CLIENT_CODE
	if (!Destination.Ticket || LastDestinationAck == Destination.Revision || GetWorld()->bIsTearingDown)
	{
		return;
	}
	const UMassReplicationSubsystem* Replication = GetWorld()->GetSubsystem<UMassReplicationSubsystem>();
	GetWorldTimerManager().ClearTimer(DestinationRetry);
	if (HasLocalNetOwner() && Replication && !Destination.IDs.ContainsByPredicate([Replication](const uint32 ID)
	{
		return !Replication->FindEntityByNetID(FMassNetworkID(ID)).IsSet();
	}))
	{
		LastDestinationAck = Destination.Revision;
		ServerConfirmDestination(Destination.Ticket, Destination.Revision);
		return;
	}
	// 목록과 액터 소유권의 도착 순서가 다른 경우 다음 패킷이 없어도 재검사
	FTimerManager& Timers = GetWorldTimerManager();
	Timers.SetTimer(DestinationRetry, this, &AACMassClientBubbleInfo::CheckDestinationReceipt, 0.1f, false);
#endif
}

void AACMassClientBubbleInfo::ServerConfirmDestination_Implementation(const int32 Ticket, const uint32 Revision)
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	UACMassSignals* Signals = GetWorld()->GetSubsystem<UACMassSignals>();
	auto* Request = Signals ? Signals->Destinations.Find(Cast<APlayerController>(GetOwner())) : nullptr;
	if (Request && Request->Ticket == Ticket && Destination.Ticket == Ticket && Destination.Revision == Revision
		&& Request->Expires > GetWorld()->GetTimeSeconds()
		&& !Destination.IDs.ContainsByPredicate([this](uint32 ID) { return !State.Handler.HasAgent(ID); }))
	{
		Request->bReady = true;
#if !UE_BUILD_SHIPPING
		if (AC::Mass::Debug::IsAuditEnabled())
		{
			UE_LOG(LogACMass, Display, TEXT("%s Event=DestinationReady Client=%d Ticket=%d Revision=%u IDs=%d"),
				*AC::Mass::Debug::WorldLabel(GetWorld()), State.Handler.GetDebugClientIndex(), Ticket, Revision, Destination.IDs.Num());
		}
#endif
	}
#endif
}
