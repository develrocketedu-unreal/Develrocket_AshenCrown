#include "ACMassFlowMovement.h"
#include "ACMassSeparationProcessor.h"

#include "AI/ACFlowField.h"
#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "Mass/Replication/ACMassReplicationTypes.h"
#include "Mass/Stats/ACMassStatTrait.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityTemplateRegistry.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

DEFINE_LOG_CATEGORY_STATIC(LogACMassFlow, Log, All);

namespace
{
	using EStage = EACMassFlowStage;

	// ACFlowField의 통행 검사와 같은 캡슐 기준
	constexpr float MaxFlowAgentRadius = 44.f;

	bool IsOpen(const UWorld& World, const FVector2D& A, const FVector2D& B, double FloorZ)
	{
		const FCollisionShape Capsule = FCollisionShape::MakeCapsule(MaxFlowAgentRadius, 96.f);
		return !World.SweepTestByObjectType(FVector(A, FloorZ + 97.), FVector(B, FloorZ + 97.), FQuat::Identity, FCollisionObjectQueryParams(ECC_WorldStatic), Capsule);
	}

	// 각 통로 안쪽의 기준 경로만 필드 변경 시 한 번 계산
	bool ReadRoute(const AACFlowField& Field, FIntPoint Entry, TArray<FVector2D>& Route)
	{
		constexpr double Size = AACFlowField::CellSize;
		FVector Point = Field.GetActorLocation() + FVector(Entry.X + .5, Entry.Y + .5, 0.) * Size;
		FVector Direction, Center;
		while (Field.Sample(Point, Direction, Center))
		{
			const FVector2D XY(Center);
			if (Route.Contains(XY)) return false;
			Route.Add(XY);
			if (Direction.IsNearlyZero()) return Route.Num() > 1;
			Point = Center + FVector(FMath::RoundToInt(Direction.X), FMath::RoundToInt(Direction.Y), 0.) * Size;
		}
		return false;
	}

	// 전후 간격을 유지하면서 통로 바깥 평지에서 완만하게 분기·합류
	void AddBend(TArray<FVector2D>& Lane, const FVector2D From, const FVector2D To)
	{
		constexpr int32 Sections = 10;
		for (int32 I = 1; I <= Sections; ++I)
		{
			const double T = double(I) / Sections;
			Lane.Emplace(FMath::Lerp(From.X, To.X, T * T * (3. - 2. * T)), FMath::Lerp(From.Y, To.Y, T));
		}
	}

	FVector2D Advance(const FVector2D Start, FACMassFlowMovementFragment& State, TConstArrayView<FVector2D> Lane, double Remaining)
	{
		FVector2D Position = Start;
		// 경유점을 지날 때 남은 이동량을 이어서 사용해 프레임 속도에 따른 대열 압축 방지
		while (Remaining > 0.)
		{
			const bool bLast = State.Waypoint == Lane.Num();
			const FVector2D Target = bLast ? State.Slot : Lane[State.Waypoint];
			const FVector2D Delta = Target - Position;
			const double Distance = Delta.Size();
			if (Distance > Remaining)
			{
				Position += Delta * (Remaining / Distance);
				break;
			}
			Position = Target;
			Remaining -= Distance;
			if (bLast)
			{
				State.Stage = EStage::Arrived;
				break;
			}
			++State.Waypoint;
		}
		return Position - Start;
	}
}

AACMassFlowGoal::AACMassFlowGoal(const FObjectInitializer& ObjectInitializer)
	: Super(ObjectInitializer)
{
	bReplicates = true;
	bAlwaysRelevant = true;
	// 1,000개 위치를 전송하는 중에도 새 명령이 지연되지 않도록 변경 시 우선 전송
	SetNetUpdateFrequency(5.f);
	NetPriority = 4.f;
}

void UACMassFlowMovementTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	BuildContext.RequireFragment<FTransformFragment>();
	BuildContext.RequireFragment<FACMassCombatFragment>();
	BuildContext.AddTag<FACMassCollisionTag>();
	if (BuildContext.IsInspectingData() || !World.IsNetMode(NM_Client))
	{
		BuildContext.AddFragment<FACMassFlowMovementFragment>();
		BuildContext.AddFragment<FACMassSeparationFragment>();
		BuildContext.AddTag<FACMassFixedRosterTag>();
	}
}

UACMassFlowMovementProcessor::UACMassFlowMovementProcessor() : EntityQuery(*this)
{
	ExecutionFlags = int32(EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	bRequiresGameThreadExecution = true;
}

void UACMassFlowMovementProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FACMassFlowMovementFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FACMassSeparationFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FACMassCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FACMassStatParameters>();
}

bool UACMassFlowMovementProcessor::PrepareRoutes(UWorld& World)
{
	if (!Goal.IsValid() || Goal->GetWorld() != &World)
	{
		Goal.Reset();
		for (TActorIterator<AACMassFlowGoal> It(&World); It; ++It)
		{
			Goal = *It;
			break;
		}
		if (!Goal.IsValid()) return false;
		LeftRevision = RightRevision = 0;
	}

	const AACFlowField* Left = Goal->LeftField;
	const AACFlowField* Right = Goal->RightField;
	if (!IsValid(Left) || !IsValid(Right) || !IsValid(Goal->FormationOrigin.Get())) return false;
	if (!Left->GetRevision() || !Right->GetRevision()) return false;
	if (LeftRevision == Left->GetRevision() && RightRevision == Right->GetRevision()) return !LeftRoute.IsEmpty() && !RightRoute.IsEmpty();

	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_FlowRoute);
	LeftRevision = Left->GetRevision();
	RightRevision = Right->GetRevision();
	++Generation;
	LeftRoute.Reset();
	RightRoute.Reset();
	ColumnToLane.Reset();
	Lanes.Reset();

	// 한쪽이 막혀도 대열 일부만 먼저 출발하지 않도록 양쪽 준비 상태 확인
	if (!ReadRoute(*Left, Goal->LeftEntryCell, LeftRoute) || !ReadRoute(*Right, Goal->RightEntryCell, RightRoute))
	{
		LeftRoute.Reset();
		RightRoute.Reset();
		UE_LOG(LogACMassFlow, Warning, TEXT("Formation held: flow field unavailable"));
		return false;
	}
	UE_LOG(LogACMassFlow, Display, TEXT("Routes Ready Left=%d Right=%d Generation=%u"), LeftRoute.Num(), RightRoute.Num(), Generation);
	return true;
}

int32 UACMassFlowMovementProcessor::FindOrBuildLane(const UWorld& World, const FVector& Start)
{
	// 동일 열의 부동소수점 회전 오차 제거 후 열별 경로 재사용
	const int32 Key = FMath::RoundToInt(Start.X);
	if (const int32* Found = ColumnToLane.Find(Key)) return *Found;

	const FVector2D Origin(Goal->FormationOrigin->GetActorLocation());
	const FVector2D Target(Goal->GetActorLocation());
	const double Lateral = Start.X - Origin.X;
	const TArray<FVector2D>& Route = Lateral < 0. ? LeftRoute : RightRoute;
	const FVector2D Offset(Lateral * Goal->PassageSpacingScale, 0.);
	const FVector2D First(Start.X, Route[0].Y - Goal->ApproachLength);
	const FVector2D Last(Target.X + Lateral, Route.Last().Y + Goal->ApproachLength);
	TArray<FVector2D> Lane;
	Lane.Add(First);
	AddBend(Lane, First, Route[0] + Offset);
	for (int32 I = 1; I < Route.Num(); ++I) Lane.Add(Route[I] + Offset);
	AddBend(Lane, Lane.Last(), Last);

	// 기준선에서 떨어진 바깥 열도 실제 벽을 통과할 수 있는지 최초 한 번 검증
	for (int32 I = 1; I < Lane.Num(); ++I)
	{
		if (!IsOpen(World, Lane[I - 1], Lane[I], Start.Z))
		{
			ColumnToLane.Add(Key, INDEX_NONE);
			UE_LOG(LogACMassFlow, Warning, TEXT("Lane blocked: column=%d segment=%d"), Key, I);
			return INDEX_NONE;
		}
	}
	const int32 Index = Lanes.Add(MoveTemp(Lane));
	ColumnToLane.Add(Key, Index);
	return Index;
}

void UACMassFlowMovementProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_FlowMovement);
	UWorld* World = Context.GetWorld();
	const double Dt = FMath::Min(double(Context.GetDeltaTimeSeconds()), .1);
	if (!World || Dt <= 0. || World->IsNetMode(NM_Client) || !PrepareRoutes(*World)) return;
	if (Goal->GetOrder() || Goal->bChasePlayers) return;

	const FVector Destination = Goal->GetActorLocation();
	const FVector Origin = Goal->FormationOrigin->GetActorLocation();
	const FVector2D FormationOffset(Destination - Origin);
	int32 Prepared = 0;
	int32 Rejected = 0;
	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto States = Chunk.GetMutableFragmentView<FACMassFlowMovementFragment>();
		const auto Motion = Chunk.GetMutableFragmentView<FACMassSeparationFragment>();
		const auto Combat = Chunk.GetFragmentView<FACMassCombatFragment>();
		const auto& Stats = Chunk.GetConstSharedFragment<FACMassStatParameters>().Stats;
		if (Stats.MoveSpeed <= 0.f) return;

		for (auto It = Chunk.CreateEntityIterator(); It; ++It)
		{
			auto& State = States[It];
			if (Combat[It].IsDead() || State.Stage == EStage::Arrived || State.Stage == EStage::Blocked) continue;
			const FTransform& Transform = Transforms[It].GetTransform();
			if (State.Stage == EStage::Pending)
			{
				const FVector Start = Transform.GetLocation();
				State.Slot = FVector2D(Start) + FormationOffset;
				State.Lane = FindOrBuildLane(*World, Start);
				if (Stats.CollisionRadius <= 0.f || Stats.CollisionRadius > MaxFlowAgentRadius || FMath::Abs(Start.Z - Destination.Z) > 1. ||
					State.Lane == INDEX_NONE || Start.Y > Lanes[State.Lane][0].Y || State.Slot.Y < Lanes[State.Lane].Last().Y ||
					!IsOpen(*World, FVector2D(Start), Lanes[State.Lane][0], Start.Z) || !IsOpen(*World, Lanes[State.Lane].Last(), State.Slot, Start.Z))
				{
					State.Stage = EStage::Blocked;
					++Rejected;
					continue;
				}
				// 배치 프레임에서 전원 준비 후 다음 틱에 청크 순서와 무관하게 동시 이동
				State.Generation = Generation;
				State.Stage = EStage::Moving;
				++Prepared;
				continue;
			}
			if (State.Generation != Generation)
			{
				State.Stage = EStage::Blocked;
				continue;
			}
			// 대열에서는 희망 이동량만 전달하고 실제 좌표는 분리 프로세서에서 한 번만 변경
			Motion[It].MarchDelta = Advance(FVector2D(Transform.GetLocation()), State, Lanes[State.Lane], Stats.MoveSpeed * Dt);
		}
	});
	if (Prepared || Rejected)
	{
		UE_LOG(LogACMassFlow, Display, TEXT("Formation Ready=%d Blocked=%d Lanes=%d"), Prepared, Rejected, Lanes.Num());
	}
}
