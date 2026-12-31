#include "ACMassSeparationProcessor.h"

#include "ACMassFlowMovement.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "Mass/Replication/ACMassInterpolation.h"
#include "Mass/Replication/ACMassReplicationTypes.h"
#include "Mass/Stats/ACMassStatTrait.h"
#include "MassCommonFragments.h"
#include "MassEntityTemplateRegistry.h"
#include "MassExecutionContext.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"

void UACMassSeparationTrait::BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const
{
	BuildContext.RequireFragment<FTransformFragment>();
	BuildContext.RequireFragment<FACMassCombatFragment>();
	BuildContext.AddTag<FACMassCollisionTag>();
	if (BuildContext.IsInspectingData() || !World.IsNetMode(NM_Client))
	{
		BuildContext.AddFragment<FACMassSeparationFragment>();
		BuildContext.AddTag<FACMassFixedRosterTag>();
	}
}

UACMassSeparationProcessor::UACMassSeparationProcessor() : EntityQuery(*this)
{
	ExecutionFlags = int32(EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(UACMassFlowMovementProcessor::StaticClass()->GetFName());
	bRequiresGameThreadExecution = true;
}

void UACMassSeparationProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FACMassSeparationFragment>(EMassFragmentAccess::ReadWrite);
	EntityQuery.AddRequirement<FACMassCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FACMassStatParameters>();
}

void UACMassSeparationProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	using namespace AC::Mass::Separation;
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_Separation);
	UWorld* World = Context.GetWorld();
	const double Dt = FMath::Min(double(Context.GetDeltaTimeSeconds()), .1);
	if (!World || World->IsNetMode(NM_Client) || Dt <= 0.) return;
	if (!Goal.IsValid() || Goal->GetWorld() != World)
	{
		Goal.Reset();
		for (TActorIterator<AACMassFlowGoal> It(World); It; ++It) { Goal = *It; break; }
		if (!Goal.IsValid()) return;
		CachedOrder = INDEX_NONE;
	}

	// 카메라와 별개로 실제 빙의한 플레이어의 위치와 캡슐 반경만 수집
	auto& Players = Solver.Players;
	Players.Reset();
	if (Goal->bChasePlayers)
	{
		for (auto It = World->GetPlayerControllerIterator(); It; ++It)
		{
			const APlayerController* PC = It->Get();
			const ACharacter* Pawn = PC ? PC->GetCharacter() : nullptr;
			if (!IsValid(Pawn) || !Pawn->IsPlayerControlled()) continue;
			Players.Add(FPlayerDisc{ FVector2D(Pawn->GetActorLocation()), FVector2D(Pawn->GetVelocity()), Pawn->GetCapsuleComponent()->GetScaledCapsuleRadius() });
		}
	}
	const bool bMarch = !Goal->bChasePlayers && !Goal->GetOrder();
	double MaxRadius = 0.;
	Solver.Bodies.Reset();
	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto States = Chunk.GetMutableFragmentView<FACMassSeparationFragment>();
		const auto Combat = Chunk.GetFragmentView<FACMassCombatFragment>();
		const auto& Stats = Chunk.GetConstSharedFragment<FACMassStatParameters>().Stats;
		MaxRadius = FMath::Max(MaxRadius, double(Stats.CollisionRadius));
		for (auto It = Chunk.CreateEntityIterator(); It; ++It)
		{
			auto& State = States[It];
			State.BodyIndex = INDEX_NONE;
			const FVector Location = Transforms[It].GetTransform().GetLocation();
			if (Combat[It].IsDead() || Location.ContainsNaN()) continue;
			State.BodyIndex = Solver.Bodies.Add(FBody{ FVector2D(Location), State.MarchDelta, Stats.CollisionRadius, Stats.MoveSpeed, State.Passage });
			State.MarchDelta = FVector2D::ZeroVector;
		}
	});

	if (CachedOrder != Goal->GetOrder() || CachedRadius != MaxRadius || CachedCount != Solver.Bodies.Num())
	{
		CachedOrder = Goal->GetOrder();
		CachedRadius = MaxRadius;
		CachedCount = Solver.Bodies.Num();
		GatherTime = 0.;
		Goal->SetGathered(false);
		if (Goal->GetFloor().bIsValid)
		{
			Routes.Build(Goal->GetFloor(), Goal->GetWalls(), FVector2D(Goal->GetDestination()), MaxRadius);
			if (Goal->GetOrder()) Routes.Distribute(Solver.Bodies);
		}
	}
	if (Goal->IsGathered()) return;
	if (!bMarch)
	{
		for (FBody& A : Solver.Bodies)
		{
			if (Goal->bChasePlayers)
			{
				double Nearest = TNumericLimits<double>::Max();
				for (const auto& Player : Players)
				{
					const FVector2D Delta = Player.Center - A.Position;
					const double Length = Delta.Size();
					if (Length >= Nearest) continue;
					Nearest = Length;
					// 플레이어의 평면 속도에 접근 속도를 더하고, 안쪽에서는 빠르게 길을 양보
					const double Edge = Length - A.Radius - Player.Radius - 340.;
					const double Speed = Edge * (Edge < 0. ? 3. : .095);
					A.Intent = (Player.Velocity + Delta.GetSafeNormal() * Speed) * Dt;
				}
			}
			else
			{
				const FVector2D Via = Routes.Next(A);
				A.Intent = Via - A.Position;
				if (Via.Equals(Routes.GetEnd(), 1.))
				{
					A.Intent *= FMath::Min(1., Dt * .145);
				}
			}
		}
	}

	// 모든 청크의 이동량을 결정한 뒤 실제 위치에 한 번만 반영
	if (Goal->GetOrder() > 0)
	{
		GatherTime = Routes.GuideArrival(Solver.Bodies, Dt) ? GatherTime + Dt : 0.;
		if (GatherTime >= .5) Goal->SetGathered(true);
	}
	Solver.Advance(Dt, Goal->GetFloor().bIsValid ? &Routes : nullptr, bMarch);
	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		const auto Transforms = Chunk.GetMutableFragmentView<FTransformFragment>();
		const auto States = Chunk.GetMutableFragmentView<FACMassSeparationFragment>();
		for (auto It = Chunk.CreateEntityIterator(); It; ++It)
		{
			const int32 Index = States[It].BodyIndex;
			if (Index == INDEX_NONE) continue;
			const FBody& Body = Solver.Bodies[Index];
			States[It].Passage = Body.Passage;
			FTransform& Transform = Transforms[It].GetMutableTransform();
			const FVector2D Delta = Body.Position - FVector2D(Transform.GetLocation());
			if (Delta.SizeSquared() > .01) Transform.SetRotation(FVector(Delta, 0.).Rotation().Quaternion());
			Transform.SetLocation(FVector(Body.Position, Transform.GetLocation().Z));
		}
	});
}

UACMassCollisionProcessor::UACMassCollisionProcessor() : EntityQuery(*this)
{
	ExecutionFlags = int32(EProcessorExecutionFlags::Server | EProcessorExecutionFlags::Standalone | EProcessorExecutionFlags::Client);
	ProcessingPhase = EMassProcessingPhase::PrePhysics;
	ExecutionOrder.ExecuteAfter.Add(UACMassSeparationProcessor::StaticClass()->GetFName());
	ExecutionOrder.ExecuteAfter.Add(UACMassInterpolationProcessor::StaticClass()->GetFName());
	bRequiresGameThreadExecution = true;
}

void UACMassCollisionProcessor::ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager)
{
	EntityQuery.AddTagRequirement<FACMassCollisionTag>(EMassFragmentPresence::All);
	EntityQuery.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddRequirement<FACMassCombatFragment>(EMassFragmentAccess::ReadOnly);
	EntityQuery.AddConstSharedRequirement<FACMassStatParameters>();
}

void UACMassCollisionProcessor::Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context)
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_Collision);
	UWorld* World = Context.GetWorld();
	if (!World) return;
	if (!Goal.IsValid() || Goal->GetWorld() != World)
	{
		Goal.Reset();
		for (TActorIterator<AACMassFlowGoal> It(World); It; ++It) { Goal = *It; break; }
		if (!Goal.IsValid()) return;
	}
	int32 Active = 0;
	EntityQuery.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
	{
		const float Radius = Chunk.GetConstSharedFragment<FACMassStatParameters>().Stats.CollisionRadius;
		if (Radius <= 0.f) return;
		const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
		const auto Combat = Chunk.GetFragmentView<FACMassCombatFragment>();
		for (auto It = Chunk.CreateEntityIterator(); It; ++It)
		{
			const FVector& Position = Transforms[It].GetTransform().GetLocation();
			if (!Combat[It].IsDead() && !Position.ContainsNaN()) Goal->UpdateBody(Active++, Chunk.GetEntity(It), Position, Radius);
		}
	});
	Goal->FinishBodies(Active);
}
