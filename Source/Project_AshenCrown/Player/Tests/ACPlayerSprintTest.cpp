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
	Box->SetBoxExtent(FVector(20000.0, 5000.0, 10.0));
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
	const auto Resource = [&]() { return Player->GetACAttributeSet()->GetResource(); };

	TestFalse(TEXT("No sprint input at spawn"), Movement->WantsToSprint());
	TestFalse(TEXT("No walk input at spawn"), Movement->WantsToWalk());
	TestEqual(TEXT("Default run speed"), Movement->GetMaxSpeed(), 425.0f);
	TestEqual(TEXT("Restricted walk speed"), Movement->MaxWalkSpeed, 166.0f);
	TestTrue(TEXT("Default run uses RunStart"), Movement->IsRunActive());
	Advance(30, true);
	TestTrue(TEXT("Default run reaches 425"), FMath::IsNearlyEqual(Movement->Velocity.Size2D(), 425.0, 0.1));
	TestEqual(TEXT("Default running is not sprinting"), TagCount(), 0);

	// Ctrl과 Shift를 함께 누른 프레임도 입력 두 개를 따로 보관
	auto* Prediction = static_cast<FNetworkPredictionData_Client_Character*>(Movement->GetPredictionData_Client());
	FSavedMovePtr Run = Prediction->AllocateNewMove();
	Run->SetMoveFor(Player, Step, FVector::ForwardVector, *Prediction);
	Movement->SetWantsToSprint(true);
	FSavedMovePtr Sprint = Prediction->AllocateNewMove();
	Sprint->SetMoveFor(Player, Step, FVector::ForwardVector, *Prediction);
	TestFalse(TEXT("Run has no sprint flag"), (Run->GetCompressedFlags() & FSavedMove_Character::FLAG_Custom_0) != 0);
	TestTrue(TEXT("Sprint input saved"), (Sprint->GetCompressedFlags() & FSavedMove_Character::FLAG_Custom_0) != 0);
	TestFalse(TEXT("Keep Shift press"), Run->CanCombineWith(Sprint, Player, 0.125f));
	TestFalse(TEXT("Keep Shift release"), Sprint->CanCombineWith(Run, Player, 0.125f));
	Movement->SetWantsToWalk(true);
	FSavedMovePtr Both = Prediction->AllocateNewMove();
	Both->SetMoveFor(Player, Step, FVector::ForwardVector, *Prediction);
	TestTrue(TEXT("Ctrl saved separately"), (Both->GetCompressedFlags() & FSavedMove_Character::FLAG_Custom_1) != 0);
	TestTrue(TEXT("Ctrl preserves Shift flag"), (Both->GetCompressedFlags() & FSavedMove_Character::FLAG_Custom_0) != 0);
	TestFalse(TEXT("Keep Ctrl press"), Sprint->CanCombineWith(Both, Player, 0.125f));
	TestFalse(TEXT("Keep Ctrl release"), Both->CanCombineWith(Sprint, Player, 0.125f));
	Both->Clear();
	TestEqual(TEXT("Clear both input flags"), Both->GetCompressedFlags(), Run->GetCompressedFlags());
	Movement->SetWantsToWalk(false);
	Sprint->Clear();
	TestEqual(TEXT("Pooled move resets input"), Sprint->GetCompressedFlags(), Run->GetCompressedFlags());

	// 달리는 도중 Shift를 누르면 속도 상한을 먼저 변경하고 가속 후에만 태그 부여
	TestEqual(TEXT("Sprint speed requested"), Movement->GetMaxSpeed(), 600.0f);
	TestEqual(TEXT("No tag before accelerating"), TagCount(), 0);
	Advance(30, true);
	TestTrue(TEXT("Shift reaches 600"), FMath::IsNearlyEqual(Movement->Velocity.Size2D(), 600.0, 0.1));
	TestEqual(TEXT("Sustained sprint adds one tag"), TagCount(), 1);
	const float BeforeWalk = Resource();
	Movement->SetWantsToWalk(true);
	TestEqual(TEXT("Ctrl immediately clears sprint tag"), TagCount(), 0);
	TestFalse(TEXT("Ctrl uses WalkStart"), Movement->IsRunActive());
	Advance(30, true);
	TestTrue(TEXT("Ctrl overrides Shift at 166"), FMath::IsNearlyEqual(Movement->Velocity.Size2D(), 166.0, 0.1));
	TestEqual(TEXT("Ctrl pauses consumption"), Resource(), BeforeWalk);
	Movement->SetWantsToWalk(false);
	Advance(30, true);
	TestTrue(TEXT("Releasing Ctrl resumes held Shift"), Movement->IsSprinting());
	Movement->SetWantsToSprint(false);
	TestEqual(TEXT("Shift release removes tag immediately"), TagCount(), 0);
	Advance(30, true);
	TestTrue(TEXT("Shift release returns to 425"), FMath::IsNearlyEqual(Movement->Velocity.Size2D(), 425.0, 0.1));
	Advance(30, false);

	// 제자리 Shift와 전력질주 출발 구분
	Movement->SetWantsToSprint(true);
	Advance(3, false);
	TestEqual(TEXT("No sprint while idle"), TagCount(), 0);
	Advance(1, true);
	TestTrue(TEXT("Sprint also uses RunStart before accelerating"), Movement->IsRunActive() && !Movement->IsSprinting());
	Advance(30, true);
	TestEqual(TEXT("Sprint after starting with Shift"), TagCount(), 1);

	// 마법사처럼 전력질주가 없는 직업은 입력이 전달돼도 기본 달리기와 자원 유지
	Definition->bCanSprint = false;
	const float ResourceBefore = Resource();
	Advance(30, true);
	TestTrue(TEXT("Disabled sprint preserves run"), Movement->IsRunActive() && !Movement->IsSprinting());
	TestTrue(TEXT("Disabled sprint caps speed at 425"), FMath::IsNearlyEqual(Movement->Velocity.Size2D(), 425.0, 0.1));
	TestEqual(TEXT("No sprint tag when disabled"), TagCount(), 0);
	Movement->SetWantsToWalk(true);
	Advance(120, true);
	TestEqual(TEXT("Mage can walk"), Movement->GetMaxSpeed(), 166.0f);
	TestEqual(TEXT("No mana drain or regeneration"), Resource(), ResourceBefore);
	Movement->SetWantsToWalk(false);
	Movement->SetWantsToSprint(false);
	Definition->bCanSprint = true;
	Advance(480, false);
	Movement->SetWantsToSprint(true);
	Advance(30, true);
	TestEqual(TEXT("Resume when allowed"), TagCount(), 1);

	const FGameplayTag Blockers[] = {
		ACGameplayTags::State_Guarding, ACGameplayTags::State_Parrying, ACGameplayTags::State_Aiming,
		ACGameplayTags::State_UsingMobility, ACGameplayTags::State_Downed, ACGameplayTags::State_Dead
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
		TestTrue(TEXT("Restriction preserves Shift"), Movement->WantsToSprint());
		TestEqual(TEXT("Resume with Shift held"), TagCount(), 1);
	}

	Movement->SetMovementMode(MOVE_Falling);
	TestEqual(TEXT("No sprint in air"), TagCount(), 0);
	Movement->SetMovementMode(MOVE_Walking);
	Advance(20, true);
	TestEqual(TEXT("Resume on landing"), TagCount(), 1);
	Advance(30, false);
	TestEqual(TEXT("Stopping while holding Shift"), TagCount(), 0);
	Advance(30, true);

	// 다른 시스템에서 같은 태그를 부여했어도 이동 컴포넌트가 더한 수량만 회수
	ASC->AddLooseGameplayTag(ACGameplayTags::State_Sprinting, 1, EGameplayTagReplicationState::SimulatedTagOnly);
	Movement->SetWantsToSprint(false);
	TestEqual(TEXT("Keep the external tag"), TagCount(), 1);
	TestEqual(TEXT("Run speed restored"), Movement->GetMaxSpeed(), 425.0f);
	ASC->RemoveLooseGameplayTag(ACGameplayTags::State_Sprinting, 1, EGameplayTagReplicationState::SimulatedTagOnly);
	TestEqual(TEXT("No remaining tag"), TagCount(), 0);

	Movement->SetWantsToSprint(true);
	Advance(30, true);
	TestEqual(TEXT("Sprint before unpossess"), TagCount(), 1);
	Player->SetPlayerState(nullptr);
	TestEqual(TEXT("No stale tag on PlayerState"), TagCount(), 0);
	TestFalse(TEXT("No stale sprint input"), Movement->WantsToSprint());
	Player->SetPlayerState(State);
	TestTrue(TEXT("Run by default after repossession"), Movement->IsRunActive());
	TestEqual(TEXT("Default speed after repossession"), Movement->GetMaxSpeed(), 425.0f);

	// 제자리에서는 회복만 허용하고 실제 전력질주 기준으로 초당 소모량 확인
	Advance(480, false);
	Movement->SetWantsToSprint(true);
	Advance(60, false);
	TestEqual(TEXT("Idle Shift costs nothing"), Resource(), Stats.MaxResource);
	Advance(30, true);
	const float AfterStart = Resource();
	TestTrue(TEXT("No cost before accelerating past run speed"), AfterStart < 100.0f && AfterStart > 90.0f);
	Advance(60, true);
	TestTrue(TEXT("Drain 20 per second"), FMath::IsNearlyEqual(Resource(), AfterStart - 20.0f, 0.01f));
	Movement->SetWantsToSprint(false);
	const float BeforeDelay = Resource();
	Advance(60, true);
	TestTrue(TEXT("Wait one second before recovery"), FMath::IsNearlyEqual(Resource(), BeforeDelay, 0.01f));
	Advance(60, true);
	TestTrue(TEXT("Regenerate 15 per second"), FMath::IsNearlyEqual(Resource(), BeforeDelay + 15.0f, 0.01f));

	// 소진 직후 Ctrl 걷기 허용, Shift 재입력 전까지 자동 재질주 방지
	Movement->SetWantsToSprint(true);
	for (int32 Frame = 0; Frame < 400 && Resource() > 0.0f; ++Frame) Advance(1, true);
	TestEqual(TEXT("Exhaustion at zero"), Resource(), 0.0f);
	TestEqual(TEXT("No sprint tag when exhausted"), TagCount(), 0);
	TestEqual(TEXT("Run on exhaustion"), Movement->GetMaxSpeed(), 425.0f);
	Movement->SetWantsToWalk(true);
	Movement->SetWantsToSprint(false);
	Advance(90, true);
	TestEqual(TEXT("Walk while exhausted"), Movement->GetMaxSpeed(), 166.0f);
	Movement->SetWantsToWalk(false);
	Movement->SetWantsToSprint(true);
	TestEqual(TEXT("No early restart below 20 percent"), Movement->GetMaxSpeed(), 425.0f);
	Advance(105, true);
	TestTrue(TEXT("Recover with Shift held"), Resource() > 20.0f);
	TestEqual(TEXT("No automatic restart"), TagCount(), 0);
	Movement->SetWantsToSprint(false);
	Advance(2, true);
	Movement->SetWantsToSprint(true);
	Advance(30, true);
	TestEqual(TEXT("Sprint after recovery and release"), TagCount(), 1);
	const float BeforeDeath = Resource();
	ASC->AddLooseGameplayTag(ACGameplayTags::State_Dead);
	Advance(120, false);
	TestEqual(TEXT("Dead player does not regenerate"), Resource(), BeforeDeath);
	ASC->RemoveLooseGameplayTag(ACGameplayTags::State_Dead);
	Movement->SetWantsToWalk(true);
	Player->SetPlayerState(nullptr);
	TestFalse(TEXT("No stale Ctrl input"), Movement->WantsToWalk());
	TestFalse(TEXT("No stale Shift input"), Movement->WantsToSprint());
	return true;
}

#endif
