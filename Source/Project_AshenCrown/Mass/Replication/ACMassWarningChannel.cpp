#include "ACMassWarningChannel.h"

#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "Net/UnrealNetwork.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

AACMassWarningChannel::AACMassWarningChannel()
{
	bReplicates = true;
	bOnlyRelevantToOwner = true;
	bAlwaysRelevant = false;
	bNetLoadOnClient = false;
	NetPriority = 3.f;
	SetNetUpdateFrequency(20.f);
}

void AACMassWarningChannel::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME_CONDITION(AACMassWarningChannel, AuditRevision, COND_OwnerOnly);
	DOREPLIFETIME_CONDITION(AACMassWarningChannel, Snapshot, COND_OwnerOnly);
}

void AACMassWarningChannel::Publish(const TArray<FACMassAttackWarning>& Active)
{
	if (Snapshot == Active)
	{
		return;
	}
#if !UE_BUILD_SHIPPING
	if (AC::Mass::Debug::IsAuditEnabled())
	{
		UACMassSignals* Signals = GetWorld()->GetSubsystem<UACMassSignals>();
		const double Now = GetWorld()->GetTimeSeconds();
		for (const FACMassAttackWarning& W : Snapshot)
		{
			if (!Active.Contains(W) && !ConfirmedIDs.Remove(W.WarningID) && Now >= W.ImpactServerSeconds)
			{
				++Signals->UnconfirmedAtImpact;
				UE_LOG(LogACMass, Display, TEXT("%s Event=WarningUnconfirmed Owner=%s Warning=%d Source=%lld Impact=%.3f"),
					*AC::Mass::Debug::WorldLabel(GetWorld()), *GetNameSafe(GetOwner()), W.WarningID, W.SourceNetworkID, W.ImpactServerSeconds);
			}
		}
		// 최근 32개 묶음만 보존하고 지연된 확인은 여전히 활성인 경고에만 반영
		AuditRevision = ++RevisionCounter;
		SentIDs.Remove(AuditRevision - 32u);
		TArray<int32>& IDs = SentIDs.Add(AuditRevision);
		for (const FACMassAttackWarning& W : Active)
		{
			IDs.Add(W.WarningID);
			if (!Snapshot.Contains(W))
			{
				++Signals->SentCount;
				UE_LOG(LogACMass, Display, TEXT("%s Event=WarningSend Owner=%s Warning=%d Source=%lld At=%.3f Impact=%.3f"),
					*AC::Mass::Debug::WorldLabel(GetWorld()), *GetNameSafe(GetOwner()), W.WarningID, W.SourceNetworkID, Now, W.ImpactServerSeconds);
			}
		}
	}
	else
	{
		AuditRevision = 0;
		ConfirmedIDs.Reset();
		SentIDs.Reset();
	}
#endif
	Snapshot = Active;
	ForceNetUpdate();
}

void AACMassWarningChannel::OnRep_Snapshot()
{
	if (UACMassSignals* Signals = GetWorld()->GetSubsystem<UACMassSignals>())
	{
		Signals->Receive(Snapshot, this);
#if !UE_BUILD_SHIPPING
		const AGameStateBase* State = GetWorld()->GetGameState();
		if (AuditRevision && State && !Snapshot.IsEmpty() && HasLocalNetOwner() && !GetWorld()->IsPlayingReplay())
		{
			ServerConfirmWarnings(AuditRevision, State->GetServerWorldTimeSeconds());
		}
#endif
	}
}

void AACMassWarningChannel::ServerConfirmWarnings_Implementation(uint32 Revision, double ReceiptSeconds)
{
#if !UE_BUILD_SHIPPING
	const TArray<int32>* IDs = SentIDs.Find(Revision);
	if (!IDs || !AC::Mass::Debug::IsAuditEnabled() || !FMath::IsFinite(ReceiptSeconds))
	{
		return;
	}
	for (const FACMassAttackWarning& W : Snapshot)
	{
		if (IDs->Contains(W.WarningID) && !ConfirmedIDs.Contains(W.WarningID))
		{
			ConfirmedIDs.Add(W.WarningID);
			UACMassSignals* Signals = GetWorld()->GetSubsystem<UACMassSignals>();
			const double Remaining = W.ImpactServerSeconds - GetWorld()->GetTimeSeconds();
			if (Remaining > 0.)
			{
				++Signals->ConfirmedCount;
			}
			else
			{
				++Signals->LateAckCount;
				++Signals->UnconfirmedAtImpact;
			}
			UE_LOG(LogACMass, Display, TEXT("%s Event=WarningAck Owner=%s Warning=%d Source=%lld LeadMs=%.1f AckRemainingMs=%.1f"),
				*AC::Mass::Debug::WorldLabel(GetWorld()), *GetNameSafe(GetOwner()), W.WarningID, W.SourceNetworkID,
				(W.ImpactServerSeconds - FMath::Max(W.StartServerSeconds, ReceiptSeconds)) * 1000., Remaining * 1000.);
		}
	}
	SentIDs.Remove(Revision);
#endif
}

void AACMassWarningChannel::EndPlay(const EEndPlayReason::Type Reason)
{
	if (UACMassSignals* Signals = GetWorld()->GetSubsystem<UACMassSignals>(); Signals && Signals->LocalChannel.Get() == this)
	{
		Signals->ResetLocal();
	}
	Super::EndPlay(Reason);
}
