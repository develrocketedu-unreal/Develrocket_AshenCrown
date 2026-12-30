#include "ACMassSignals.h"

#include "ACMassWarningChannel.h"
#include "Components/LineBatchComponent.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Misc/App.h"
#if !UE_BUILD_SHIPPING
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "MassReplicationSubsystem.h"
#include "MassRepresentationFragments.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"
#endif

void UACMassSignals::Receive(const TArray<FACMassAttackWarning>& Snapshot, AACMassWarningChannel* Channel)
{
	LocalChannel = Channel;
	LocalWarnings = Snapshot;
#if !UE_BUILD_SHIPPING
	const AGameStateBase* State = GetWorld()->GetGameState();
	const double Now = State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	for (auto It = Observations.CreateIterator(); It; ++It)
	{
		if (!Snapshot.ContainsByPredicate([ID = It.Key()](const FACMassAttackWarning& W) { return W.WarningID == ID; }))
		{
			if (AC::Mass::Debug::IsAuditEnabled())
			{
				UE_LOG(LogACMass, Display, TEXT("%s Event=WarningEnd Warning=%d At=%.3f"),
					*AC::Mass::Debug::WorldLabel(GetWorld()), It.Key(), Now);
			}
			It.RemoveCurrent();
		}
	}
	for (const FACMassAttackWarning& W : LocalWarnings)
	{
		FObservation& Observation = Observations.FindOrAdd(W.WarningID);
		if (Observation.Received < 0.)
		{
			// 서버 시계의 추정 오차로 예고를 발행하기 전부터 수신한 것으로 집계되는 현상 방지
			Observation.Received = FMath::Max(W.StartServerSeconds, Now);
			++ReceivedCount;
			const double Lead = W.ImpactServerSeconds - Observation.Received;
			MinLead = FMath::Min(MinLead, Lead);
			LateCount += int32(Lead < MinimumWarningSeconds);
			ExpiredOnArrival += int32(Lead <= 0.);
			if (AC::Mass::Debug::IsAuditEnabled())
			{
				UE_LOG(LogACMass, Display, TEXT("%s Event=WarningReceive Warning=%d Source=%lld At=%.3f Impact=%.3f LeadMs=%.1f Late=%d"),
					*AC::Mass::Debug::WorldLabel(GetWorld()), W.WarningID, W.SourceNetworkID, Observation.Received, W.ImpactServerSeconds,
					Lead * 1000., int32(Lead < MinimumWarningSeconds));
			}
		}
	}
#endif
	if (Rings && LocalWarnings.IsEmpty())
	{
		Rings->Flush();
	}
}

void UACMassSignals::DrawWarnings(const double Now)
{
	// 서버의 제거 갱신이 늦어도 로컬에서 판정 예정 시각 이후의 경고 즉시 제거
	LocalWarnings.RemoveAll([Now](const FACMassAttackWarning& W) { return W.ImpactServerSeconds <= Now; });
	if (Rings)
	{
		Rings->Flush();
	}
	const bool bRender = bDrawWarningRings && !LocalWarnings.IsEmpty() && FApp::CanEverRender()
		&& !GetWorld()->IsNetMode(NM_DedicatedServer);
	if (bRender)
	{
		if (!Rings)
		{
			// 다른 시스템의 디버그 선과 수명을 공유하지 않는 전용 컴포넌트
			Rings = NewObject<ULineBatchComponent>(GetWorld(), NAME_None, RF_Transient);
			Rings->RegisterComponentWithWorld(GetWorld());
			Rings->SetComponentTickEnabled(false);
		}

		constexpr int32 Segments = 48;
		TArray<FBatchedLine> Lines;
		Lines.Reserve(LocalWarnings.Num() * Segments * 2);
		for (const FACMassAttackWarning& W : LocalWarnings)
		{
			const double Progress = FMath::Clamp((Now - W.StartServerSeconds) /
				FMath::Max(0.001, W.ImpactServerSeconds - W.StartServerSeconds), 0., 1.);
			const FVector Center = W.Center + FVector(0., 0., 5.);
			const FVector X(W.RadiusCm, 0., 0.);
			FVector Previous = X;
			// 고정된 위험 경계와 타격 시각에 바깥 원에 도달하는 진행선
			for (int32 Index = 1; Index <= Segments; ++Index)
			{
				const double Angle = UE_TWO_PI * Index / Segments;
				const FVector Next = Index == Segments ? X : FVector(FMath::Cos(Angle), FMath::Sin(Angle), 0.) * W.RadiusCm;
				Lines.Emplace(Center + Previous, Center + Next, FLinearColor(1.f, 0.04f, 0.01f), -1.f, 5.f, 0);
				Lines.Emplace(Center + Previous * Progress, Center + Next * Progress, FLinearColor(1.f, 0.55f, 0.03f), -1.f, 3.f, 0);
				Previous = Next;
			}
		}
		Rings->DrawLines(Lines);
	}
#if !UE_BUILD_SHIPPING
	ObserveWarnings(Now, bRender && Rings->IsRegistered());
#endif
}

void UACMassSignals::ResetLocal()
{
	LocalWarnings.Reset();
	LocalChannel.Reset();
	if (Rings)
	{
		Rings->DestroyComponent();
		Rings = nullptr;
	}
#if !UE_BUILD_SHIPPING
	Observations.Reset();
#endif
}

#if !UE_BUILD_SHIPPING
void UACMassSignals::TrackAgent(const uint32 ID, const bool bAdded)
{
	if (!bAdded)
	{
		Arrivals.Remove(ID);
		AwaitingRepresentation.Remove(ID);
		return;
	}
	const AGameStateBase* State = GetWorld()->GetGameState();
	FRemoteArrival& Entry = Arrivals.Add(ID);
	Entry.Received = State ? State->GetServerWorldTimeSeconds() : GetWorld()->GetTimeSeconds();
	AwaitingRepresentation.Add(ID);
}

void UACMassSignals::TrackRepresentations()
{
	if (!AC::Mass::Debug::IsAuditEnabled())
	{
		Arrivals.Reset();
		AwaitingRepresentation.Reset();
		return;
	}
	if (AwaitingRepresentation.IsEmpty())
	{
		return;
	}
	UWorld* World = GetWorld();
	FMassEntityManager* Manager = UE::Mass::Utils::GetEntityManager(World);
	const UMassReplicationSubsystem* Replication = World->GetSubsystem<UMassReplicationSubsystem>();
	if (!Manager || !Replication || Manager->IsProcessing() || Manager->IsFlushingCommands())
	{
		return;
	}
	const AGameStateBase* State = World->GetGameState();
	const double Now = State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
	// 첫 표현 선택까지만 표본 수집. GPU 가림 판정이나 최종 픽셀 출력과 구분
	for (auto It = AwaitingRepresentation.CreateIterator(); It; ++It)
	{
		const FMassEntityHandle Entity = Replication->FindEntityByNetID(FMassNetworkID(*It));
		if (Entity.IsSet() && Manager->IsEntityActive(Entity))
		{
			const auto* Rep = Manager->GetFragmentDataPtr<FMassRepresentationFragment>(Entity);
			if (Rep && Rep->CurrentRepresentation != EMassRepresentationType::None)
			{
				Arrivals.FindChecked(*It).Represented = Now;
				It.RemoveCurrent();
			}
		}
	}
}

void UACMassSignals::ObserveWarnings(const double Now, const bool bSubmitted)
{
	UWorld* World = GetWorld();
	FMassEntityManager* Manager = UE::Mass::Utils::GetEntityManager(World);
	const UMassReplicationSubsystem* Replication = World->GetSubsystem<UMassReplicationSubsystem>();
	const bool bInspect = World->IsNetMode(NM_Client) && Manager && Replication && !Manager->IsProcessing() && !Manager->IsFlushingCommands();
	for (const FACMassAttackWarning& W : LocalWarnings)
	{
		FObservation& Observation = Observations.FindOrAdd(W.WarningID);
		bool bChanged = false;
		if (bInspect && W.SourceNetworkID && Observation.Representation < 0.)
		{
			const FMassEntityHandle Entity = Replication->FindEntityByNetID(FMassNetworkID(static_cast<uint32>(W.SourceNetworkID)));
			if (Entity.IsSet() && Manager->IsEntityActive(Entity))
			{
				const FRemoteArrival* Entry = Arrivals.Find(static_cast<uint32>(W.SourceNetworkID));
				if (Observation.Source < 0.)
				{
					Observation.Source = Entry ? Entry->Received : Now;
					bChanged = true;
				}
				const auto* Rep = Manager->GetFragmentDataPtr<FMassRepresentationFragment>(Entity);
				if (Rep && Rep->CurrentRepresentation != EMassRepresentationType::None)
				{
					Observation.Representation = Entry && Entry->Represented >= 0. ? Entry->Represented : Now;
					bChanged = true;
				}
			}
			else if (!Observation.bChecked)
			{
				++SourceMissing;
				bChanged = true;
			}
			Observation.bChecked = true;
		}
		if (bSubmitted && Observation.Submitted < 0.)
		{
			Observation.Submitted = FMath::Max(Observation.Received, Now);
			++SubmittedCount;
			LateSubmitted += int32(W.ImpactServerSeconds - Observation.Submitted < MinimumWarningSeconds);
			bChanged = true;
		}
		if (bChanged && AC::Mass::Debug::IsAuditEnabled())
		{
			UE_LOG(LogACMass, Display, TEXT("%s Event=WarningDisplay Warning=%d Source=%lld Received=%.3f Entity=%.3f Representation=%.3f Ring=%.3f Impact=%.3f"),
				*AC::Mass::Debug::WorldLabel(World), W.WarningID, W.SourceNetworkID, Observation.Received,
				Observation.Source, Observation.Representation, Observation.Submitted, W.ImpactServerSeconds);
		}
	}
}

FString UACMassSignals::GetDiagnostics() const
{
	return FString::Printf(TEXT("Event=Signals Pending=%d Destinations=%d Channels=%d ActiveWarnings=%d Sent=%d Confirmed=%d LateAck=%d UnconfirmedAtImpact=%d Received=%d ")
		TEXT("SourceMissing=%d Submitted=%d Late=%d LateSubmitted=%d ExpiredOnArrival=%d MinimumLeadMs=%.1f ThresholdMs=%.1f PeakOverflow=%d"),
		Pending.Num(), Destinations.Num(), Channels.Num(), LocalWarnings.Num(), SentCount, ConfirmedCount, LateAckCount, UnconfirmedAtImpact,
		ReceivedCount, SourceMissing, SubmittedCount, LateCount, LateSubmitted, ExpiredOnArrival, ReceivedCount ? MinLead * 1000. : -1.,
		MinimumWarningSeconds * 1000., PeakOverflow);
}
#endif
