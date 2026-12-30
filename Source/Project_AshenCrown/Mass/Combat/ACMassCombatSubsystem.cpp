#include "ACMassCombatSubsystem.h"

#include "ACMassSignals.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityQuery.h"
#include "MassEntityUtils.h"
#include "MassExecutionContext.h"
#include "MassNetworkFragments.h"
#include "MassSpawner.h"
#include "MassSpawnerSubsystem.h"
#include "Project_AshenCrown/Mass/Animation/ACMassAnimationTrait.h"
#include "Project_AshenCrown/Mass/Stats/ACMassStatTrait.h"

namespace
{
	bool IsCombatWorld(const UWorld* World)
	{
		return World && World->IsGameWorld() && !World->bIsTearingDown && !World->IsNetMode(NM_Client);
	}

	// 한 배치의 모든 원형 판정이 같은 위치 스냅샷을 사용한다. 단일 핸들 요청만 있는 프레임에는 생성하지 않는다.
	struct FCombatTargets
	{
		struct FEntry
		{
			FMassEntityHandle Entity;
			FVector Position;
			double Radius;
			uint32 NetworkID;
		};

		TMap<uint32, FMassEntityHandle> ByID;
		TMultiMap<FIntPoint, FEntry> Cells;
		double MaxRadius = 0.;

		static FIntPoint GetCell(const FVector& Position)
		{
			// 음수 좌표도 내림 처리하고 매우 큰 범위의 좌표 변환 및 셀 반복문 오버플로 방지
			auto Axis = [](double Value)
			{
				return FMath::FloorToInt32(FMath::Clamp(Value / 400., -1.e9, 1.e9));
			};
			return { Axis(Position.X), Axis(Position.Y) };
		}

		void Build(FMassEntityManager& Manager, bool bNeedGrid, bool bNeedIDs)
		{
			TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_BuildCombatTargets);
			FMassEntityQuery Query(Manager.AsShared());
			Query.AddRequirement<FACMassHealthFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddRequirement<FACMassCombatFragment>(EMassFragmentAccess::ReadOnly);
			Query.AddConstSharedRequirement<FACMassStatParameters>();
			Query.AddRequirement<FTransformFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
			Query.AddRequirement<FMassNetworkIDFragment>(EMassFragmentAccess::ReadOnly, EMassFragmentPresence::Optional);
			FMassExecutionContext Context(Manager);
			Query.ForEachEntityChunk(Context, [&](FMassExecutionContext& Chunk)
			{
				const auto Health = Chunk.GetFragmentView<FACMassHealthFragment>();
				const auto Transforms = Chunk.GetFragmentView<FTransformFragment>();
				const auto IDs = Chunk.GetFragmentView<FMassNetworkIDFragment>();
				const double Radius = Chunk.GetConstSharedFragment<FACMassStatParameters>().Stats.CollisionRadius;
				for (auto It = Chunk.CreateEntityIterator(); It; ++It)
				{
					if (Health[It].Health <= 0.f) continue;
					const uint32 ID = IDs.IsEmpty() ? 0 : IDs[It].NetID.GetValue();
					const FMassEntityHandle Entity = Chunk.GetEntity(It);
					if (bNeedIDs && ID) ByID.Add(ID, Entity);
					if (bNeedGrid && !Transforms.IsEmpty())
					{
						const FVector Position = Transforms[It].GetTransform().GetLocation();
						if (Position.ContainsNaN()) continue;
						MaxRadius = FMath::Max(MaxRadius, Radius);
						Cells.Add(GetCell(Position), FEntry{ Entity, Position, Radius, ID });
					}
				}
			});
		}

		void ForEachInArea(const FVector& Center, double Radius, double HalfHeight, uint32 IgnoreID,
			TFunctionRef<void(FMassEntityHandle)> Visit) const
		{
			if (Cells.IsEmpty()) return;
			auto Test = [&](const FEntry& Entry)
			{
				if (IgnoreID && Entry.NetworkID == IgnoreID) return;
				if (FMath::Abs(Center.Z - Entry.Position.Z) <= HalfHeight &&
					FVector::DistSquared2D(Center, Entry.Position) <= FMath::Square(Radius + Entry.Radius))
				{
					Visit(Entry.Entity);
				}
			};
			// 각 개체는 중심 셀 한 곳에만 넣고 탐색 범위를 넓혀 경계에 걸친 큰 대상도 중복 없이 검출
			const FVector Extent(Radius + MaxRadius);
			const FIntPoint Min = GetCell(Center - Extent);
			const FIntPoint Max = GetCell(Center + Extent);
			if (int64(Max.X - Min.X + 1) * (Max.Y - Min.Y + 1) > Cells.Num())
			{
				// 실제 개체 수보다 빈 셀이 많은 광역 요청은 저장된 항목만 순회
				for (const auto& Pair : Cells) Test(Pair.Value);
				return;
			}
			for (int32 Y = Min.Y; Y <= Max.Y; ++Y)
			{
				for (int32 X = Min.X; X <= Max.X; ++X)
				{
					const FIntPoint Cell(X, Y);
					for (auto It = Cells.CreateConstKeyIterator(Cell); It; ++It) Test(It.Value());
				}
			}
		}
	};
}

bool UACMassCombatSubsystem::CanQueue(const EACMassHealthEffect Effect, const float Amount) const
{
	return IsInGameThread() && IsCombatWorld(GetWorld()) && FMath::IsFinite(Amount) && Amount > 0.f &&
		(Effect == EACMassHealthEffect::Damage || Effect == EACMassHealthEffect::Heal);
}

bool UACMassCombatSubsystem::QueueEffect(FMassEntityHandle Target, EACMassHealthEffect Effect, float Amount)
{
	if (!CanQueue(Effect, Amount) || !Target.IsSet()) return false;
	Pending.Add(FRequest{ Effect, Amount, Target });
	return true;
}

bool UACMassCombatSubsystem::QueueEffectByNetworkID(int64 TargetNetworkID, EACMassHealthEffect Effect, float Amount)
{
	if (!CanQueue(Effect, Amount) || TargetNetworkID <= 0 || TargetNetworkID > MAX_uint32) return false;
	Pending.Add(FRequest{ Effect, Amount, {}, uint32(TargetNetworkID) });
	return true;
}

bool UACMassCombatSubsystem::QueueAreaEffect(FVector Center, float RadiusCm, float HalfHeightCm,
	EACMassHealthEffect Effect, float Amount, int64 IgnoreNetworkID)
{
	if (!CanQueue(Effect, Amount) || Center.ContainsNaN() || !FMath::IsFinite(RadiusCm) || RadiusCm <= 0.f ||
		!FMath::IsFinite(HalfHeightCm) || HalfHeightCm < 0.f || IgnoreNetworkID < 0 || IgnoreNetworkID > MAX_uint32)
	{
		return false;
	}
	Pending.Add(FRequest{ Effect, Amount, {}, uint32(IgnoreNetworkID), Center, RadiusCm, HalfHeightCm });
	return true;
}

void UACMassCombatSubsystem::Tick(float DeltaTime)
{
	if (bDraining || (Pending.IsEmpty() && Removals.IsEmpty()) || !IsCombatWorld(GetWorld())) return;
	FMassEntityManager* Manager = UE::Mass::Utils::GetEntityManager(GetWorld());
	if (!Manager || Manager->IsProcessing() || Manager->IsFlushingCommands()) return;
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_Combat);
	TGuardValue<bool> Guard(bDraining, true);
	const double Now = GetWorld()->GetTimeSeconds();
	DespawnExpired(*Manager, Now);
	if (Pending.IsEmpty()) return;

	// 사망 이벤트에서 추가한 요청은 다음 틱으로 분리해 순회 중 배열 변경 방지
	TArray<FRequest> Batch = MoveTemp(Pending);
	bool bNeedGrid = false;
	bool bNeedIDs = false;
	for (const FRequest& Request : Batch)
	{
		bNeedGrid |= Request.Radius > 0.f;
		bNeedIDs |= Request.Radius == 0.f && Request.NetworkID != 0;
	}
	FCombatTargets Targets;
	if (bNeedGrid || bNeedIDs) Targets.Build(*Manager, bNeedGrid, bNeedIDs);
	for (const FRequest& Request : Batch)
	{
		if (Request.Radius > 0.f)
		{
			Targets.ForEachInArea(Request.Center, Request.Radius, Request.HalfHeight, Request.NetworkID,
				[&](FMassEntityHandle Target) { Apply(*Manager, Target, Request, Now); });
		}
		else if (Request.NetworkID)
		{
			if (const auto* Target = Targets.ByID.Find(Request.NetworkID)) Apply(*Manager, *Target, Request, Now);
		}
		else
		{
			Apply(*Manager, Request.Target, Request, Now);
		}
	}
}

void UACMassCombatSubsystem::Apply(FMassEntityManager& Manager, const FMassEntityHandle Target,
	const FRequest& Request, const double Now)
{
	if (!Manager.IsEntityValid(Target) || !Manager.IsEntityActive(Target)) return;
	auto* Health = Manager.GetFragmentDataPtr<FACMassHealthFragment>(Target);
	auto* Combat = Manager.GetFragmentDataPtr<FACMassCombatFragment>(Target);
	const auto* Params = Manager.GetConstSharedFragmentDataPtr<FACMassStatParameters>(Target);
	if (!Health || !Combat || !Params || Combat->IsDead() || Health->Health <= 0.f) return;

	const auto& Stats = Params->Stats;
	const bool bDamage = Request.Effect == EACMassHealthEffect::Damage;
	const float Delta = bDamage ? -FMath::Max(0.f, Request.Amount - Stats.Defense) : Request.Amount;
	const float Result = FMath::Clamp(Health->Health + Delta, 0.f, Stats.MaxHealth);
	if (Result == Health->Health) return;
	Health->Health = Result;
	Combat->SetHealth(Result, Stats.MaxHealth);
	if (!bDamage) return;

	const bool bDead = Combat->IsDead();
	double Delay = FMath::Max(0., double(DespawnDelaySeconds));
	if (auto* Anim = Manager.GetFragmentDataPtr<FACMassAnimationRequestFragment>(Target))
	{
		const auto* Settings = Manager.GetConstSharedFragmentDataPtr<FACMassAnimationParameters>(Target);
		if (bDead)
		{
			Anim->CancelClip();
			Anim->Locomotion = EACMassMotion::Idle;
			if (Settings && Anim->PlayClip(*Settings, TEXT("Death"), Now))
			{
				const double Duration = Settings->GetDuration(Anim->ActionClip) / FMath::Clamp(Settings->PlayRate, 0.05f, 5.f);
				Delay = FMath::Max(Delay, Duration + FMath::Max(0.f, DeathHoldSeconds));
			}
			Anim->bDead = true;
		}
		else if (Settings)
		{
			Anim->PlayClip(*Settings, TEXT("Hit"), Now);
		}
	}
	if (!bDead) return;

	const auto* Net = Manager.GetFragmentDataPtr<FMassNetworkIDFragment>(Target);
	const uint32 ID = Net ? Net->NetID.GetValue() : 0;
	Removals.HeapPush(FRemoval{ Target, Now + Delay, ID });
	if (ID) DyingIDs.Add(ID);
	if (auto* Signals = GetWorld()->GetSubsystem<UACMassSignals>()) Signals->CancelAttackWarningsFrom(ID);
	OnDeath.Broadcast(Target, ID);
}

void UACMassCombatSubsystem::DespawnExpired(FMassEntityManager& Manager, const double Now)
{
	if (Removals.IsEmpty() || Removals.HeapTop().RemoveAt > Now) return;
	auto* System = GetWorld()->GetSubsystem<UMassSpawnerSubsystem>();
	if (!System) return;
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_DespawnDead);
	TArray<AMassSpawner*> Spawners;
	for (TActorIterator<AMassSpawner> It(GetWorld()); It; ++It) Spawners.Add(*It);
	TArray<FMassEntityHandle> Unowned;
	int32 Remaining = FMath::Max(1, MaxDespawnsPerTick);
	while (Remaining-- > 0 && !Removals.IsEmpty() && Removals.HeapTop().RemoveAt <= Now)
	{
		FRemoval Due;
		Removals.HeapPop(Due, EAllowShrinking::No);
		if (Due.NetworkID) DyingIDs.Remove(Due.NetworkID);
		if (!Manager.IsEntityValid(Due.Target) || !Manager.IsEntityActive(Due.Target)) continue;
		// 레벨의 스포너가 보관하는 핸들도 함께 해제해 스트리밍 해제 시의 이중 파괴를 피한다.
		const bool bHandled = Spawners.ContainsByPredicate([&](AMassSpawner* Spawner)
		{
			return IsValid(Spawner) && Spawner->DespawnEntity(Due.Target);
		});
		if (!bHandled) Unowned.Add(Due.Target);
	}
	if (!Unowned.IsEmpty()) System->DestroyEntities(Unowned);
}

void UACMassCombatSubsystem::Deinitialize()
{
	Pending.Reset();
	Removals.Reset();
	DyingIDs.Reset();
	OnDeath.Clear();
	Super::Deinitialize();
}

TStatId UACMassCombatSubsystem::GetStatId() const
{
	RETURN_QUICK_DECLARE_CYCLE_STAT(UACMassCombatSubsystem, STATGROUP_Tickables);
}
