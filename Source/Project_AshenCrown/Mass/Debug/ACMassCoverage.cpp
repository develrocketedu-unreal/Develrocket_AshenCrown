#include "Project_AshenCrown/Mass/Replication/ACMassClientBubble.h"

#if !UE_BUILD_SHIPPING
#include "ACMassDebug.h"
#include "Engine/World.h"
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "MassReplicationSubsystem.h"
#include "MassRepresentationFragments.h"

void AACMassClientBubbleInfo::GatherAudit()
{
#if UE_REPLICATION_COMPILE_SERVER_CODE
	if (!AC::Mass::Debug::IsAuditEnabled())
	{
		AuditIDs.Reset();
		AuditTime = -1.f;
		AuditTruncated = 0;
		return;
	}

	const double Now = GetWorld()->GetTimeSeconds();
	// 순간이동 직후 이전 위치 표본과 새 목록의 대조를 막기 위해 ID 변경 시 즉시 갱신
	TArray<uint32> Current = State.Handler.Budget.GetCombatIDs();
	constexpr int32 SampleLimit = 256;
	AuditTruncated = FMath::Max(0, Current.Num() - SampleLimit);
	Current.Sort();
	Current.SetNum(FMath::Min(Current.Num(), SampleLimit), EAllowShrinking::No);
	if (Now >= NextAudit || Current != AuditIDs)
	{
		NextAudit = Now + 0.10;
		AuditTime = static_cast<float>(Now);
		AuditIDs = MoveTemp(Current);
	}
#endif
}

void AACMassClientBubbleInfo::CheckAudit()
{
#if UE_REPLICATION_COMPILE_CLIENT_CODE
	if (AuditTime < 0.f)
	{
		AuditMissing = AuditNoRepresentation = 0;
		AuditExample = 0;
		return;
	}
	const UMassReplicationSubsystem* Replication = GetWorld()->GetSubsystem<UMassReplicationSubsystem>();
	FMassEntityManager* Manager = UE::Mass::Utils::GetEntityManager(GetWorld());
	if (!Replication || !Manager || Manager->IsProcessing() || Manager->IsFlushingCommands())
	{
		return;
	}
	const int32 Previous = AuditMissing;
	const uint32 PreviousID = AuditExample;
	AuditMissing = AuditNoRepresentation = 0;
	AuditExample = 0;
	++AuditSamples;
	for (const uint32 ID : AuditIDs)
	{
		const FMassEntityHandle Entity = Replication->FindEntityByNetID(FMassNetworkID(ID));
		if (!Entity.IsSet() || !Manager->IsEntityActive(Entity))
		{
			++AuditMissing;
			if (!AuditExample)
			{
				AuditExample = ID;
			}
			continue;
		}
		const auto* Representation = Manager->GetFragmentDataPtr<FMassRepresentationFragment>(Entity);
		AuditNoRepresentation += int32(!Representation || Representation->CurrentRepresentation == EMassRepresentationType::None);
	}
	AuditPeakMissing = FMath::Max(AuditPeakMissing, AuditMissing);
	if (Previous != AuditMissing || PreviousID != AuditExample || AuditSamples == 1)
	{
		UE_LOG(LogACMass, Display, TEXT("%s %s"), *AC::Mass::Debug::WorldLabel(GetWorld()), *GetAuditSummary());
	}
#endif
}

FString AACMassClientBubbleInfo::GetAuditSummary() const
{
	return FString::Printf(TEXT("Event=Coverage Client=%d At=%.3f IDs=%d RemoteMissing=%d ExampleMissing=%u NoRepresentation=%d PeakMissing=%d ")
		TEXT("Samples=%d Truncated=%d Ticket=%d DestinationCount=%d"),
		State.Handler.GetDebugClientIndex(), AuditTime, AuditIDs.Num(), AuditMissing, AuditExample, AuditNoRepresentation,
		AuditPeakMissing, AuditSamples, AuditTruncated, Destination.Ticket, Destination.IDs.Num());
}
#endif
