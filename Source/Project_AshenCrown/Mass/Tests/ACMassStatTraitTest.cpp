#include "Project_AshenCrown/Mass/Stats/ACMassStatTrait.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "Engine/World.h"
#include "MassEntityConfigAsset.h"
#include "MassEntityManager.h"
#include "MassEntityUtils.h"
#include "MassSpawnerSubsystem.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include <limits>

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACMassStatSpawnTest, "AshenCrown.Mass.Stats.Spawn", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACMassStatSpawnTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UMassSpawnerSubsystem* Spawner = World->GetSubsystem<UMassSpawnerSubsystem>();
	if (!TestNotNull(TEXT("Mass spawner"), Spawner)) return false;

	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FACMassStatRow::StaticStruct();
	FACMassStatRow Row;
	Row.MaxHealth = 375.f;
	Row.AttackPower = 23.f;
	Row.UnitState = EACUnitState::Chase;
	Table->AddRow(TEXT("First"), Row);
	Row.MaxHealth = 750.f;
	Row.UnitState = EACUnitState::March;
	Table->AddRow(TEXT("Second"), Row);

	auto MakeConfig = [Table](FName Name)
	{
		UMassEntityConfigAsset* Config = NewObject<UMassEntityConfigAsset>();
		UACMassStatTrait* Trait = NewObject<UACMassStatTrait>(Config);
		Trait->StatRow.DataTable = Table;
		Trait->StatRow.RowName = Name;
		Config->GetMutableConfig().AddTrait(*Trait);
		return Config;
	};

	UMassEntityConfigAsset* First = MakeConfig(TEXT("First"));
	UMassEntityConfigAsset* Second = MakeConfig(TEXT("Second"));
	TArray<FMassEntityHandle> Group;
	TArray<FMassEntityHandle> Other;
	Spawner->SpawnEntities(First->GetOrCreateEntityTemplate(*World), 5000, Group);
	Spawner->SpawnEntities(Second->GetOrCreateEntityTemplate(*World), 1, Other);
	ON_SCOPE_EXIT
	{
		Spawner->DestroyEntities(Group);
		Spawner->DestroyEntities(Other);
	};
	if (!TestEqual(TEXT("Crowd size"), Group.Num(), 5000) || !TestEqual(TEXT("Second row"), Other.Num(), 1)) return false;

	FMassEntityManager& Manager = UE::Mass::Utils::GetEntityManagerChecked(*World);
	const auto* Shared = Manager.GetConstSharedFragmentDataPtr<FACMassStatParameters>(Group[0]);
	if (!TestNotNull(TEXT("Shared stats"), Shared)) return false;
	TestEqual(TEXT("Selected row attack power"), Shared->Stats.AttackPower, 23.f);
	TestEqual(TEXT("Selected row max health"), Shared->Stats.MaxHealth, 375.f);

	// 여러 청크에 걸쳐 기본 스탯을 공유하고 체력과 행동 상태는 개체별로 초기화되는지 확인
	for (const FMassEntityHandle Entity : Group)
	{
		const auto* Health = Manager.GetFragmentDataPtr<FACMassHealthFragment>(Entity);
		if (!Health || Health->Health != 375.f || Manager.GetConstSharedFragmentDataPtr<FACMassStatParameters>(Entity) != Shared)
		{
			AddError(TEXT("Missing health, incorrect initial value or unshared stats"));
			return false;
		}
		const auto* AI = Manager.GetFragmentDataPtr<FACMassAIFragment>(Entity);
		if (!AI || AI->UnitState != EACUnitState::Chase || AI->Target.IsSet() || AI->bAttackPending
			|| AI->NextSearchTime != 0.0 || AI->NextAttackTime != 0.0 || AI->HitTime != 0.0)
		{
			AddError(TEXT("Missing AI fragment or incorrect initial AI state"));
			return false;
		}
	}
	auto& FirstAI = Manager.GetFragmentDataChecked<FACMassAIFragment>(Group[0]);
	FirstAI.UnitState = EACUnitState::Attack;
	FirstAI.Target = Other[0];
	FirstAI.bAttackPending = true;
	const auto& NeighborAI = Manager.GetFragmentDataChecked<FACMassAIFragment>(Group[1]);
	TestEqual(TEXT("Independent current state"), NeighborAI.UnitState, EACUnitState::Chase);
	TestFalse(TEXT("Independent target"), NeighborAI.Target.IsSet());
	TestFalse(TEXT("Independent pending attack"), NeighborAI.bAttackPending);
	TestEqual(TEXT("Unchanged shared initial state"), Shared->Stats.UnitState, EACUnitState::Chase);
	TestEqual(TEXT("Different row initial state"), Manager.GetFragmentDataChecked<FACMassAIFragment>(Other[0]).UnitState, EACUnitState::March);

	Manager.GetFragmentDataChecked<FACMassHealthFragment>(Group[0]).Health = 1.f;
	TestEqual(TEXT("Independent current health"), Manager.GetFragmentDataChecked<FACMassHealthFragment>(Group[1]).Health, 375.f);
	TestEqual(TEXT("Unchanged shared maximum"), Shared->Stats.MaxHealth, 375.f);
	TestEqual(TEXT("Different row initial health"), Manager.GetFragmentDataChecked<FACMassHealthFragment>(Other[0]).Health, 750.f);
	TestEqual(TEXT("Different row shared maximum"), Manager.GetConstSharedFragmentDataChecked<FACMassStatParameters>(Other[0]).Stats.MaxHealth, 750.f);
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACMassStatBindingTest, "AshenCrown.Mass.Stats.Binding", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACMassStatBindingTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	ON_SCOPE_EXIT { World->DestroyWorld(false); };
	UMassEntityConfigAsset* Config = NewObject<UMassEntityConfigAsset>();
	UACMassStatTrait* Trait = NewObject<UACMassStatTrait>(Config);
	Config->GetMutableConfig().AddTrait(*Trait);
	// 잘못된 연결 네 건에 대해 에디터가 Trait별 오류와 템플릿 검증 요약을 각각 출력
#if WITH_UNREAL_DEVELOPER_TOOLS && WITH_EDITOR
#if WITH_EDITORONLY_DATA && WITH_MASSENTITY_DEBUG
	AddExpectedError(TEXT("trait-specific validation failed"), EAutomationExpectedErrorFlags::Contains, 4);
#endif
	AddExpectedError(TEXT("Mass Entity Template validation:"), EAutomationExpectedErrorFlags::Contains, 4);
#endif
	auto Reject = [&](const TCHAR* Expected)
	{
		AddExpectedError(Expected, EAutomationExpectedErrorFlags::Contains, 1);
		TestFalse(TEXT("Invalid stat binding"), Config->GetMutableConfig().ValidateEntityTemplate(*World));
	};

	Reject(TEXT("Table=None"));
	UDataTable* Table = NewObject<UDataTable>();
	Table->RowStruct = FTableRowBase::StaticStruct();
	Trait->StatRow.DataTable = Table;
	Trait->StatRow.RowName = TEXT("Missing");
	Reject(TEXT("AC Mass Stat Row"));
	Table->RowStruct = FACMassStatRow::StaticStruct();
	Reject(TEXT("Row=Missing"));
	FACMassStatRow Row;
	Row.MaxHealth = 0.f;
	Table->AddRow(TEXT("Invalid"), Row);
	Trait->StatRow.RowName = TEXT("Invalid");
	Reject(TEXT("Field=MaxHealth"));
	Row.MaxHealth = 100.f;
	Table->AddRow(TEXT("Valid"), Row);
	Trait->StatRow.RowName = TEXT("Valid");
	TestTrue(TEXT("Corrected stat binding"), Config->GetMutableConfig().ValidateEntityTemplate(*World));
	return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACMassStatRowTest, "AshenCrown.Mass.Stats.Validation", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACMassStatRowTest::RunTest(const FString& Parameters)
{
	FACMassStatRow Row;
	TestNull(TEXT("Valid defaults"), Row.GetInvalidField());
	TestEqual(TEXT("Default initial state"), Row.UnitState, EACUnitState::March);
	Row.MaxHealth = 0.f;
	TestNotNull(TEXT("Reject zero maximum health"), Row.GetInvalidField());
	Row.MaxHealth = 1.f;
	Row.AttackSpeed = std::numeric_limits<float>::quiet_NaN();
	TestNotNull(TEXT("Reject NaN"), Row.GetInvalidField());
	Row.AttackSpeed = 0.f;
	Row.ExpReward = -1;
	TestNotNull(TEXT("Reject negative rewards"), Row.GetInvalidField());
	return true;
}

#endif
