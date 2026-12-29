#include "ACMassAnimationProcessor.h"

#include "ACMassAnimationTrait.h"
#include "Engine/World.h"
#include "GameFramework/GameStateBase.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassExecutionContext.h"
#include "MassNetworkFragments.h"
#include "MassRepresentationFragments.h"
#include "MassReplicationProcessor.h"
#include "MassRepresentationSubsystem.h"
#include "MassUpdateISMProcessor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

namespace AC::Mass::Animation
{
#if !UE_BUILD_SHIPPING
	static TAutoConsoleVariable<int32> ModeOverride(TEXT("ac.Mass.Anim.Mode"), -1,
		TEXT("-1: 설정값, 0: 대기, 1: 걷기, 2: 달리기, 3: 공격 반복, 4: 속도 기반, 5: 동작 비교"));
	static TAutoConsoleVariable<float> FixedPhase(TEXT("ac.Mass.Anim.Phase"), -1.f,
		TEXT("0 이상 1 미만이면 동작을 해당 비율에 고정한다. -1로 재생을 재개한다."));
	static TAutoConsoleVariable<int32> LogPlayback(TEXT("ac.Mass.Anim.Log"), 0,
		TEXT("1이면 동작별 개체 수와 이번 프레임의 ISM 제출 수를 1초마다 출력한다."));
#endif

	static EACMassMotion SampleLocomotion(FACMassLocomotionSampleFragment& State, const FACMassAnimationParameters& Params,
		const FVector2D Location, const float DeltaTime, const float SpeedAlpha, const EACMassMotion Previous)
	{
		// 최초 생성·순간 이동·긴 프레임 직후의 위치 차이를 보행 속도 계산에서 제외
		const double Distance = FVector2D::Distance(Location, State.LastLocation);
		if (!State.bInitialized || Distance > Params.TeleportDistance || DeltaTime > 0.5f)
		{
			State.FilteredSpeed = 0.f;
			State.StationarySeconds = 0.f;
			State.bInitialized = true;
		}
		else if (DeltaTime > UE_SMALL_NUMBER)
		{
			// 짧은 속도 변화는 완화하고 정지 상태가 이어지면 잔여 속도 제거
			State.StationarySeconds = Distance < UE_KINDA_SMALL_NUMBER ? State.StationarySeconds + DeltaTime : 0.f;
			State.FilteredSpeed = State.StationarySeconds >= 0.12f ? 0.f
				: FMath::Lerp(State.FilteredSpeed, float(Distance / DeltaTime), SpeedAlpha);
		}
		State.LastLocation = Location;

		// 경계 속도에서 동작이 반복 전환되지 않도록 진입·이탈 기준 분리
		const float Walk = FMath::Max(0.1f, Params.WalkSpeed);
		const float Jog = FMath::Max(Walk + 1.f, Params.JogSpeed);
		if (State.FilteredSpeed >= Jog * (Previous == EACMassMotion::Jog ? 0.85f : 1.f))
		{
			return EACMassMotion::Jog;
		}
		const float Threshold = Previous == EACMassMotion::Idle ? Walk : Walk * 0.65f;
		return State.FilteredSpeed >= Threshold ? EACMassMotion::Walk : EACMassMotion::Idle;
	}

	static void UpdateMotion(FACMassAnimationFragment& State, const FACMassAnimationParameters& Params,
		const FACMassAnimationRequestFragment& Request, const double Clock, const uint32 Seed,
		const EACMassMotion Mode, const float PreviewPhase)
	{
		const double AttackStartSeconds = Request.AttackStartSeconds;
		const float Rate = FMath::Clamp(Params.PlayRate, 0.05f, 5.f);
		const double AttackTime = (Clock - AttackStartSeconds) * Rate;
		// 서버 공격 시작 시각을 기준으로 늦게 수신한 동작은 중간부터 재생하고 만료된 요청은 제외
		if (AttackStartSeconds > 0.f && AttackTime >= -UE_KINDA_SMALL_NUMBER && Params.DurationSeconds.W > 0. && AttackTime < Params.DurationSeconds.W)
		{
			State.Clip = EACMassMotion::Attack;
			State.Phase = FMath::Clamp(float(AttackTime / Params.DurationSeconds.W), 0.f, 0.99999994f);
			return;
		}

		switch (Mode)
		{
		case EACMassMotion::BySpeed:
			State.Clip = Request.Locomotion <= EACMassMotion::Jog ? Request.Locomotion : EACMassMotion::Idle;
			break;
		case EACMassMotion::Showcase:
			State.Clip = static_cast<EACMassMotion>(Seed % 4u);
			break;
		default:
			State.Clip = Mode <= EACMassMotion::Attack ? Mode : EACMassMotion::Idle;
			break;
		}
		const int32 Index = int32(State.Clip);
		const double Duration = FMath::Max(Params.DurationSeconds[Index], 0.001);
		// 접속 시점이나 LOD가 바뀌어도 유지되는 서버 시각과 개체별 재생 오프셋
		const double Offset = double(Seed * 2654435761u) / 4294967296.;
		const double Cycles = Clock * Rate / Duration + Offset;
		State.Phase = (PreviewPhase >= 0.f && PreviewPhase < 1.f) ? PreviewPhase :
			FMath::Min(float(Cycles - FMath::FloorToDouble(Cycles)), 0.99999994f);
	}

	static int32 Submit(FMassEntityManager& Manager, FMassLODSignificanceRange& Range, TArray<float>& Buffer)
	{
		// 추가·제거·LOD 전환으로 인스턴스가 재정렬돼도 동작이 뒤섞이지 않도록 엔진의 제출 순서 사용
		if (!ensureMsgf(Range.StaticMeshRefs.Num() == 1 && Range.ISMCSharedDataPtr,
			TEXT("AC Mass Animation expects one mesh per significance range.")))
		{
			return 0;
		}
		const FMassISMCSharedData* Batch = Range.ISMCSharedDataPtr->Find(Range.StaticMeshRefs[0]);
		// 같은 ISM 배치에 이미 입력한 사용자 데이터의 중복 제출 방지
		if (!Batch || !Batch->GetStaticMeshInstanceCustomFloats().IsEmpty())
		{
			return 0;
		}
		const TConstArrayView<FMassEntityHandle> Entities = Batch->GetUpdateInstanceIds();
		if (Entities.IsEmpty())
		{
			return 0;
		}
		// 근거리 VAT와 원거리 임포스터가 공유하는 PerInstanceCustomData 순서(0번 동작 ID, 1번 재생 비율)
		Buffer.Reset(2 * Entities.Num());
		for (const FMassEntityHandle Entity : Entities)
		{
			const FACMassAnimationFragment* State = Manager.GetFragmentDataPtr<FACMassAnimationFragment>(Entity);
			Buffer.Add(State ? float(State->Clip) : 0.f);
			Buffer.Add(State ? State->Phase : 0.f);
		}
		Range.AddBatchedCustomDataFloats(Buffer, {});
		return Entities.Num();
	}
}

UACMassLocomotionProcessor::UACMassLocomotionProcessor()
	: EntityQuery(*this)
{
	ExecutionFlags = int32(EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone);
	// 같은 프레임의 복제 데이터에 이동 동작을 담기 위해 복제 프로세서보다 먼저 실행
	ProcessingPhase = EMassProcessingPhase::PostPhysics;
	ExecutionOrder.ExecuteBefore.Add(UMassReplicationProcessor::StaticClass()->GetFName());
}

void UACMassLocomotionProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FACMassLocomotionSampleFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FACMassAnimationRequestFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddConstSharedRequirement<FACMassAnimationParameters>();
}

void UACMassLocomotionProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_Locomotion);
	const float DeltaTime = Context.GetDeltaTimeSeconds();
	const float SpeedAlpha = 1.f - FMath::Exp(-DeltaTime / 0.15f);
	EntityQuery.ForEachEntityChunk(Context, [DeltaTime, SpeedAlpha](FMassExecutionContext& Chunk)
	{
		const auto& Params = Chunk.GetConstSharedFragment<FACMassAnimationParameters>();
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto Samples = Chunk.GetMutableFragmentView<FACMassLocomotionSampleFragment>();
		const auto Requests = Chunk.GetMutableFragmentView<FACMassAnimationRequestFragment>();
		// 이동 프로세서가 확정한 좌표는 유지하고 요청의 이동 동작만 갱신
		for (auto It = Chunk.CreateEntityIterator(); It; ++It)
		{
			auto& Motion = Requests[It].Locomotion;
			Motion = AC::Mass::Animation::SampleLocomotion(Samples[It], Params,
				FVector2D(Transforms[It].GetTransform().GetLocation()), DeltaTime, SpeedAlpha, Motion);
		}
	});
}

UACMassAnimationProcessor::UACMassAnimationProcessor()
	: EntityQuery(*this)
{
	ExecutionFlags = int32(EProcessorExecutionFlags::Client | EProcessorExecutionFlags::Standalone);
	// ISM 인스턴스 제출 순서 확정 후 재생 정보 연결
	ExecutionOrder.ExecuteAfter.Add(UMassUpdateISMProcessor::StaticClass()->GetFName());
	bRequiresGameThreadExecution = true;
}

void UACMassAnimationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FMassRepresentationFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FACMassAnimationRequestFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FACMassAnimationFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
	EntityQuery.AddConstSharedRequirement<FACMassAnimationParameters>();
	EntityQuery.AddSharedRequirement<FMassRepresentationSubsystemSharedFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddSubsystemRequirement<UMassRepresentationSubsystem>(EMassFragmentAccess::ReadWrite);
}

void UACMassAnimationProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	using namespace AC::Mass::Animation;
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_Animation);
	const UWorld* World = Context.GetWorld();
	if (!World || World->GetNetMode() == NM_DedicatedServer)
	{
		return;
	}

	const AGameStateBase* GameState = World->GetGameState();
	// 클라이언트는 보정된 서버 시각을 사용하고 GameState 초기화 전에는 월드 시각으로 대체
	const double Clock = GameState ? GameState->GetServerWorldTimeSeconds() : World->GetTimeSeconds();
	float Phase = -1.f;
#if !UE_BUILD_SHIPPING
	Phase = FixedPhase.GetValueOnGameThread();
	const int32 Override = ModeOverride.GetValueOnGameThread();
	const bool bLog = LogPlayback.GetValueOnGameThread() != 0 && World->GetTimeSeconds() >= NextLogSeconds;
	int32 Counts[4] = {};
#endif
	// 이번 프레임에 사용된 표시 설정을 수집하고 월드와 설정 핸들 조합별로 한 번만 처리
	using FDescriptor = TPair<UMassRepresentationSubsystem*, int32>;
	TArray<FDescriptor, TInlineAllocator<8>> Descriptors;
	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		UMassRepresentationSubsystem* Subsystem = Chunk.GetSharedFragment<FMassRepresentationSubsystemSharedFragment>().GetRepresentationSubsystem();
		if (!Subsystem)
		{
			return;
		}
		const FACMassAnimationParameters& Params = Chunk.GetConstSharedFragment<FACMassAnimationParameters>();
		EACMassMotion Mode = Params.Mode;
#if !UE_BUILD_SHIPPING
		if (Override >= 0 && Override <= int32(EACMassMotion::Showcase))
		{
			Mode = static_cast<EACMassMotion>(Override);
		}
#endif
		const auto Requests = Chunk.GetFragmentView<FACMassAnimationRequestFragment>();
		const auto States = Chunk.GetMutableFragmentView<FACMassAnimationFragment>();
		const auto Reps = Chunk.GetFragmentView<FMassRepresentationFragment>();
		const auto IDs = Chunk.GetFragmentView<FMassNetworkIDFragment>();
		for (auto It = Chunk.CreateEntityIterator(); It; ++It)
		{
			// 복제 월드끼리 같은 재생 오프셋을 얻기 위해 NetworkID 우선 사용
			const uint32 Seed = !IDs.IsEmpty() && IDs[It].NetID.IsValid()
				? IDs[It].NetID.GetValue() : uint32(Chunk.GetEntity(It).Index);
			UpdateMotion(States[It], Params, Requests[It], Clock, Seed, Mode, Phase);
			const auto Handle = Reps[It].StaticMeshDescHandle;
			if (Handle.IsValid())
			{
				Descriptors.AddUnique(FDescriptor(Subsystem, Handle.ToIndex()));
			}
#if !UE_BUILD_SHIPPING
			if (bLog)
			{
				++Counts[int32(States[It].Clip)];
			}
#endif
		}
	});

	[[maybe_unused]] int32 Submitted = 0;
	// 모든 청크의 재생 상태가 확정된 뒤 LOD별 인스턴스 데이터 제출
	for (const FDescriptor& Desc : Descriptors)
	{
		FMassInstancedStaticMeshInfoArrayView Infos = Desc.Key->GetMutableInstancedStaticMeshInfos();
		if (Infos.IsValidIndex(Desc.Value))
		{
			FMassInstancedStaticMeshInfo& Info = Infos[Desc.Value];
			for (const FMassStaticMeshInstanceVisualizationMeshDesc& Mesh : Info.GetDesc().Meshes)
			{
				if (FMassLODSignificanceRange* Range = Info.GetLODSignificanceRange(Mesh.MinLODSignificance))
				{
					Submitted += Submit(EntityManager, *Range, PlaybackBuffer);
				}
			}
		}
	}
#if !UE_BUILD_SHIPPING
	if (bLog)
	{
		NextLogSeconds = World->GetTimeSeconds() + 1.;
		UE_LOG(LogACMass, Display, TEXT("%s Event=Animation Idle=%d Walk=%d Jog=%d Attack=%d Submitted=%d Clock=%.3f"),
			*AC::Mass::Debug::WorldLabel(World), Counts[0], Counts[1], Counts[2], Counts[3], Submitted, Clock);
	}
#endif
}
