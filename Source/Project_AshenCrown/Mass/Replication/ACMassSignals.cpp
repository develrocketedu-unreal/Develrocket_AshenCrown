#include "ACMassSignals.h"

#include "ACMassWarningChannel.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "Project_AshenCrown/Mass/Combat/ACMassCombatSubsystem.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

namespace
{
	bool IsPlayerInWorld(const APlayerController* Player, const UWorld* World)
	{
		return IsValid(Player) && Player->GetWorld() == World && !Player->IsActorBeingDestroyed();
	}
}

int32 UACMassSignals::AllocateID()
{
	// 오래 실행한 서버의 부호 있는 정수 오버플로 방지
	do
	{
		NextID = NextID == MAX_int32 ? 1 : NextID + 1;
	}
	while (Pending.Contains(NextID));
	return NextID;
}

bool UACMassSignals::IsAuthorityWorld() const
{
	const UWorld* World = GetWorld();
	return World && World->IsGameWorld() && !World->bIsTearingDown && !World->IsNetMode(NM_Client);
}

int32 UACMassSignals::PublishAttackWarning(const FVector Center, const float RadiusCm, const double ImpactServerSeconds,
	const int64 SourceNetworkID, APlayerController* Target)
{
	if (!IsAuthorityWorld() || Center.ContainsNaN() || !FMath::IsFinite(RadiusCm) || RadiusCm <= 0.f
		|| !FMath::IsFinite(ImpactServerSeconds) || ImpactServerSeconds <= GetWorld()->GetTimeSeconds()
		|| SourceNetworkID < 0 || SourceNetworkID > MAX_uint32 || Pending.Num() >= MaxPending
		|| (Target && !IsPlayerInWorld(Target, GetWorld())))
	{
		return 0;
	}

	if (SourceNetworkID != 0)
	{
		const auto* Combat = GetWorld()->GetSubsystem<UACMassCombatSubsystem>();
		if (Combat && Combat->IsAwaitingDespawn(uint32(SourceNetworkID))) return 0;
	}
	const int32 ID = AllocateID();
	FServerWarning& Entry = Pending.Add(ID);
	Entry.Target = Target;
	Entry.bTargeted = Target != nullptr;
	Entry.Data.WarningID = ID;
	Entry.Data.Center = Center;
	Entry.Data.RadiusCm = RadiusCm;
	Entry.Data.SourceNetworkID = SourceNetworkID;
	Entry.Data.StartServerSeconds = GetWorld()->GetTimeSeconds();
	Entry.Data.ImpactServerSeconds = ImpactServerSeconds;
	bDispatchDirty = true;
	return ID;
}

void UACMassSignals::CancelAttackWarningsFrom(const uint32 SourceNetworkID)
{
	if (!SourceNetworkID || !IsAuthorityWorld()) return;
	for (auto It = Pending.CreateIterator(); It; ++It)
	{
		if (It.Value().Data.SourceNetworkID == SourceNetworkID)
		{
			It.RemoveCurrent();
			bDispatchDirty = true;
		}
	}
}

bool UACMassSignals::CancelAttackWarning(const int32 WarningID)
{
	if (!IsAuthorityWorld() || !Pending.Remove(WarningID))
	{
		return false;
	}
	bDispatchDirty = true;
	return true;
}

int32 UACMassSignals::PrepareDestination(APlayerController* Player, const FVector Center, float RadiusCm, float TimeoutSeconds)
{
	if (!IsAuthorityWorld() || !IsPlayerInWorld(Player, GetWorld()) || Center.ContainsNaN()
		|| !FMath::IsFinite(RadiusCm) || !FMath::IsFinite(TimeoutSeconds) || RadiusCm <= 0.f || TimeoutSeconds <= 0.f)
	{
		return 0;
	}
	FACMassDestinationRequest& Request = Destinations.Add(Player);
	Request.Ticket = AllocateID();
	Request.Center = Center;
	Request.RadiusCm = FMath::Min(RadiusCm, 3000.f);
	Request.Expires = GetWorld()->GetTimeSeconds() + FMath::Min(TimeoutSeconds, 10.f);
	// 호스트는 해당 월드의 원본 엔티티 사용
	Request.bReady = Player->IsLocalController();
	bDispatchDirty = true;
	return Request.Ticket;
}

bool UACMassSignals::IsDestinationReady(APlayerController* Player, const int32 Ticket) const
{
	if (!IsAuthorityWorld() || !IsPlayerInWorld(Player, GetWorld()))
	{
		return false;
	}
	const FACMassDestinationRequest* Request = Destinations.Find(Player);
	return Request && Request->Ticket == Ticket && Request->Expires > GetWorld()->GetTimeSeconds()
		&& Request->bReady && Request->Available == Request->Requested;
}

bool UACMassSignals::GetDestinationProgress(APlayerController* Player, const int32 Ticket,
	int32& Available, int32& Requested, bool& bConfirmed) const
{
	Available = Requested = 0;
	bConfirmed = false;
	if (!IsAuthorityWorld() || !IsPlayerInWorld(Player, GetWorld()))
	{
		return false;
	}
	const FACMassDestinationRequest* Request = Destinations.Find(Player);
	if (!Request || Request->Ticket != Ticket || Request->Expires <= GetWorld()->GetTimeSeconds())
	{
		return false;
	}
	Available = Request->Available;
	Requested = Request->Requested;
	bConfirmed = Request->bReady;
	return true;
}

bool UACMassSignals::CancelDestination(APlayerController* Player, const int32 Ticket)
{
	if (!IsAuthorityWorld() || !IsPlayerInWorld(Player, GetWorld()))
	{
		return false;
	}
	const FACMassDestinationRequest* Request = Destinations.Find(Player);
	if (!Request || Request->Ticket != Ticket)
	{
		return false;
	}
	Destinations.Remove(Player);
	bDispatchDirty = true;
	return true;
}

void UACMassSignals::RefreshSources(APlayerController* Player, TSet<uint32>& Out) const
{
	Out.Reset();
	const auto* Found = Channels.Find(Player);
	const AACMassWarningChannel* Channel = Found ? Found->Get() : nullptr;
	if (Channel)
	{
		for (const FACMassAttackWarning& W : Channel->GetSnapshot())
		{
			if (W.SourceNetworkID > 0)
			{
				Out.Add(static_cast<uint32>(W.SourceNetworkID));
			}
		}
	}
}

void UACMassSignals::Dispatch(const double Now)
{
	UWorld* World = GetWorld();
	for (auto It = Pending.CreateIterator(); It; ++It)
	{
		const FServerWarning& Entry = It.Value();
		if (Entry.Data.ImpactServerSeconds <= Now || (Entry.bTargeted && !Entry.Target.IsValid()))
		{
			It.RemoveCurrent();
		}
	}

	// 연결별로 한 액터만 재사용하고 접속 종료 시 참조 및 액터 정리
	for (auto It = Channels.CreateIterator(); It; ++It)
	{
		if (!It.Key().IsValid() || !It.Value().IsValid())
		{
			if (AACMassWarningChannel* Orphan = It.Value().Get())
			{
				Orphan->Destroy();
			}
			It.RemoveCurrent();
		}
	}

	TArray<FACMassAttackWarning> Active;
	for (auto It = World->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* Player = It->Get();
		if (!IsPlayerInWorld(Player, World))
		{
			continue;
		}
		Active.Reset();
		const APawn* Pawn = Player->GetPawn();
		const FVector Here = Pawn ? Pawn->GetActorLocation() : Player->GetFocalLocation();
		const FACMassDestinationRequest* Destination = Destinations.Find(Player);
		for (const auto& Pair : Pending)
		{
			const FServerWarning& Entry = Pair.Value;
			const FACMassAttackWarning& W = Entry.Data;
			const double Range = W.RadiusCm + FMath::Max(0.f, WarningMarginCm);
			// 공격자 위치와 무관하게 실제 위험 지점과 사전 준비 지점을 기준으로 수신 대상 결정
			if (Entry.bTargeted ? Entry.Target.Get() == Player :
				(FVector::DistSquared(Here, W.Center) <= FMath::Square(Range)
					|| (Destination && FVector::DistSquared(Destination->Center, W.Center) <= FMath::Square(Range + Destination->RadiusCm))))
			{
				Active.Add(W);
			}
		}
		Active.Sort([](const FACMassAttackWarning& A, const FACMassAttackWarning& B)
		{
			if (A.ImpactServerSeconds != B.ImpactServerSeconds) return A.ImpactServerSeconds < B.ImpactServerSeconds;
			return A.WarningID < B.WarningID;
		});
		if (Active.Num() > MaxWarnings)
		{
#if !UE_BUILD_SHIPPING
			PeakOverflow = FMath::Max(PeakOverflow, Active.Num() - MaxWarnings);
#endif
			Active.SetNum(MaxWarnings, EAllowShrinking::No);
		}

		if (Player->IsLocalController())
		{
			if (Active != LocalWarnings)
			{
				Receive(Active, nullptr);
			}
			continue;
		}
		auto* Existing = Channels.Find(Player);
		AACMassWarningChannel* Channel = Existing ? Existing->Get() : nullptr;
		if (!Channel && !Active.IsEmpty() && Player->GetNetConnection())
		{
			FActorSpawnParameters Params;
			Params.Owner = Player;
			Params.ObjectFlags |= RF_Transient;
			Channel = World->SpawnActor<AACMassWarningChannel>(Params);
			if (Channel)
			{
				Channels.Add(Player, Channel);
			}
		}
		if (Channel)
		{
			Channel->Publish(Active);
		}
	}
}

void UACMassSignals::Tick(float DeltaTime)
{
	UWorld* World = GetWorld();
	if (!World || !World->IsGameWorld() || World->bIsTearingDown)
	{
		return;
	}
	const double Now = World->GetTimeSeconds();
	if (IsAuthorityWorld())
	{
		for (auto It = Destinations.CreateIterator(); It; ++It)
		{
			if (!It.Key().IsValid() || It.Value().Expires <= Now)
			{
				It.RemoveCurrent();
				bDispatchDirty = true;
			}
		}
		if (bDispatchDirty || (Now >= NextDispatch && (!Pending.IsEmpty() || !Channels.IsEmpty())))
		{
			NextDispatch = Now + (Pending.IsEmpty() ? 1. : 0.05);
			bDispatchDirty = false;
			Dispatch(Now);
		}
	}
#if !UE_BUILD_SHIPPING
	if (!Arrivals.IsEmpty())
	{
		TrackRepresentations();
	}
#endif
	if (!LocalWarnings.IsEmpty())
	{
		// 원격 월드는 게임 상태의 서버 시각 동기화 이후부터 표시
		const AGameStateBase* State = World->GetGameState();
		if (!World->IsNetMode(NM_Client) || State)
		{
			DrawWarnings(State ? State->GetServerWorldTimeSeconds() : Now);
		}
	}
}

TStatId UACMassSignals::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UACMassSignals, STATGROUP_Tickables);
}

void UACMassSignals::Deinitialize()
{
	ResetLocal();
	Pending.Reset();
	Channels.Reset();
	Destinations.Reset();
	Super::Deinitialize();
}
