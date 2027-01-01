#include "AbilitySystem/Abilities/Movement/ACGA_Mobility.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Misc/AutomationTest.h"


IMPLEMENT_SIMPLE_AUTOMATION_TEST(FACPlayerMobilityTest, "AshenCrown.Player.Mobility.TagRequirements",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)

bool FACPlayerMobilityTest::RunTest(const FString& Parameters)
{
    const UACGA_Mobility* Mobility = GetDefault<UACGA_Mobility>();
    UACAbilitySystemComponent* ASC = NewObject<UACAbilitySystemComponent>();
    const auto PassesTags = [&]() { return Mobility->DoesAbilitySatisfyTagRequirements(*ASC); };

    // 어빌리티 분류와 입력 매핑은 서로 독립적으로 관리
    TestTrue(TEXT("Mobility ability category"), Mobility->GetAssetTags().HasTagExact(ACGameplayTags::Ability_Mobility));
    TestFalse(TEXT("Input belongs to the ability spec"), Mobility->GetAssetTags().HasTagExact(ACGameplayTags::Input_Mobility));
    TestTrue(TEXT("Sprint is not required"), PassesTags());

    ASC->AddLooseGameplayTag(ACGameplayTags::State_Sprinting);
    TestTrue(TEXT("Sprint allows mobility"), PassesTags());
    ASC->RemoveLooseGameplayTag(ACGameplayTags::State_Sprinting);

    // 공통 발동 제한을 하나씩 적용하고 해제 직후의 복구 확인
    const FGameplayTag Blockers[] =
    {
        ACGameplayTags::State_UsingMobility, ACGameplayTags::Cooldown_Mobility,
        ACGameplayTags::State_Downed, ACGameplayTags::State_Dead
    };
    for (const FGameplayTag& Tag : Blockers)
    {
        ASC->AddLooseGameplayTag(Tag);
        TestFalse(*Tag.ToString(), PassesTags());
        ASC->RemoveLooseGameplayTag(Tag);
        TestTrue(TEXT("Unblocked after tag removal"), PassesTags());
    }

    const FGameplayTagContainer Category(ACGameplayTags::Ability_Mobility);
    ASC->BlockAbilitiesWithTags(Category);
    TestFalse(TEXT("Block all mobility abilities by category"), PassesTags());
    ASC->UnBlockAbilitiesWithTags(Category);
    TestTrue(TEXT("Category unblocked"), PassesTags());
    return true;
}

#endif
