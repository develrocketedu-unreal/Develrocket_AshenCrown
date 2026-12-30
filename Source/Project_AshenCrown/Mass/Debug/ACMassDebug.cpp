#include "ACMassDebug.h"
#if WITH_EDITOR
#include "ACMassEditorStats.h"
#endif

#if !UE_BUILD_SHIPPING

#include "ACMassSignals.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameStateBase.h"
#include "HAL/FileManager.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "MassRepresentationFragments.h"
#include "MassSpawner.h"
#include "TimerManager.h"
#include "Project_AshenCrown/Mass/Animation/ACMassAnimationTrait.h"
#include "Project_AshenCrown/Mass/Combat/ACMassCombatSubsystem.h"
#include "Project_AshenCrown/Mass/Replication/ACMassReplicationSubsystem.h"
#include "Project_AshenCrown/Mass/Stats/ACMassStatTrait.h"
#include "Project_AshenCrown/Mass/Visualization/ACMassImpostorComponent.h"
#include "HAL/IConsoleManager.h"
#include "Mass/EntityFragments.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"
#include "MassEntityUtils.h"
#include "MassExecutionContext.h"
#include "MassNetworkFragments.h"
#include "MassSpawnerTypes.h"
#include "MassVisualizer.h"
#include "Materials/MaterialInterface.h"
#include "Project_AshenCrown/Mass/Replication/ACMassClientBubble.h"

DEFINE_LOG_CATEGORY(LogACMass);

namespace AC::Mass::Debug
{
	// 단일 프로세스 PIE의 여러 월드에서 공유하는 NetworkID 필터
	static uint32 TraceID = 0;

	static TAutoConsoleVariable<int32> Audit(TEXT("ac.Mass.Audit"), 0,
		TEXT("근접 ID 대조·공격 예고 시각 계측. 추가 대역폭 사용. 서버와 클라이언트에서 1로 활성화"));

	bool IsAuditEnabled()
	{
		return Audit.GetValueOnGameThread() != 0;
	}

	uint32 GetTraceID()
	{
		return TraceID;
	}

	static const TCHAR* NetModeName(const UWorld* World)
	{
		if (World)
		{
			switch (World->GetNetMode())
			{
			case NM_Standalone: return TEXT("Standalone");
			case NM_DedicatedServer: return TEXT("Dedicated");
			case NM_ListenServer: return TEXT("Listen");
			case NM_Client: return TEXT("Client");
			default: break;
			}
		}
		return TEXT("None");
	}

	FString WorldLabel(const UWorld* World)
	{
		return FString::Printf(TEXT("World=%s Mode=%s Frame=%llu"), *GetNameSafe(World), NetModeName(World), GFrameCounter);
	}

	static FString MotionName(const EACMassMotion Motion)
	{
		const FString Name = StaticEnum<EACMassMotion>()->GetNameStringByValue(int64(Motion));
		return Name.IsEmpty() ? FString::Printf(TEXT("Unknown(%u)"), uint32(Motion)) : Name;
	}

	static FString DescribeAgent(const TCHAR* Event, const FACMassReplicatedAgent& Agent, int32 ClientIndex)
	{
		const FReplicatedAgentPositionYawData& Pose = Agent.GetPositionYaw();
		// 복제 좌표와 실제 Transform을 비교하기 위한 Yaw 각도의 부호 범위 통일
		const float YawDegrees = FRotator3f::NormalizeAxis(FMath::RadiansToDegrees(Pose.GetYaw()));
		return FString::Printf(TEXT("Event=%s Client=%d NetID=%u Template=%llu Pos=(%s) YawDeg=%.3f Locomotion=%s ActionStart=%.3f ActionIndex=%u HealthByte=%u"),
			Event, ClientIndex, Agent.GetNetID().GetValue(), Agent.GetTemplateID().GetHash64(),
			*Pose.GetPosition().ToString(), YawDegrees, *MotionName(EACMassMotion(Agent.Locomotion)), Agent.ActionStartSeconds,
			uint32(Agent.ActionClip), uint32(Agent.HealthByte));
	}

	void LogAgent(const UWorld* World, const TCHAR* Event, const FACMassReplicatedAgent& Agent, int32 ClientIndex)
	{
		UE_LOG(LogACMass, Display, TEXT("%s %s"), *WorldLabel(World), *DescribeAgent(Event, Agent, ClientIndex));
	}

	// 잘못된 값이 다른 개체를 가리키지 않도록 부호·소수점·uint32 범위 초과 입력 거부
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

	/** 한 번의 조회에만 사용하는 수치와 출력 문자열, 엔티티나 청크 뷰는 보관 대상에서 제외 */
	struct FSnapshot
	{
		int32 Total = 0;
		int32 Replicated = 0;
		int32 InvalidTransforms = 0;
		int32 DuplicateIDs = 0;
		uint32 ExampleID = 0;
		int32 Matches = 0;
		int32 Requests = 0;
		int32 HealthEntities = 0;
		int32 Showcase = 0;
		int32 MissingPlayback = 0;
		TMap<FName, int32> Clips;
		int32 Blends = 0;
		int32 InvalidClips = 0;
		int32 OffLOD = 0;
		int32 StaticRepresentations = 0;
		int32 Instances = 0;
		int32 Impostors = 0;
		int32 Bubbles = 0;
		int32 Items = 0;
		int32 FoundIn = 0;
		int32 Waiting = 0;
		int32 HeldSlots = 0;
		int32 CombatMissing = 0;
		int32 RemoteMissing = 0;
		int32 ActiveWarnings = 0;
		FString TargetState;
		TArray<FString> Lines;

		void Hint(const TCHAR* Code, const TCHAR* Message)
		{
			Lines.Add(FString::Printf(TEXT("Event=Hint Code=%s %s"), Code, Message));
		}
	};

	static bool IsPlayableWorld(const UWorld* World)
	{
		if (!IsInGameThread() || !IsValid(World) || !World->IsGameWorld() || World->bIsTearingDown)
		{
			UE_LOG(LogACMass, Display, TEXT("플레이 중인 게임 월드의 콘솔에서 실행하세요."));
			return false;
		}
		return true;
	}

	// 독립 실행의 복제 정보 생략과 전용 서버의 표시 정보 생략을 고려한 선택적 조회
	static void ReadEntities(FMassEntityManager& Manager, const uint32 Target, FSnapshot& Out)
	{
		FMassEntityQuery Query(Manager.AsShared());
		Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
		Query.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FReplicationTemplateIDFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FMassRepresentationLODFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FACMassAnimationRequestFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FACMassAnimationFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FACMassLocomotionSampleFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddConstSharedRequirement<FACMassAnimationParameters>(EMassFragmentPresence::Optional);
		Query.AddRequirement<FACMassHealthFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddRequirement<FACMassCombatFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
		Query.AddConstSharedRequirement<FACMassStatParameters>(EMassFragmentPresence::Optional);
		FMassExecutionContext Context(Manager);
		TSet<uint32> SeenIDs;
		Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
		{
			const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
			const auto IDs = Chunk.GetFragmentView<FMassNetworkIDFragment>();
			const auto Templates = Chunk.GetFragmentView<FReplicationTemplateIDFragment>();
			const auto Reps = Chunk.GetFragmentView<FMassRepresentationFragment>();
			const auto LODs = Chunk.GetFragmentView<FMassRepresentationLODFragment>();
			const auto Requests = Chunk.GetFragmentView<FACMassAnimationRequestFragment>();
			const auto Playback = Chunk.GetFragmentView<FACMassAnimationFragment>();
			const auto Samples = Chunk.GetFragmentView<FACMassLocomotionSampleFragment>();
			const auto* Settings = Chunk.GetConstSharedFragmentPtr<FACMassAnimationParameters>();
			const auto Health = Chunk.GetFragmentView<FACMassHealthFragment>();
			const auto Combat = Chunk.GetFragmentView<FACMassCombatFragment>();
			const auto* Stats = Chunk.GetConstSharedFragmentPtr<FACMassStatParameters>();
			Out.HealthEntities += Health.Num();
			const bool bHasAttack = Settings && Settings->FindClip(TEXT("Attack")) != INDEX_NONE;
			Out.Requests += Requests.Num();
			if (Settings && Settings->Mode == EACMassMotion::Showcase)
			{
				Out.Showcase += Requests.Num();
			}
			if (Playback.IsEmpty())
			{
				Out.MissingPlayback += Requests.Num();
			}
			for (auto It = Chunk.CreateEntityIterator(); It; ++It)
			{
				++Out.Total;
				const FTransform& Transform = Transforms[It].GetTransform();
				const uint32 ID = !IDs.IsEmpty() && IDs[It].NetID.IsValid() ? IDs[It].NetID.GetValue() : 0;
				const bool bValid = Transform.IsValid();
				Out.InvalidTransforms += int32(!bValid);
				if (!bValid && Out.InvalidTransforms == 1)
				{
					Out.Lines.Add(FString::Printf(TEXT("Event=InvalidTransform NetID=%u LocalIndex=%d"), ID, Chunk.GetEntity(It).Index));
				}
				Out.OffLOD += !LODs.IsEmpty() && LODs[It].LOD == EMassLOD::Off;
				Out.StaticRepresentations += !Reps.IsEmpty() && Reps[It].CurrentRepresentation == EMassRepresentationType::StaticMeshInstance;
				// 잘못된 수신 인덱스로 이동 동작에 복귀한 경우에도 설정 불일치 감지
				if (!Requests.IsEmpty() && Requests[It].ActionStartSeconds > 0.f && (!Settings ||
					(Requests[It].ActionClip == FACMassAnimationRequestFragment::DefaultAttack
						? !bHasAttack : Requests[It].ActionClip >= Settings->NumClips())))
				{
					++Out.InvalidClips;
				}
				else if (!Playback.IsEmpty())
				{
					const int32 Clip = int32(Playback[It].Clip);
					if (Settings && Clip < Settings->NumClips() && FMath::IsFinite(Playback[It].Phase)
						&& Playback[It].Phase >= 0.f && Playback[It].Phase < 1.f)
					{
						++Out.Clips.FindOrAdd(Settings->GetKey(Clip));
					}
					else
					{
						++Out.InvalidClips;
					}
				}
				if (ID == 0)
				{
					continue;
				}

				bool bSeen = false;
				SeenIDs.Add(ID, &bSeen);
				Out.DuplicateIDs += int32(bSeen);
				if (bSeen && Out.DuplicateIDs == 1)
				{
					Out.Lines.Add(FString::Printf(TEXT("Event=DuplicateID NetID=%u LocalIndex=%d"), ID, Chunk.GetEntity(It).Index));
				}
				if (!Templates.IsEmpty())
				{
					++Out.Replicated;
					if (Out.ExampleID == 0)
					{
						Out.ExampleID = ID;
					}
				}
				if (ID != Target)
				{
					continue;
				}

				// 전체 월드 집계와 분리해 지정한 개체만 좌표·표시·동작을 문자열로 변환
				++Out.Matches;
				Out.TargetState = FString::Printf(TEXT("NetID=%u Template=%llu Pos=(%s) YawDeg=%.3f Valid=%d"),
					ID, Templates.IsEmpty() ? uint64(0) : Templates[It].ID.GetHash64(), *Transform.GetLocation().ToString(),
					bValid ? Transform.Rotator().Yaw : 0.0, int32(bValid));
				if (Stats)
				{
					Out.TargetState.Appendf(TEXT(" MaxHealth=%.2f"), Stats->Stats.MaxHealth);
					if (!Combat.IsEmpty())
					{
						Out.TargetState.Appendf(TEXT(" HealthByte=%u Dead=%d"), uint32(Combat[It].HealthByte), int32(Combat[It].IsDead()));
					}
					if (!Health.IsEmpty())
					{
						Out.TargetState.Appendf(TEXT(" Health=%.2f"), Health[It].Health);
					}
				}
				if (!Reps.IsEmpty())
				{
					Out.TargetState += TEXT(" Representation=") + UEnum::GetValueAsString(Reps[It].CurrentRepresentation);
				}
				if (!LODs.IsEmpty())
				{
					Out.TargetState.Appendf(TEXT(" LOD=%s Visibility=%s Significance=%.3f"),
						*UEnum::GetValueAsString(LODs[It].LOD.GetValue()), *UEnum::GetValueAsString(LODs[It].Visibility), LODs[It].LODSignificance);
				}
				if (!Samples.IsEmpty())
				{
					Out.TargetState.Appendf(TEXT(" SpeedCmSec=%.2f"), Samples[It].FilteredSpeed);
				}
				if (!Requests.IsEmpty())
				{
					Out.TargetState.Appendf(TEXT(" ConfigMode=%s Locomotion=%s ActionStart=%.3f ActionIndex=%u"),
						Settings ? *MotionName(Settings->Mode) : TEXT("Missing"), *MotionName(Requests[It].Locomotion), Requests[It].ActionStartSeconds, uint32(Requests[It].ActionClip));
				}
				else
				{
					Out.TargetState += TEXT(" Animation=None");
				}
				if (!Playback.IsEmpty())
				{
					Out.TargetState.Appendf(TEXT(" Clip=%s Phase=%.3f"), Settings ? *Settings->GetKey(Playback[It].Clip).ToString() : TEXT("Missing"), Playback[It].Phase);
				}
				Out.Lines.Add(TEXT("Event=Entity ") + Out.TargetState);
			}
		});
	}

	// 스포너 설정 수량과 실제 생성 수량은 배율·지연 생성·개체 제거에 따라 차이 발생 가능
	static void ReadVisualization(UWorld* World, FSnapshot& Out, const bool bDetail)
	{
		if (bDetail)
		{
			for (TActorIterator<AMassSpawner> Spawner(World); Spawner; ++Spawner)
			{
				Out.Lines.Add(FString::Printf(TEXT("Event=Spawner Name=%s Configured=%d Scale=%.2f"),
					*Spawner->GetActorNameOrLabel(), Spawner->GetCount(), Spawner->GetSpawningCountScale()));
			}
		}
		// GPU 컬링 전 등록 수 집계, LOD 전환 프레임에는 이전 메시와 새 메시의 중복 가능성
		int64 Triangles = 0;
		for (TActorIterator<AMassVisualizer> Visualizer(World); Visualizer; ++Visualizer)
		{
			TInlineComponentArray<UInstancedStaticMeshComponent*> Components(*Visualizer);
			for (const UInstancedStaticMeshComponent* Component : Components)
			{
				const int32 Count = Component->GetInstanceCount();
				Out.Instances += Count;
				if (Component->IsA<UACMassImpostorComponent>())
				{
					Out.Impostors += Count;
				}
				if (bDetail)
				{
					const UStaticMesh* Mesh = Component->GetStaticMesh();
					const int32 PerInstance = Mesh ? Mesh->GetNumTriangles(0) : 0;
					Triangles += int64(Count) * PerInstance;
					Out.Lines.Add(FString::Printf(TEXT("Event=ISM Mesh=%s Material=%s Instances=%d TrianglesPerLOD0=%d"),
						*GetNameSafe(Mesh), *GetNameSafe(Component->GetMaterial(0)), Count, PerInstance));
				}
			}
		}
		if (bDetail)
		{
			Out.Lines.Add(FString::Printf(TEXT("Event=ISMSummary Instances=%d LOD0Triangles=%lld Impostors=%d"),
				Out.Instances, Triangles, Out.Impostors));
		}
	}

	// 서버의 송신 목록과 원격 월드의 수신 목록을 연결별로 구분
	static void ReadBubbles(UWorld* World, const uint32 Target, FSnapshot& Out, const bool bDetail)
	{
		for (TActorIterator<AACMassClientBubbleInfo> Bubble(World); Bubble; ++Bubble)
		{
			const auto& Handler = Bubble->GetHandler();
			const auto Agents = Handler.GetDebugAgents();
			const int32 ClientIndex = Handler.GetDebugClientIndex();
			++Out.Bubbles;
			Out.Items += Agents.Num();
			Out.RemoteMissing += Bubble->GetAuditMissing();
			const FACMassAgentItem* Found = Target == 0 ? nullptr : Agents.FindByPredicate(
				[Target](const FACMassAgentItem& Item) { return Item.Agent.GetNetID().GetValue() == Target; });
			Out.FoundIn += int32(Found != nullptr);
			if (bDetail)
			{
				Out.Lines.Add(FString::Printf(TEXT("Event=Bubble Client=%d Name=%s Owner=%s Items=%d Target=%u Found=%d"),
					ClientIndex, *Bubble->GetName(), *GetNameSafe(Bubble->GetOwner()), Agents.Num(), Target, int32(Found != nullptr)));
				Out.Lines.Add(Bubble->GetAuditSummary());
				if (Found)
				{
					Out.Lines.Add(DescribeAgent(TEXT("BubblePose"), Found->Agent, ClientIndex));
				}
			}
#if UE_REPLICATION_COMPILE_SERVER_CODE
			if (Bubble->HasAuthority())
			{
				const auto& Stats = Handler.Budget.GetStats();
				Out.Waiting += Stats.Waiting;
				Out.CombatMissing += Stats.CombatMissing;
				Out.HeldSlots += Handler.Budget.HeldSlots();
				if (bDetail)
				{
					const auto& Limits = Bubble->GetLimits();
					const auto& State = Bubble->GetDebugState();
					Out.Lines.Add(FString::Printf(TEXT("Event=Budget Client=%d Cap=%d Candidates=%d Selected=%d Combat=%d Important=%d Waiting=%d HeldSlots=%d PeakOverflow=%d PeakAdds=%d PeakChecks=%d PeakChanged=%d Deltas=%d DeltaBytes=%lld PeakDeltaBytes=%lld"),
						ClientIndex, Limits.Capacity, Stats.Candidates, Stats.Selected, Stats.Combat,
						Stats.Important, Stats.Waiting, Handler.Budget.HeldSlots(), Stats.PeakOverflow, Stats.PeakAdds, Stats.PeakChecks, Stats.PeakChanged, State.WrittenDeltas,
						(State.WrittenBits + 7) / 8, (State.PeakDeltaBits + 7) / 8));
					Out.Lines.Add(FString::Printf(TEXT("Event=Policy Client=%d Normal=%d Target=%d CombatReserve=%d Swap=%d Retires=%d Delayed=%d ")
						TEXT("CombatMissing=%d MissingID=%u PeakCombatMissing=%d PeakHeld=%d OldestWaitMs=%.1f PeakWaitMs=%.1f PeakConfirmMs=%.1f ")
						TEXT("AddsLimit=%d PoseLimit=%d LastBytes=%d BurstPlans=%d ThrottledPlans=%d PreloadPlans=%d"),
						ClientIndex, Limits.NormalTarget(), Stats.Target, Limits.CombatReserve, Limits.SwapBatch, Stats.PlannedRetires,
						Stats.Delayed, Stats.CombatMissing, Stats.MissingID, Stats.PeakCombatMissing, Stats.PeakHeld, Stats.OldestWaitMs,
						Stats.PeakWaitMs, Stats.PeakConfirmMs, Stats.AddLimit, Stats.CheckLimit, Stats.LastBytes, Stats.BurstPlans, Stats.ThrottledPlans, Stats.PreloadPlans));
					if (Stats.Candidates > Limits.Capacity)
					{
						Out.Lines.Add(FString::Printf(TEXT("Event=Hint Code=ConnectionLimit Client=%d 후보 %d개 중 연결 한도 %d개 적용, 거리와 전투 우선순위 확인"),
							ClientIndex, Stats.Candidates, Limits.Capacity));
					}
				}
			}
#endif
		}
	}

	// 관측한 현상과 점검할 설정을 연결하고 네트워크 역할에 따른 정상적인 생략은 별도 안내
	static void AddHints(const UWorld& World, const uint32 Target, FSnapshot& Data)
	{
		const bool bDedicated = World.IsNetMode(NM_DedicatedServer);
		if (Data.Total == 0)
		{
			Data.Hint(TEXT("NoEntities"), World.IsNetMode(NM_Client)
				? TEXT("수신 엔티티 없음. 서버의 연결별 Items, 복제 거리, 양쪽 Entity Config 등록 확인")
				: TEXT("Transform 보유 개체 없음. Spawner 로딩, Count, Entity Types와 생성기 확인"));
		}
		if (Data.InvalidTransforms || Data.DuplicateIDs)
		{
			Data.Hint(TEXT("EntityData"), TEXT("잘못된 Transform 또는 중복 NetworkID 발견. 이동 처리와 생성·제거 순서 확인"));
		}
		if (Target && !Data.Matches)
		{
			if (World.IsNetMode(NM_Standalone))
			{
				Data.Hint(TEXT("Standalone"), TEXT("독립 실행에서는 복제용 ID 생략 가능. ID 없이 전체 수량 조회"));
			}
			else
			{
				Data.Hint(TEXT("TargetAbsent"), Data.FoundIn
					? TEXT("복제 목록에만 대상 존재. 생성 시점과 TemplateID 등록 확인")
					: TEXT("이 월드에 대상 없음. 상대 월드에서 같은 ID의 생존 여부와 연결별 Found 확인"));
			}
		}
		if (Target && Data.Matches && Data.Bubbles && !Data.FoundIn)
		{
			Data.Hint(TEXT("OutsideBubble"), TEXT("현재 복제 목록에 대상 없음. 연결별 후보, 전송 한도와 대기 수 확인"));
		}
		if (Data.HeldSlots)
		{
			Data.Hint(TEXT("PendingRemoval"), TEXT("삭제 확인 대기 중. HeldSlots가 지속되면 양쪽 목록과 연결 상태 확인"));
		}
		if (bDedicated)
		{
			Data.Hint(TEXT("Dedicated"), TEXT("전용 서버에서 재생 상태와 렌더링 등록 0개는 정상"));
		}
		else if (Data.StaticRepresentations && !Data.Instances)
		{
			Data.Hint(TEXT("NoInstances"), TEXT("ISM을 선택했으나 등록 수 0개. 다음 프레임에 재조회 후 시각화 프로세서와 메시 설정 확인"));
		}
		if (Data.OffLOD)
		{
			Data.Hint(TEXT("OffLOD"), TEXT("표시 LOD가 Off인 개체 존재. 거리와 LOD별 수량 제한 확인"));
		}
		if ((!bDedicated && Data.MissingPlayback) || Data.InvalidClips)
		{
			Data.Hint(TEXT("AnimationData"), TEXT("재생 상태 누락 또는 잘못된 클립 번호 발견. AC Mass Animation Trait과 재질 구성 확인"));
		}
		if (Data.Total && !Data.Requests)
		{
			Data.Hint(TEXT("NoAnimationTrait"), TEXT("동작 요청 데이터 없음. 애니메이션을 쓰는 구성이라면 AC Mass Animation Trait 확인"));
		}
		if (Data.Requests && !bDedicated)
		{
			const IConsoleVariable* Mode = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Mass.Anim.Mode"));
			const IConsoleVariable* Phase = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Mass.Anim.Phase"));
			const int32 Override = Mode ? Mode->GetInt() : -1;
			const float Fixed = Phase ? Phase->GetFloat() : -1.f;
			const IConsoleVariable* Preview = IConsoleManager::Get().FindConsoleVariable(TEXT("ac.Mass.Anim.Clip"));
			const int32 PreviewIndex = Preview ? Preview->GetInt() : -1;
			Data.Lines.Add(FString::Printf(TEXT("Event=PlaybackConfig Showcase=%d Override=%d FixedPhase=%.3f PreviewIndex=%d"),
				Data.Showcase, Override, Fixed, PreviewIndex));
			if (PreviewIndex >= 0)
			{
				Data.Hint(TEXT("ClipOverride"), TEXT("베이크 인덱스 미리 보기 설정 중. ac.Mass.Anim.Clip -1 로 해제"));
			}
			if (Override >= 0 && Override <= int32(EACMassMotion::Showcase))
			{
				Data.Hint(TEXT("ModeOverride"), TEXT("개발용 강제 동작 적용 중. ac.Mass.Anim.Mode -1 로 설정 복원"));
			}
			else if (Data.Showcase)
			{
				Data.Hint(TEXT("Showcase"), TEXT("시연 모드 사용 중. 실제 이동 연동 시 설정의 Mode를 BySpeed로 변경"));
			}
			if (Fixed >= 0.f && Fixed < 1.f)
			{
				Data.Hint(TEXT("FixedPhase"), TEXT("반복 동작의 재생 위치 고정 중. ac.Mass.Anim.Phase -1 로 재생 재개"));
			}
		}
	}

	// Mass 갱신 중에는 조회를 건너뛰고 다음 표본에서 재시도
	static bool Capture(UWorld* World, const uint32 Target, const bool bDetail, FSnapshot& Data)
	{
		FMassEntityManager* Manager = UE::Mass::Utils::GetEntityManager(World);
		if (!Manager || Manager->IsProcessing() || Manager->IsFlushingCommands())
		{
			return false;
		}
		ReadEntities(*Manager, Target, Data);
		if (const auto* System = World->GetSubsystem<UACMassReplicationSubsystem>())
		{
			Data.Blends = System->GetBlendCount();
		}
		Data.Clips.KeySort(FNameLexicalLess{});
		for (const auto& Entry : Data.Clips)
		{
			Data.Lines.Add(FString::Printf(TEXT("Event=Clip Key=%s Count=%d"), *Entry.Key.ToString(), Entry.Value));
		}
		ReadVisualization(World, Data, bDetail);
		ReadBubbles(World, Target, Data, bDetail);
		if (const auto* Signals = World->GetSubsystem<UACMassSignals>())
		{
			Data.ActiveWarnings = Signals->GetLocalWarnings().Num();
			if (bDetail)
			{
				Data.Lines.Add(Signals->GetDiagnostics());
			}
		}
		return true;
	}

#if WITH_EDITOR
	// 디버그 덤프와 같은 기준으로 계산하며 Mass 처리 도중에는 조회 생략
	FString GetEditorStats(UWorld* World)
	{
		if (!IsValid(World) || World->bIsTearingDown)
		{
			return FString();
		}

		FSnapshot Data;
		if (!Capture(World, 0, false, Data))
		{
			return FString::Printf(TEXT("%s · Mass 초기화 또는 처리 중"), *GetNameSafe(World));
		}

		return FString::Printf(TEXT("%s (%s)  |  엔티티 %d · 연결 %d개 전송 목록 합계 %d · 보간 %d\n")
			TEXT("등록 %d (임포스터 %d) · LOD 제외 %d · 재생 종류 %d · 잘못된 위치 %d / 클립 %d · 중복 ID %d"),
			*GetNameSafe(World), NetModeName(World), Data.Total, Data.Bubbles, Data.Items, Data.Blends,
			Data.Instances, Data.Impostors, Data.OffLOD, Data.Clips.Num(), Data.InvalidTransforms, Data.InvalidClips, Data.DuplicateIDs);
	}
#endif

	static FString Summary(const FSnapshot& Data, const uint32 Target)
	{
		return FString::Printf(TEXT("Transforms=%d Replicated=%d InvalidTransforms=%d Bubbles=%d Items=%d ExampleID=%u Target=%u Matches=%d ")
			TEXT("DuplicateIDs=%d FoundIn=%d Waiting=%d HeldSlots=%d CombatMissing=%d RemoteMissing=%d ActiveWarnings=%d ISM=%d Impostors=%d OffLOD=%d AnimEntities=%d Idle=%d Walk=%d Jog=%d Attack=%d InvalidClips=%d ActiveBlends=%d ClipTypes=%d HealthEntities=%d"),
			Data.Total, Data.Replicated, Data.InvalidTransforms, Data.Bubbles, Data.Items, Data.ExampleID, Target, Data.Matches,
			Data.DuplicateIDs, Data.FoundIn, Data.Waiting, Data.HeldSlots, Data.CombatMissing, Data.RemoteMissing, Data.ActiveWarnings, Data.Instances, Data.Impostors, Data.OffLOD,
			Data.Requests, Data.Clips.FindRef(TEXT("Idle")), Data.Clips.FindRef(TEXT("Walk")), Data.Clips.FindRef(TEXT("Jog")),
			Data.Clips.FindRef(TEXT("Attack")), Data.InvalidClips, Data.Blends, Data.Clips.Num(), Data.HealthEntities);
	}

	static double ServerClock(const UWorld* World)
	{
		const AGameStateBase* State = World->GetGameState();
		return State ? State->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
	}

	// 콘솔에서 파일 경로를 받지 않고 고유한 이름으로 Saved 하위에만 기록
	static void SaveReport(UWorld* World, const uint32 Target, const FSnapshot& Data)
	{
		FString Text = FString::Join(Data.Lines, LINE_TERMINATOR);
		if (const auto* Owner = World->GetSubsystem<UACMassReplicationSubsystem>(); Owner && !Owner->DebugWatch.Samples.IsEmpty())
		{
			Text += LINE_TERMINATOR TEXT("[Last Watch]") LINE_TERMINATOR;
			Text += FString::Join(Owner->DebugWatch.Samples, LINE_TERMINATOR);
		}
		const FString Folder = FPaths::ProjectSavedDir() / TEXT("MassDiagnostics");
		const FString Scope = Target ? FString::Printf(TEXT("ID%u"), Target) : TEXT("All");
		const FString File = FString::Printf(TEXT("Mass-%s-%s-%s-%s.txt"), NetModeName(World), *Scope,
			*FDateTime::UtcNow().ToString(TEXT("%Y%m%d-%H%M%S")),
			*FGuid::NewGuid().ToString(EGuidFormats::Digits));
		const FString Path = FPaths::ConvertRelativePathToFull(Folder / File);
		if (IFileManager::Get().MakeDirectory(*Folder, true)
			&& FFileHelper::SaveStringToFile(Text, *Path, FFileHelper::EEncodingOptions::ForceUTF8WithoutBOM))
		{
			UE_LOG(LogACMass, Display, TEXT("Event=ReportSaved Path=%s"), *Path);
		}
		else
		{
			UE_LOG(LogACMass, Warning, TEXT("Event=ReportFailed Path=%s 저장 폴더의 쓰기 권한과 여유 공간을 확인하세요."), *Path);
		}
	}

	static void Inspect(const TArray<FString>& Args, UWorld* World, const bool bSave)
	{
		if (!IsPlayableWorld(World))
		{
			return;
		}
		uint32 Target = 0;
		if (Args.Num() > 1 || (Args.Num() == 1 && (!ParseID(Args[0], Target) || Target == 0)))
		{
			UE_LOG(LogACMass, Display, TEXT("사용법: ac.Mass.%s [양의 NetworkID]"), bSave ? TEXT("Report") : TEXT("Dump"));
			return;
		}

		FSnapshot Data;
		if (!Capture(World, Target, true, Data))
		{
			UE_LOG(LogACMass, Display, TEXT("%s Event=Busy Mass 초기화 또는 처리 중입니다. 잠시 후 다시 조회하세요."), *WorldLabel(World));
			return;
		}
		AddHints(*World, Target, Data);
		Data.Lines.Add(FString::Printf(TEXT("Event=Summary %s ServerSec=%.3f"), *Summary(Data, Target), ServerClock(World)));
		const FString Prefix = WorldLabel(World) + TEXT(" ");
		for (FString& Line : Data.Lines)
		{
			Line = Prefix + Line;
			UE_LOG(LogACMass, Display, TEXT("%s"), *Line);
		}
		if (bSave)
		{
			SaveReport(World, Target, Data);
		}
	}

	static void Watch(const TArray<FString>& Args, UWorld* World)
	{
		if (!IsPlayableWorld(World))
		{
			return;
		}
		auto* Owner = World->GetSubsystem<UACMassReplicationSubsystem>();
		if (!Owner)
		{
			UE_LOG(LogACMass, Warning, TEXT("%s Event=WatchUnavailable 월드 서브시스템을 확인하세요."), *WorldLabel(World));
			return;
		}
		FWatch& Session = Owner->DebugWatch;
		FTimerManager& Timers = World->GetTimerManager();
		if (Args.Num() == 1 && Args[0].Equals(TEXT("off"), ESearchCase::IgnoreCase))
		{
			Timers.ClearTimer(Session.Timer);
			UE_LOG(LogACMass, Display, TEXT("%s Event=WatchStopped Samples=%d"), *WorldLabel(World), Session.Samples.Num());
			return;
		}

		uint32 Target = 0;
		uint32 Seconds = 10;
		if (Args.IsEmpty() || Args.Num() > 2 ||
			(!Args[0].Equals(TEXT("all"), ESearchCase::IgnoreCase) && (!ParseID(Args[0], Target) || Target == 0)) ||
			(Args.Num() == 2 && (!ParseID(Args[1], Seconds) || Seconds < 1 || Seconds > 60)))
		{
			UE_LOG(LogACMass, Display, TEXT("사용법: ac.Mass.Watch <all|양의 NetworkID> [1~60초] 또는 ac.Mass.Watch off"));
			return;
		}

		// 매 프레임 순회하지 않고 관찰을 요청한 월드에서만 초당 두 번, 최대 120개 표본 유지
		Session.Samples.Reset();
		const int32 Limit = int32(Seconds) * 2;
		const FTimerDelegate Tick = FTimerDelegate::CreateWeakLambda(Owner, [Owner, Target, Limit]()
		{
			UWorld* Current = Owner->GetWorld();
			if (!IsValid(Current) || Current->bIsTearingDown)
			{
				return;
			}
			FWatch& Active = Owner->DebugWatch;
			FSnapshot Data;
			const bool bReady = Capture(Current, Target, false, Data);
			const FString Line = FString::Printf(TEXT("%s Event=Watch ServerSec=%.3f %s%s%s"),
				*WorldLabel(Current), ServerClock(Current), bReady ? *Summary(Data, Target) : TEXT("Busy=1"),
				Data.TargetState.IsEmpty() ? TEXT("") : TEXT(" "), *Data.TargetState);
			Active.Samples.Add(Line);
			UE_LOG(LogACMass, Display, TEXT("%s"), *Line);
			if (Active.Samples.Num() >= Limit)
			{
				Current->GetTimerManager().ClearTimer(Active.Timer);
				UE_LOG(LogACMass, Display, TEXT("%s Event=WatchComplete Samples=%d"), *WorldLabel(Current), Limit);
			}
		});
		FTimerManagerTimerParameters Params;
		Params.bLoop = true;
		Params.bMaxOncePerFrame = true;
		Timers.SetTimer(Session.Timer, Tick, 0.5f, Params);
		UE_LOG(LogACMass, Display, TEXT("%s Event=WatchStarted Target=%u Seconds=%u"), *WorldLabel(World), Target, Seconds);
	}

	static void CombatCommand(const TArray<FString>& Args, UWorld* World)
	{
		auto* Combat = World ? World->GetSubsystem<UACMassCombatSubsystem>() : nullptr;
		if (!Combat) return;
		uint32 ID = 0;
		float Amount = 0.f;
		bool bAccepted = false;
		if (Args.Num() == 3 && (Args[0] == TEXT("damage") || Args[0] == TEXT("heal")) &&
			ParseID(Args[1], ID) && LexTryParseString(Amount, *Args[2]))
		{
			const auto Effect = Args[0] == TEXT("damage") ? EACMassHealthEffect::Damage : EACMassHealthEffect::Heal;
			bAccepted = Combat->QueueEffectByNetworkID(ID, Effect, Amount);
		}
		else if (Args.Num() == 7 && Args[0] == TEXT("area"))
		{
			FVector Center;
			float Radius, HalfHeight;
			if (LexTryParseString(Center.X, *Args[1]) && LexTryParseString(Center.Y, *Args[2]) &&
				LexTryParseString(Center.Z, *Args[3]) && LexTryParseString(Radius, *Args[4]) &&
				LexTryParseString(HalfHeight, *Args[5]) && LexTryParseString(Amount, *Args[6]))
			{
				bAccepted = Combat->QueueAreaEffect(Center, Radius, HalfHeight, EACMassHealthEffect::Damage, Amount);
			}
		}
		UE_LOG(LogACMass, Display, TEXT("%s Event=CombatRequest Accepted=%d Args=%s"),
			*WorldLabel(World), int32(bAccepted), *FString::Join(Args, TEXT(" ")));
	}

	static FAutoConsoleCommandWithWorldAndArgs CombatConsoleCommand(
		TEXT("ac.Mass.Combat"), TEXT("서버 전투 요청. damage|heal <NetworkID> <양> 또는 area <X> <Y> <Z> <반경> <높이 허용차> <피해>"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&CombatCommand));

	static FAutoConsoleCommandWithWorldAndArgs DumpCommand(
		TEXT("ac.Mass.Dump"), TEXT("월드·연결·애니메이션 상태와 점검 항목 조회. 선택 인자는 NetworkID"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { Inspect(Args, World, false); }));

	static FAutoConsoleCommandWithWorldAndArgs ReportCommand(
		TEXT("ac.Mass.Report"), TEXT("현재 상태와 최근 관찰 기록을 Saved/MassDiagnostics에 저장. 선택 인자는 NetworkID"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateLambda([](const TArray<FString>& Args, UWorld* World) { Inspect(Args, World, true); }));

	static FAutoConsoleCommandWithWorldAndArgs WatchCommand(
		TEXT("ac.Mass.Watch"), TEXT("월드별 단기 관찰. ac.Mass.Watch <all|NetworkID> [초] 또는 ac.Mass.Watch off"),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&Watch));

	static FAutoConsoleCommand TraceCommand(
		TEXT("ac.Mass.TraceID"), TEXT("특정 NetworkID의 복제 이벤트 추적. 인자 생략 시 현재 ID 확인, 0으로 해제"),
		FConsoleCommandWithArgsDelegate::CreateStatic(&SetTraceID));
}

#endif
