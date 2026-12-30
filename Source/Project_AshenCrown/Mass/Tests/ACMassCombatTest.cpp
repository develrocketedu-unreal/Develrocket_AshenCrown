#include "Project_AshenCrown/Mass/Combat/ACMassCombatSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "ACMassSignals.h"
#include "Engine/World.h"
#include "MassCommonFragments.h"
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "MassNetworkFragments.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Project_AshenCrown/Mass/Animation/ACMassAnimationTrait.h"
#include "Project_AshenCrown/Mass/Replication/ACMassReplicationBudget.h"
#include "Project_AshenCrown/Mass/Stats/ACMassStatTrait.h"
#include <limits>

namespace
{
	using EEffect = EACMassHealthEffect;

	// 별도 에셋이 없는 CI에서도 서버의 실제 Mass 조각과 선택적 동작을 조합해 검증
	FMassEntityHandle MakeTarget(FMassEntityManager& Manager, FVector Location, bool bWithClips = false)
	{
		FACMassStatParameters Stats;
		Stats.Stats.Defense = 5.f;
		FMassArchetypeSharedFragmentValues Shared;
		Shared.Add(Manager.GetOrCreateConstSharedFragment(Stats));
		TArray<const UScriptStruct*> Fragments = { FACMassCombatFragment::StaticStruct(), FMassNetworkIDFragment::StaticStruct(),
			FACMassHealthFragment::StaticStruct(), FTransformFragment::StaticStruct() };
		if (bWithClips)
		{
			FACMassAnimationParameters Settings;
			Settings.PlayRate = 0.5f;
			for (const FName Name : { FName(TEXT("Idle")), FName(TEXT("Hit")), FName(TEXT("Death")) })
			{
				auto& Clip = Settings.Clips.AddDefaulted_GetRef();
				Clip.Key = Name;
				Clip.Seconds = Name == TEXT("Death") ? 1.5f : 0.25f;
			}
			Shared.Add(Manager.GetOrCreateConstSharedFragment(Settings));
			Fragments.Add(FACMassAnimationRequestFragment::StaticStruct());
		}
		Shared.Sort();
		// 생성 시 공유 조각도 아키타입에 포함해야 실제 템플릿처럼 쿼리 검색 대상이 된다.
		const auto Entity = Manager.CreateEntity(Manager.CreateArchetype(Fragments), Shared);
		Manager.GetFragmentDataChecked<FACMassHealthFragment>(Entity).Health = Stats.Stats.MaxHealth;
		Manager.GetFragmentDataChecked<FTransformFragment>(Entity).GetMutableTransform().SetLocation(Location);
		return Entity;
	}

	float Health(const FMassEntityManager& Manager, FMassEntityHandle Entity)
	{
		return Manager.GetFragmentDataChecked<FACMassHealthFragment>(Entity).Health;
	}

	uint32 NetworkID(const FMassEntityManager& Manager, FMassEntityHandle Entity)
	{
		return Manager.GetFragmentDataChecked<FMassNetworkIDFragment>(Entity).NetID.GetValue();
	}
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACMassCombatLifecycleTest, "AshenCrown.Mass.Combat.Lifecycle",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACMassCombatLifecycleTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Combat = World->GetSubsystem<UACMassCombatSubsystem>();
	auto* Signals = World->GetSubsystem<UACMassSignals>();
	if (!TestNotNull(TEXT("Combat"), Combat) || !TestNotNull(TEXT("Signals"), Signals)) return false;

	auto& Manager = UE::Mass::Utils::GetEntityManagerChecked(*World);
	const auto Target = MakeTarget(Manager, FVector::ZeroVector, true);
	const auto Other = MakeTarget(Manager, FVector::ZeroVector);
	const uint32 ID = NetworkID(Manager, Target);
	if (!TestTrue(TEXT("Network ID assigned"), ID != 0)) return false;
	const auto& State = Manager.GetFragmentDataChecked<FACMassCombatFragment>(Target);
	auto& Request = Manager.GetFragmentDataChecked<FACMassAnimationRequestFragment>(Target);
	const auto& Clips = Manager.GetConstSharedFragmentDataChecked<FACMassAnimationParameters>(Target);
	World->TimeSeconds = 1.;
	Request.PlayAttack(1.);
	TestFalse(TEXT("Reject invalid handle"), Combat->QueueEffect({}, EEffect::Damage, 1.f));
	TestFalse(TEXT("Reject missing ID"), Combat->QueueEffectByNetworkID(0, EEffect::Damage, 1.f));
	TestFalse(TEXT("Reject negative healing"), Combat->QueueEffect(Target, EEffect::Heal, -2.f));
	TestFalse(TEXT("Reject NaN"), Combat->QueueEffect(Target, EEffect::Heal, std::numeric_limits<float>::quiet_NaN()));
	TestFalse(TEXT("Reject infinite radius"), Combat->QueueAreaEffect({}, std::numeric_limits<float>::infinity(), 0, EEffect::Damage, 1.f));
	TestFalse(TEXT("Reject invalid height"), Combat->QueueAreaEffect({}, 10, -1, EEffect::Damage, 1.f));

	Combat->QueueEffect(Target, EEffect::Damage, 5.f);
	Combat->Tick(0);
	TestEqual(TEXT("Fully blocked"), Health(Manager, Target), 100.f);
	TestEqual(TEXT("Blocked damage does not interrupt"), int32(Request.ActionClip), 255);
	Combat->QueueEffectByNetworkID(ID, EEffect::Damage, 45.f);
	TestEqual(TEXT("Deferred until safe tick"), Health(Manager, Target), 100.f);
	Combat->Tick(0);
	TestEqual(TEXT("Defense subtracted once"), Health(Manager, Target), 60.f);
	TestEqual(TEXT("Quantized health"), int32(State.HealthByte), 153);
	TestEqual(TEXT("Hit replaces attack"), int32(Request.ActionClip), 1);
	Request.CancelAttack();
	TestEqual(TEXT("Late attack cancellation"), int32(Request.ActionClip), 1);
	Combat->QueueEffect(Target, EEffect::Heal, 999.f);
	Combat->QueueEffect(Target, EEffect::Damage, 104.99f);
	Combat->Tick(0);
	TestTrue(TEXT("Clamp before next hit"), Health(Manager, Target) < 0.02f && Health(Manager, Target) > 0.f);
	TestEqual(TEXT("Living target never rounds to dead"), int32(State.HealthByte), 1);

	const int32 Warning = Signals->PublishAttackWarning({}, 100, 10., ID);
	const int32 Second = Signals->PublishAttackWarning({}, 150, 11., ID);
	const int32 Environment = Signals->PublishAttackWarning({}, 100, 10.);
	const int32 Unrelated = Signals->PublishAttackWarning({}, 100, 10., NetworkID(Manager, Other));
	TestTrue(TEXT("Warnings registered"), Warning && Second && Environment && Unrelated);
	int32 DeathCount = 0;
	Combat->OnDeath.AddLambda([&](FMassEntityHandle Dead, uint32 NetID)
	{
		++DeathCount;
		TestTrue(TEXT("Death identity"), Dead == Target && NetID == ID && State.IsDead());
		Combat->QueueEffect(Other, EEffect::Damage, 15.f);
	});

	Combat->QueueEffect(Target, EEffect::Damage, 20.f);
	Combat->QueueEffect(Target, EEffect::Heal, 500.f);
	Combat->QueueEffectByNetworkID(ID, EEffect::Damage, 500.f);
	Combat->Tick(0);
	TestEqual(TEXT("Lethal damage clamps and locks health"), Health(Manager, Target), 0.f);
	TestEqual(TEXT("One death event"), DeathCount, 1);
	TestTrue(TEXT("Dead"), Request.bDead && State.IsDead());
	Request.PlayAttack(2.);
	Request.CancelClip();
	TestFalse(TEXT("Cannot override death with Hit"), Request.PlayClip(Clips, TEXT("Hit"), 2.));
	TestEqual(TEXT("Death locked"), int32(Request.ActionClip), 2);
	TestFalse(TEXT("Warning cancelled"), Signals->CancelAttackWarning(Warning));
	TestFalse(TEXT("All source warnings cancelled"), Signals->CancelAttackWarning(Second));
	TestEqual(TEXT("Reject late warning from dead source"), Signals->PublishAttackWarning({}, 100, 10., ID), 0);
	TestTrue(TEXT("Environment unaffected"), Signals->CancelAttackWarning(Environment));
	TestTrue(TEXT("Different source unaffected"), Signals->CancelAttackWarning(Unrelated));
	TestEqual(TEXT("Callback is deferred"), Health(Manager, Other), 100.f);
	World->TimeSeconds = 3.99;
	Combat->Tick(0);
	TestEqual(TEXT("Callback next tick"), Health(Manager, Other), 90.f);
	TestTrue(TEXT("Slow clip gets full three seconds"), Manager.IsEntityActive(Target));
	World->TimeSeconds = 4.1;
	Combat->Tick(0);
	TestTrue(TEXT("Hold final pose"), Manager.IsEntityActive(Target));
	World->TimeSeconds = 4.36;
	Combat->Tick(0);
	TestFalse(TEXT("Despawn on deadline"), Manager.IsEntityValid(Target));
	TestFalse(TEXT("No stale warning blocker"), Combat->IsAwaitingDespawn(ID));
	Combat->QueueEffect(Target, EEffect::Damage, 500.f);
	Combat->Tick(0);
	TestEqual(TEXT("Stale handle ignored"), DeathCount, 1);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACMassCombatGridTest, "AshenCrown.Mass.Combat.Area",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACMassCombatGridTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	auto* Combat = World->GetSubsystem<UACMassCombatSubsystem>();
	if (!TestNotNull(TEXT("Combat"), Combat)) return false;
	auto& Manager = UE::Mass::Utils::GetEntityManagerChecked(*World);
	TArray<FMassEntityHandle> Group;
	TArray<FVector> Positions;
	const FVector Center(-400., -400., 10.);
	Positions.Add(Center);
	Positions.Add(Center + FVector(140., 0., 50.));
	Positions.Add(Center + FVector(140.01, 0., 0.));
	Positions.Add(Center + FVector(0., 0., -50.01));
	FRandomStream Random(1776);
	while (Positions.Num() < 5000)
	{
		Positions.Add(FVector(Random.FRandRange(-3000.f, 3000.f), Random.FRandRange(-3000.f, 3000.f), Random.FRandRange(-80.f, 80.f)));
	}
	for (const FVector& P : Positions) Group.Add(MakeTarget(Manager, P));
	const uint32 Ignored = NetworkID(Manager, Group[0]);
	TArray<float> Expected;
	Expected.Init(100.f, Group.Num());
	// 하나의 배치에서 여러 번 겹치는 원형 공격을 전수 검사 결과와 비교
	for (const FVector& Origin : { Center, FVector::ZeroVector, FVector(1300., -1500., 0.) })
	{
		const float Radius = Origin == Center ? 100.f : 605.f;
		Combat->QueueAreaEffect(Origin, Radius, 50.f, EEffect::Damage, 15.f, Ignored);
		for (int32 I = 1; I < Group.Num(); ++I)
		{
			if (FVector::Dist2D(Origin, Positions[I]) <= Radius + 40. && FMath::Abs(Origin.Z - Positions[I].Z) <= 50.)
			{
				Expected[I] -= 10.f;
			}
		}
	}
	Combat->Tick(0);
	int32 Changed = 0;
	for (int32 I = 0; I < Group.Num(); ++I)
	{
		if (Health(Manager, Group[I]) != Expected[I])
		{
			AddError(FString::Printf(TEXT("Area mismatch at %s, expected %.2f, actual %.2f"), *Positions[I].ToString(),
				Expected[I], Health(Manager, Group[I])));
			return false;
		}
		Changed += Expected[I] < 100.f;
	}
	AddInfo(FString::Printf(TEXT("5000 targets, 3 queries, %d affected, no mismatches"), Changed));
	TestTrue(TEXT("Hit and miss samples"), Changed > 1 && Changed < Group.Num());
	Manager.GetFragmentDataChecked<FTransformFragment>(Group[1]).GetMutableTransform().SetLocation(FVector(80000, 0, 0));
	Combat->QueueAreaEffect(Center, 100.f, 50.f, EEffect::Damage, 15.f);
	Combat->Tick(0);
	TestEqual(TEXT("Moved out of grid"), Health(Manager, Group[1]), Expected[1]);
	TestEqual(TEXT("No exclusion by default"), Health(Manager, Group[0]), 90.f);
	TestEqual(TEXT("Beyond radius"), Health(Manager, Group[2]), Expected[2]);
	TestEqual(TEXT("Different floor"), Health(Manager, Group[3]), Expected[3]);
	Combat->QueueAreaEffect({}, 1.e30f, 500.f, EEffect::Heal, 100.f);
	Combat->Tick(0);
	TestEqual(TEXT("Huge radius falls back to bounded scan"), Health(Manager, Group[1]), 100.f);

	int32 Deaths = 0;
	Combat->OnDeath.AddLambda([&](FMassEntityHandle, uint32) { ++Deaths; });
	Combat->QueueAreaEffect({}, 100000.f, 500.f, EEffect::Damage, 500.f);
	Combat->QueueAreaEffect({}, 100000.f, 500.f, EEffect::Damage, 500.f);
	Combat->QueueAreaEffect({}, 100000.f, 500.f, EEffect::Heal, 500.f);
	Combat->Tick(0);
	TestEqual(TEXT("Only one death per target"), Deaths, Group.Num());
	TestEqual(TEXT("No resurrection"), Health(Manager, Group[1]), 0.f);
	World->TimeSeconds = 100.;
	Combat->Tick(0);
	const auto Active = [&](FMassEntityHandle Entity) { return Manager.IsEntityActive(Entity); };
	TestTrue(TEXT("Mass removal spread over ticks"), Group.ContainsByPredicate(Active));
	for (int32 Tick = 0; Tick < 50; ++Tick) Combat->Tick(0);
	TestFalse(TEXT("All expired entities removed"), Group.ContainsByPredicate(Active));
	return true;
}

#if UE_REPLICATION_COMPILE_SERVER_CODE
IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACMassCombatBudgetTest, "AshenCrown.Mass.Combat.ReplicationBudget",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACMassCombatBudgetTest::RunTest(const FString& Parameters)
{
	FACMassReplicationLimits Limits;
	Limits.PoseChecksPerUpdate = 4;
	FACMassReplicationBudget Budget;
	TMap<FMassNetworkID, FMassReplicatedAgentHandle> Live;
	Budget.BeginGather(1);
	for (uint32 ID = 1; ID <= 12; ++ID)
	{
		Live.Add(FMassNetworkID(ID));
		// 1~4는 오래 대기한 이동, 5~12는 모두 정지 상태에서 피격
		Budget.Observe(ID, 100.f, false, false, double(ID), false, false, ID >= 5);
	}
	Budget.Plan(Limits, Live, 20.);
	int32 Hits = 0;
	int32 Movement = 0;
	for (uint32 ID = 1; ID <= 12; ++ID)
	{
		if (!Budget.TryCheckPose(ID)) continue;
		Budget.NoteChanged(ID);
		if (ID >= 5) ++Hits;
		else ++Movement;
		TestFalse(TEXT("No duplicate sends"), Budget.TryCheckPose(ID));
	}
	TestEqual(TEXT("Prioritize stationary hits"), Hits, 2);
	TestEqual(TEXT("Keep overdue movement slots"), Movement, 2);
	TestEqual(TEXT("Respect changes cap"), Hits + Movement, Limits.PoseChecksPerUpdate);
	return true;
}
#endif

#endif
