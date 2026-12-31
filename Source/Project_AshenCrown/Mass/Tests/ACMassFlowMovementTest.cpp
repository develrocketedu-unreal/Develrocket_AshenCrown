#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS

#include "Mass/Movement/ACMassFlowMovement.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Mass/Animation/ACMassAnimationTrait.h"
#include "Mass/Replication/ACMassReplicationBudget.h"
#include "Mass/Stats/ACMassStatTrait.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "MassExecutionContext.h"
#include "Misc/AutomationTest.h"
#include "Misc/CommandLine.h"

namespace AC::Mass::MovementTest
{
	constexpr int32 Expected = 1000;
	constexpr double BucketSize = 150.;
	const FVector Translation(0., 13000., 0.);

	struct FTrack
	{
		FVector Start;
		FVector Previous;
		bool bDirectBlocked = false;
		bool bStarted = false;
		bool bEntered = false;
		bool bPassed = false;
		bool bExited = false;
		bool bJog = false;
	};

	// 테스트용 공간 분할. 출발 간격 140cm보다 큰 칸을 사용해 인접한 칸끼리만 비교
	struct FSpacing
	{
		TMap<FIntPoint, TArray<FVector2D, TInlineAllocator<4>>> Grid;
		double MinSq = BucketSize * BucketSize;

		void Add(const FVector2D& P)
		{
			const FIntPoint Key(FMath::FloorToInt(P.X / BucketSize), FMath::FloorToInt(P.Y / BucketSize));
			for (int32 Y = -1; Y <= 1; ++Y)
			{
				for (int32 X = -1; X <= 1; ++X)
				{
					if (const auto* Cell = Grid.Find(Key + FIntPoint(X, Y)))
					{
						for (const FVector2D& Other : *Cell) MinSq = FMath::Min(MinSq, FVector2D::DistSquared(Other, P));
					}
				}
			}
			Grid.FindOrAdd(Key).Add(P);
		}
	};

	// 실제 이동한 첫 프레임과 매 프레임의 캡슐 충돌, 통과 순서, 최종 좌표를 독립적으로 검증
	struct FProbe
	{
		TMap<FMassEntityHandle, FTrack> Tracks;
		FSpacing Spacing;
		FDelegateHandle Handle;
		double Started = 0.;
		double Stable = 0.;
		double NextLog = 0.;
		double Together = 0.;
		int32 FirstMoving = 0;
		int32 WallHits = 0;
		int32 BadSteps = 0;
		int32 Pauses = 0;
		bool bBlocked = false;

		bool Sample(UWorld& World, float Dt)
		{
			if (Dt <= 0. || !World.HasBegunPlay()) return false;
			FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(World);
			FMassEntityQuery Query(Manager.AsShared());
			Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddRequirement<FACMassFlowMovementFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddRequirement<FACMassAnimationRequestFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddConstSharedRequirement<FACMassStatParameters>();
			FMassExecutionContext Context(Manager);
			Spacing.Grid.Reset();
			int32 Count = 0, Direct = 0, Moving = 0, Left = 0, Right = 0, Jog = 0, Idle = 0, Arrived = 0, AtStart = 0;
			const FCollisionObjectQueryParams Walls(ECC_WorldStatic);
			Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
			{
				const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
				const auto States = Chunk.GetFragmentView<FACMassFlowMovementFragment>();
				const auto Motion = Chunk.GetFragmentView<FACMassAnimationRequestFragment>();
				const auto& Stats = Chunk.GetConstSharedFragment<FACMassStatParameters>().Stats;
				const auto Capsule = FCollisionShape::MakeCapsule(Stats.CollisionRadius, 96.f);
				const auto HitsWall = [&](const FVector& A, const FVector& B)
				{
					const FVector Lift(0., 0., 97.);
					return World.SweepTestByObjectType(A + Lift, B + Lift, FQuat::Identity, Walls, Capsule);
				};
				for (auto It = Chunk.CreateEntityIterator(); It; ++It)
				{
					++Count;
					const auto Entity = Chunk.GetEntity(It);
					const FVector P = Transforms[It].GetTransform().GetLocation();
					if (!Tracks.Contains(Entity))
					{
						Tracks.Add(Entity, FTrack{ P, P, HitsWall(P, P + Translation) });
					}
					auto& Track = Tracks.FindChecked(Entity);
					const double Step = FVector::Distance(P, Track.Previous);
					const bool bMoved = Step > .01;
					const bool bAtSlot = P.Equals(Track.Start + Translation, .1);
					if (P.ContainsNaN() || Step > Stats.MoveSpeed * Dt + 0.1 || (bBlocked && bMoved)) ++BadSteps;
					if (bMoved && HitsWall(Track.Previous, P)) ++WallHits;
					if (Track.bStarted && !bMoved && !bAtSlot) ++Pauses;
					Track.bStarted |= bMoved;
					Track.bEntered |= Track.Previous.Y < -600. && P.Y >= -600.;
					if (Track.bEntered && Track.Previous.Y < 0. && P.Y >= 0.)
					{
						const double SideX = P.X * FMath::Sign(Track.Start.X);
						Track.bPassed = SideX >= 2850. + Stats.CollisionRadius && SideX <= 5400. - Stats.CollisionRadius;
					}
					Track.bExited |= Track.bPassed && Track.Previous.Y < 600. && P.Y >= 600.;
					Track.bJog |= Motion[It].Locomotion == EACMassMotion::Jog && bMoved;
					Direct += Track.bDirectBlocked;
					Moving += bMoved;
					Left += Track.bExited && Track.Start.X < 0.;
					Right += Track.bExited && Track.Start.X > 0.;
					Jog += Track.bJog;
					Idle += Motion[It].Locomotion == EACMassMotion::Idle;
					AtStart += P.Equals(Track.Start, .1);
					Arrived += States[It].Stage == EACMassFlowStage::Arrived && !bMoved && bAtSlot;
					Track.Previous = P;
					Spacing.Add(FVector2D(P));
				}
			});

			const bool bStart = Moving > 0 && FirstMoving == 0;
			if (bStart) FirstMoving = Moving;
			if (Moving == Expected) Together += Dt;
			const double Elapsed = World.GetTimeSeconds() - Started;
			const double MinDistance = FMath::Sqrt(Spacing.MinSq);
			const bool bAll = Count == Expected && Tracks.Num() == Expected && Direct == Expected && Idle == Expected;
			const bool bTarget = bBlocked ? AtStart == Expected && FirstMoving == 0 :
				FirstMoving == Expected && Together > 1. && Left == Expected / 2 && Right == Expected / 2 && Jog == Expected && Arrived == Expected;
			Stable = bAll && bTarget ? Stable + Dt : 0.;
			const double Hold = bBlocked ? 6. : 1.;
			const bool bFinish = Stable >= Hold || Elapsed > (bBlocked ? 10. : 58.);
			if (bFinish || bStart || (Count > 0 && Elapsed >= NextLog))
			{
				UE_LOG(LogTemp, Display, TEXT("FlowProbe Time=%.2f Count=%d DirectBlocked=%d FirstMoving=%d Moving=%d Together=%.2f Left=%d Right=%d Arrived=%d JogSeen=%d Idle=%d AtStart=%d WallHits=%d BadSteps=%d Pauses=%d MinSpacing=%.2f Stable=%.2f"), Elapsed, Count, Direct, FirstMoving, Moving, Together, Left, Right, Arrived, Jog, Idle, AtStart, WallHits, BadSteps, Pauses, MinDistance, Stable);
				NextLog = Elapsed + 2.;
			}
			if (bFinish)
			{
				const bool bPassed = bAll && bTarget && WallHits == 0 && BadSteps == 0 && Pauses == 0 && MinDistance >= 79.99 && Stable >= Hold;
				UE_LOG(LogTemp, Display, TEXT("FlowProbe Scenario=%s Result=%s"), bBlocked ? TEXT("Blocked") : TEXT("March"), bPassed ? TEXT("PASS") : TEXT("FAIL"));
			}
			return bFinish;
		}
	};

	// 스폰보다 먼저 검사 등록. 저장 맵은 유지하고 차단 시험 월드에서만 왼쪽 필드의 목표를 벽 안으로 이동
	static void Start(const FActorsInitializedParams& Params)
	{
		UWorld* World = Params.World;
		if (!World || !World->IsGameWorld() || World->IsNetMode(NM_Client) || World->GetMapName() != TEXT("MassEffect_Movement")) return;

		auto Test = MakeShared<FProbe>();
		Test->Started = World->GetTimeSeconds();
		Test->bBlocked = FParse::Param(FCommandLine::Get(), TEXT("ACMassFlowBlocked"));
		if (Test->bBlocked)
		{
			for (TActorIterator<ATargetPoint> It(World); It; ++It)
			{
				if (It->ActorHasTag(TEXT("LeftFlowExit"))) It->SetActorLocation(FVector(-2600., 0., 0.));
			}
		}
		Test->Handle = FWorldDelegates::OnWorldPostActorTick.AddLambda([Test, Target = TWeakObjectPtr<UWorld>(World)](UWorld* Current, ELevelTick, float Delta)
		{
			if (!Target.IsValid() || (Current == Target.Get() && Test->Sample(*Current, Delta)))
			{
				FWorldDelegates::OnWorldPostActorTick.Remove(Test->Handle);
			}
		});
	}

	struct FRegistration
	{
		FDelegateHandle Handle;
		FRegistration()
		{
			if (FCommandLine::IsInitialized() && FParse::Param(FCommandLine::Get(), TEXT("ACMassFlowTest")))
			{
				Handle = FWorldDelegates::OnWorldInitializedActors.AddStatic(&Start);
			}
		}
		~FRegistration()
		{
			if (Handle.IsValid()) FWorldDelegates::OnWorldInitializedActors.Remove(Handle);
		}
	};
	static FRegistration Registration;
}

#if UE_REPLICATION_COMPILE_SERVER_CODE
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACMassFlowRosterBudgetTest, "AshenCrown.Mass.Movement.FixedRoster", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACMassFlowRosterBudgetTest::RunTest(const FString& Parameters)
{
	FACMassReplicationLimits Limits;
	Limits.Capacity = 10;
	Limits.CombatReserve = 2;
	Limits.SwapBatch = 1;
	FACMassReplicationBudget Budget;
	TMap<FMassNetworkID, FMassReplicatedAgentHandle> Live;
	uint64 Frame = 0;

	// 같은 연결을 여러 프레임 재사용해 청크 순서와 이전 계획의 영향 확인
	const auto CountGranted = [&](bool bFirstFixed, bool bSecondFixed, int32 Count = 10)
	{
		Budget.BeginGather(++Frame, bFirstFixed);
		for (int32 I = 1; I <= Count; ++I)
		{
			if (I == 6) Budget.BeginGather(Frame, bSecondFixed);
			Budget.Observe(I, float(I), false, false, 0.);
		}
		Budget.Plan(Limits, Live, double(Frame));
		int32 Granted = 0;
		for (int32 I = 1; I <= Count; ++I) Granted += Budget.IsSelected(I);
		return Granted;
	};
	TestEqual(TEXT("Normal reserves"), CountGranted(false, false), 7);
	TestEqual(TEXT("Fixed roster fills capacity"), CountGranted(true, true), 10);
	TestEqual(TEXT("Mixed, fixed first"), CountGranted(true, false), 7);
	TestEqual(TEXT("Mixed, fixed last"), CountGranted(false, true), 7);
	TestEqual(TEXT("Oversized roster keeps reserves"), CountGranted(true, true, 11), 7);
	Limits.AddsPerUpdate = Limits.BurstAdds = 3;
	TestEqual(TEXT("Fixed roster respects update limit"), CountGranted(true, true), 3);
	return true;
}
#endif

#endif
