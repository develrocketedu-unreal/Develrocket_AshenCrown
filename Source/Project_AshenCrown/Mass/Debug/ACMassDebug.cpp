#include "ACMassDebug.h"

#if !UE_BUILD_SHIPPING

#include "Engine/World.h"
#include "EngineUtils.h"
#include "HAL/IConsoleManager.h"
#include "Mass/EntityFragments.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"
#include "MassEntityUtils.h"
#include "MassExecutionContext.h"
#include "MassNetworkFragments.h"
#include "MassSpawnerTypes.h"
#include "Project_AshenCrown/Mass/Replication/ACMassClientBubble.h"

DEFINE_LOG_CATEGORY(LogACMass);

namespace AC::Mass::Debug
{
	// NetID는 월드마다 고유하다. PIE에서 같은 프로세스의 모든 월드에 같은 필터를 적용한다.
	static uint32 TraceID = 0;

	uint32 GetTraceID()
	{
		return TraceID;
	}

	FString WorldLabel(const UWorld* World)
	{
		const TCHAR* Mode = TEXT("None");
		if (World)
		{
			switch (World->GetNetMode())
			{
			case NM_Standalone: Mode = TEXT("Standalone"); break;
			case NM_DedicatedServer: Mode = TEXT("Dedicated"); break;
			case NM_ListenServer: Mode = TEXT("Listen"); break;
			case NM_Client: Mode = TEXT("Client"); break;
			default: break;
			}
		}
		return FString::Printf(TEXT("World=%s Mode=%s Frame=%llu"), *GetNameSafe(World), Mode, GFrameCounter);
	}

	void LogAgent(const UWorld* World, const TCHAR* Event, const FACMassReplicatedAgent& Agent, int32 ClientIndex)
	{
		const FReplicatedAgentPositionYawData& Pose = Agent.GetPositionYaw();
		// 압축 해제한 Yaw는 0~360도다. 실제 Transform과 대조할 때만 같은 부호 범위로 표시한다.
		const float YawDegrees = FRotator3f::NormalizeAxis(FMath::RadiansToDegrees(Pose.GetYaw()));
		UE_LOG(LogACMass, Display, TEXT("%s Event=%s Client=%d NetID=%u Template=%llu Pos=(%s) YawDeg=%.3f"),
			*WorldLabel(World), Event, ClientIndex, Agent.GetNetID().GetValue(), Agent.GetTemplateID().GetHash64(),
			*Pose.GetPosition().ToString(), YawDegrees);
	}

	// 0은 추적 해제 전용이다. 잘못 입력한 값이 유효한 다른 ID로 잘리거나 반올림되지 않게 한다.
	static bool ParseID(const FString& Text, uint32& OutID)
	{
		if (Text.IsEmpty() || Text.Len() > 10)
		{
			return false;
		}
		uint64 Value = 0;
		for (const TCHAR Digit : Text)
		{
			if (Digit < TEXT('0') || Digit > TEXT('9'))
			{
				return false;
			}
			Value = Value * 10 + (Digit - TEXT('0'));
		}
		if (Value > MAX_uint32)
		{
			return false;
		}
		OutID = static_cast<uint32>(Value);
		return true;
	}

	static void SetTraceID(const TArray<FString>& Args)
	{
		if (!IsInGameThread())
		{
			UE_LOG(LogACMass, Display, TEXT("게임 스레드에서만 추적 대상을 변경할 수 있습니다."));
			return;
		}
		if (Args.Num() > 1 || (Args.Num() == 1 && !ParseID(Args[0], TraceID)))
		{
			UE_LOG(LogACMass, Display, TEXT("사용법: ac.Mass.TraceID <NetworkID> (0으로 해제)"));
			return;
		}
		UE_LOG(LogACMass, Display, TEXT("TraceID=%u (0이면 추적 중지)"), TraceID);
	}

	/** 명령을 입력한 시점에만 상태를 읽는다. 월드 객체나 청크 뷰를 다음 프레임에 보관하지 않는다. */
	static void Dump(const TArray<FString>& Args, UWorld* World)
	{
		uint32 Target = 0;
		if (Args.Num() > 1 || (Args.Num() == 1 && (!ParseID(Args[0], Target) || Target == 0)))
		{
			UE_LOG(LogACMass, Display, TEXT("사용법: ac.Mass.Dump [양의 NetworkID]"));
			return;
		}
		if (!IsInGameThread() || !IsValid(World) || !World->IsGameWorld())
		{
			UE_LOG(LogACMass, Display, TEXT("플레이 중인 게임 월드의 콘솔에서 실행하세요."));
			return;
		}

		FMassEntityManager* Manager = UE::Mass::Utils::GetEntityManager(World);
		if (!Manager || Manager->IsProcessing() || Manager->IsFlushingCommands())
		{
			UE_LOG(LogACMass, Display, TEXT("%s Mass 초기화 또는 처리 중입니다. 잠시 후 다시 조회하세요."), *WorldLabel(World));
			return;
		}

		// Standalone에서는 복제 Trait이 빠진다. Transform 전체와 복제 정보가 있는 개체를 따로 집계한다.
		FMassEntityQuery Query(Manager->AsShared());
		Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FReplicationTemplateIDFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		FMassExecutionContext Context(*Manager);

		int32 Total = 0;
		int32 Replicated = 0;
		int32 InvalidTransforms = 0;
		int32 Matched = 0;
		uint32 ExampleID = 0;
		Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
		{
			const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
			const auto IDs = Chunk.GetFragmentView<FMassNetworkIDFragment>();
			const auto Templates = Chunk.GetFragmentView<FReplicationTemplateIDFragment>();
			const bool bHasReplication = !IDs.IsEmpty() && !Templates.IsEmpty();
			for (auto It = Chunk.CreateEntityIterator(); It; ++It)
			{
				++Total;
				const FTransform& Transform = Transforms[It].GetTransform();
				const bool bValid = Transform.IsValid();
				InvalidTransforms += bValid ? 0 : 1;
				if (!bHasReplication || !IDs[It].NetID.IsValid())
				{
					continue;
				}
				++Replicated;
				const uint32 ID = IDs[It].NetID.GetValue();
				if (ExampleID == 0)
				{
					ExampleID = ID;
				}
				if (ID == Target)
				{
					++Matched;
					UE_LOG(LogACMass, Display, TEXT("%s Event=Entity NetID=%u Template=%llu Pos=(%s) YawDeg=%.3f Valid=%d"),
						*WorldLabel(World), ID, Templates[It].ID.GetHash64(), *Transform.GetLocation().ToString(),
						bValid ? Transform.Rotator().Yaw : 0.0, int32(bValid));
				}
			}
		});

		// 서버 Bubble은 송신 후보, 원격 Bubble은 수신한 항목이다. 목록 크기만으로 도착 여부를 판단할 수 없다.
		int32 Bubbles = 0;
		int32 Items = 0;
		for (TActorIterator<AACMassClientBubbleInfo> Bubble(World); Bubble; ++Bubble)
		{
			const auto& Handler = Bubble->GetHandler();
			const auto Agents = Handler.GetDebugAgents();
			const int32 ClientIndex = Handler.GetDebugClientIndex();
			++Bubbles;
			Items += Agents.Num();
			const FACMassAgentItem* Found = Target == 0 ? nullptr : Agents.FindByPredicate(
				[Target](const FACMassAgentItem& Item) { return Item.Agent.GetNetID().GetValue() == Target; });
			UE_LOG(LogACMass, Display, TEXT("%s Event=Bubble Client=%d Name=%s Owner=%s Items=%d Target=%u Found=%d"),
				*WorldLabel(World), ClientIndex, *Bubble->GetName(), *GetNameSafe(Bubble->GetOwner()), Agents.Num(), Target, int32(Found != nullptr));
			if (Found)
			{
				LogAgent(World, TEXT("BubblePose"), Found->Agent, ClientIndex);
			}
		}
		UE_LOG(LogACMass, Display, TEXT("%s Event=Summary Transforms=%d Replicated=%d InvalidTransforms=%d Bubbles=%d Items=%d ExampleID=%u Target=%u Matches=%d"),
			*WorldLabel(World), Total, Replicated, InvalidTransforms, Bubbles, Items, ExampleID, Target, Matched);
	}

	static FAutoConsoleCommandWithWorldAndArgs DumpCommand(
		TEXT("ac.Mass.Dump"), TEXT("월드·연결별 Mass 수량을 조회한다. ID를 지정하면 실제 좌표와 복제 좌표도 출력한다."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Dump));

	static FAutoConsoleCommand TraceCommand(
		TEXT("ac.Mass.TraceID"), TEXT("한 NetworkID의 복제 이벤트를 추적한다. 인자 생략 시 현재 ID 확인, 0으로 해제."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&SetTraceID));
}

#endif
