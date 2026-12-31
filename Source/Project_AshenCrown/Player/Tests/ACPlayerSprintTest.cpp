#include "Player/Movement/ACPlayerMovementComponent.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Attributes/ACAttributeSet.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Character/Data/ACCharacterDefinition.h"
#include "Components/BoxComponent.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "Misc/AutomationTest.h"
#include "Misc/ScopeExit.h"
#include "Player/ACPlayerCharacter.h"
#include "Player/ACPlayerState.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACPlayerSprintTest, "AshenCrown.Player.Sprint.Movement",
	EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACPlayerSprintTest::RunTest(const FString& Parameters)
{
	UWorld* World = UWorld::CreateWorld(EWorldType::Game, false);
	if (!TestNotNull(TEXT("Test world"), World)) return false;
	GEngine->CreateNewWorldContext(EWorldType::Game).SetCurrentWorld(World);
	ON_SCOPE_EXIT
	{
		World->DestroyWorld(false);
		GEngine->DestroyWorldContext(World);
	};
	World->InitializeActorsForPlay(FURL());

	// 에셋이나 테스트 맵 없이 지상 이동과 감속을 실제 이동 컴포넌트로 검증
	AActor* Floor = World->SpawnActor<AActor>();
	if (!TestNotNull(TEXT("Test floor"), Floor)) return false;
	UBoxComponent* Box = NewObject<UBoxComponent>(Floor);
	Floor->SetRootComponent(Box);
	Box->SetBoxExtent(FVector(5000.0, 5000.0, 10.0));
	Box->SetCollisionProfileName(TEXT("BlockAll"));
	Box->RegisterComponent();

	AACPlayerCharacter* Player = World->SpawnActor<AACPlayerCharacter>(FVector(0, 0, 108), FRotator::ZeroRotator);
	AACPlayerState* State = World->SpawnActor<AACPlayerState>();
	if (!TestNotNull(TEXT("Player"), Player) || !TestNotNull(TEXT("PlayerState"), State)) return false;

	// 어빌리티가 하나도 없는 캐릭터도 능력치와 이동 상태를 사용할 수 있어야 함
	UACCharacterDefinition* Definition = NewObject<UACCharacterDefinition>(Player);
	UDataTable* Table = NewObject<UDataTable>(Definition);
	Table->RowStruct = FACCharacterStatRow::StaticStruct();
	FACCharacterStatRow Stats;
	Stats.MaxHealth = 375.0f;
	Table->AddRow(TEXT("Test"), Stats);
	Definition->BaseStats.DataTable = Table;
	Definition->BaseStats.RowName = TEXT("Test");
	const auto* DefinitionProperty = FindFProperty<FObjectProperty>(Player->GetClass(), TEXT("CharacterDefinition"));
	if (!TestNotNull(TEXT("Character definition property"), DefinitionProperty)) return false;
	DefinitionProperty->SetObjectPropertyValue_InContainer(Player, Definition);
	Player->SetPlayerState(State);
	UACAbilitySystemComponent* ASC = Player->GetACAbilitySystemComponent();
	if (!TestNotNull(TEXT("Bound ASC"), ASC)) return false;
	TestEqual(TEXT("Health without abilities"), Player->GetACAttributeSet()->GetHealth(), Stats.MaxHealth);
	TestTrue(TEXT("No ability granted"), ASC->GetActivatableAbilities().IsEmpty());

	auto* Movement = CastChecked<UACPlayerMovementComponent>(Player->GetCharacterMovement());
	Movement->bRunPhysicsWithNoController = true;
	Movement->SetMovementMode(MOVE_Walking);
	constexpr float Step = 1.0f / 60.0f;
	auto Advance = [&](int32 Frames, bool bMove)
	{
		for (int32 Index = 0; Index < Frames; ++Index)
		{
			if (bMove) Player->AddMovementInput(FVector::ForwardVector, 1.0f, true);
			Movement->TickComponent(Step, LEVELTICK_All, &Movement->PrimaryComponentTick);
		}
	};
	auto TagCount = [&]() { return ASC->GetTagCount(ACGameplayTags::State_Sprinting); };

	TestFalse(TEXT("No walk input at spawn"), Movement->WantsToWalk());
	TestEqual(TEXT("Default run speed"), Movement->GetMaxSpeed(), 425.0f);
	TestEqual(TEXT("Walk speed"), Movement->MaxWalkSpeed, 166.0f);

	// 키를 누른 프레임과 놓은 프레임이 같은 이동으로 병합되지 않도록 확인
	auto* Prediction = static_cast<FNetworkPredictionData_Client_Character*>(Movement->GetPredictionData_Client());
	FSavedMovePtr Run = Prediction->AllocateNewMove();
	Run->SetMoveFor(Player, Step, FVector::ForwardVector, *Prediction);
	Movement->SetWantsToWalk(true);
	FSavedMovePtr Walk = Prediction->AllocateNewMove();
	Walk->SetMoveFor(Player, Step, FVector::ForwardVector, *Prediction);
	TestFalse(TEXT("Default run uses no walk flag"), (Run->GetCompressedFlags() & FSavedMove_Character::FLAG_Custom_0) != 0);
	TestTrue(TEXT("Walk input saved"), (Walk->GetCompressedFlags() & FSavedMove_Character::FLAG_Custom_0) != 0);
	TestFalse(TEXT("Keep Shift press"), Run->CanCombineWith(Walk, Player, 0.125f));
	TestFalse(TEXT("Keep Shift release"), Walk->CanCombineWith(Run, Player, 0.125f));
	Walk->Clear();
	TestEqual(TEXT("Pooled move resets input"), Walk->GetCompressedFlags(), Run->GetCompressedFlags());

	// Shift를 먼저 누른 채 출발하면 가속 전부터 걷기로 판정
	Advance(3, false);
	TestEqual(TEXT("Holding Shift while idle"), TagCount(), 0);
	TestFalse(TEXT("Walk start with Shift held"), Movement->IsSprintActive());
	Advance(30, true);
	TestTrue(TEXT("Holding Shift caps speed at walk"), FMath::IsNearlyEqual(Movement->Velocity.Size2D(), 166.0, 0.1));
	TestEqual(TEXT("Walking has no sprint tag"), TagCount(), 0);
	Advance(30, false);
	Movement->SetWantsToWalk(false);
	TestEqual(TEXT("Releasing Shift while idle adds no tag"), TagCount(), 0);
	Advance(1, true);
	TestTrue(TEXT("Run start before full speed"), Movement->IsSprintActive() && !Movement->IsSprinting());
	Advance(30, true);
	TestEqual(TEXT("Sustained sprint adds one tag"), TagCount(), 1);
	TestTrue(TEXT("Running reaches full speed"), FMath::IsNearlyEqual(Movement->Velocity.Size2D(), 425.0, 0.1));

	// 이동 중 Shift 전환과 상태 제한 해제 이후의 입력 유지 확인
	Movement->SetWantsToWalk(true);
	TestEqual(TEXT("Shift immediately removes sprint tag"), TagCount(), 0);
	Advance(30, true);
	TestTrue(TEXT("Run slows to walk"), FMath::IsNearlyEqual(Movement->Velocity.Size2D(), 166.0, 0.1));
	ASC->AddLooseGameplayTag(ACGameplayTags::State_Guarding);
	Advance(2, true);
	ASC->RemoveLooseGameplayTag(ACGameplayTags::State_Guarding);
	TestTrue(TEXT("Guard preserves Shift input"), Movement->WantsToWalk());
	Movement->SetMovementMode(MOVE_Falling);
	Movement->SetMovementMode(MOVE_Walking);
	Advance(20, true);
	TestFalse(TEXT("Stay walking after guard and landing"), Movement->IsSprintActive());
	Movement->SetWantsToWalk(false);
	TestEqual(TEXT("Wait for acceleration before tagging"), TagCount(), 0);
	Advance(30, true);
	TestEqual(TEXT("Release Shift while moving resumes run"), TagCount(), 1);

	const FGameplayTag Blockers[] = {
		ACGameplayTags::State_Guarding, ACGameplayTags::State_Parrying, ACGameplayTags::State_Aiming,
		ACGameplayTags::State_Sliding, ACGameplayTags::State_Downed, ACGameplayTags::State_Dead
	};
	for (const FGameplayTag& Blocker : Blockers)
	{
		ASC->AddLooseGameplayTag(Blocker);
		TestFalse(TEXT("Block sprint before the next movement update"), Movement->IsSprinting());
		const bool bBlocked = Blocker == ACGameplayTags::State_Downed || Blocker == ACGameplayTags::State_Dead;
		TestEqual(TEXT("Restricted speed"), Movement->GetMaxSpeed(), bBlocked ? 0.0f : Movement->MaxWalkSpeed);
		Advance(1, true);
		TestEqual(*Blocker.ToString(), TagCount(), 0);
		ASC->RemoveLooseGameplayTag(Blocker);
		Advance(20, true);
		TestEqual(TEXT("Resume without Shift"), TagCount(), 1);
	}

	Movement->SetMovementMode(MOVE_Falling);
	TestEqual(TEXT("No sprint in air"), TagCount(), 0);
	Movement->SetMovementMode(MOVE_Walking);
	Advance(20, true);
	TestEqual(TEXT("Resume on landing"), TagCount(), 1);
	Advance(30, false);
	TestEqual(TEXT("Stopping a default run"), TagCount(), 0);
	Advance(30, true);

	// 다른 시스템에서 같은 태그를 부여했어도 이동 컴포넌트가 더한 수량만 회수
	ASC->AddLooseGameplayTag(ACGameplayTags::State_Sprinting, 1, EGameplayTagReplicationState::SimulatedTagOnly);
	Movement->SetWantsToWalk(true);
	TestEqual(TEXT("Keep the external tag"), TagCount(), 1);
	TestEqual(TEXT("Walk speed restored"), Movement->GetMaxSpeed(), Movement->MaxWalkSpeed);
	ASC->RemoveLooseGameplayTag(ACGameplayTags::State_Sprinting, 1, EGameplayTagReplicationState::SimulatedTagOnly);
	TestEqual(TEXT("No remaining tag"), TagCount(), 0);

	Movement->SetWantsToWalk(false);
	Advance(30, true);
	TestEqual(TEXT("Sprint before unpossess"), TagCount(), 1);
	Player->SetPlayerState(nullptr);
	TestEqual(TEXT("No stale tag on PlayerState"), TagCount(), 0);
	Player->SetPlayerState(State);
	Movement->SetWantsToWalk(true);
	Player->SetPlayerState(nullptr);
	TestFalse(TEXT("No stale walk input"), Movement->WantsToWalk());
	Player->SetPlayerState(State);
	TestTrue(TEXT("Run by default after repossession"), Movement->IsSprintActive());
	return true;
}

#endif
