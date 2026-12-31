#include "Player/ACPlayerState.h"

#include "AbilitySystem/ACAbilitySystemComponent.h"
#include "AbilitySystem/Abilities/ACGameplayAbility.h"
#include "AbilitySystem/Abilities/Movement/ACMovementAbilities.h"
#include "AbilitySystem/Attributes/ACAttributeSet.h"
#include "AbilitySystem/Data/ACAbilitySet.h"
#include "AbilitySystem/Tags/ACGameplayTags.h"
#include "Character/Data/ACCharacterDefinition.h"
#include "Character/Data/ACCharacterStatRow.h"
#include "GameFramework/Character.h"
#include "GameplayAbilitySpec.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Templates/UnrealTemplate.h"

DEFINE_LOG_CATEGORY_STATIC(LogACPlayerState, Log, All);

namespace
{
    FGameplayTag GetInputRoot()
    {
        return FGameplayTag::RequestGameplayTag(FName(TEXT("Input")), false);
    }

    bool IsValidMaximum(float Value)
    {
        return FMath::IsFinite(Value) && Value >= 1.0f;
    }
}

// GAS 소유
AACPlayerState::AACPlayerState(const FObjectInitializer& ObjectInitializer)
    : Super(ObjectInitializer)
{
    ASC = CreateDefaultSubobject<UACAbilitySystemComponent>(TEXT("AbilitySystemComponent"));
    ASC->SetIsReplicated(true);
    ASC->SetReplicationMode(EGameplayEffectReplicationMode::Mixed);

    Attributes = CreateDefaultSubobject<UACAttributeSet>(TEXT("AttributeSet"));
    SetNetUpdateFrequency(30.0f);
}

UAbilitySystemComponent* AACPlayerState::GetAbilitySystemComponent() const
{
    return ASC.Get();
}

// 캐릭터 연결
bool AACPlayerState::BindAvatar(ACharacter* NewAvatar)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.GAS.BindAvatar");

    if (!IsValid(NewAvatar) || NewAvatar->GetPlayerState() != this)
    {
        return false;
    }

    if (!BoundAvatar.IsExplicitlyNull() && BoundAvatar.Get() != NewAvatar)
    {
        ResetAbilityInput();
    }

    BoundAvatar = NewAvatar;
    if (ASC->GetOwnerActor() == this && ASC->GetAvatarActor() == NewAvatar)
    {
        ASC->RefreshAbilityActorInfo();
    }
    else
    {
        ASC->InitAbilityActorInfo(this, NewAvatar);
    }

    return true;
}

void AACPlayerState::UnbindAvatar(ACharacter* OldAvatar)
{
    // 이전 캐릭터의 늦은 해제 요청으로 새 연결이 끊어지는 상황 방지
    if (!OldAvatar || BoundAvatar.Get() != OldAvatar)
    {
        return;
    }

    BoundAvatar.Reset();
    ResetAbilityInput();

    if (ASC->GetAvatarActor() == OldAvatar)
    {
        ASC->SetAvatarActor(nullptr);
    }
}

// 입력 해제 누락 복구
void AACPlayerState::ResetAbilityInput()
{
    const FGameplayTag InputRoot = GetInputRoot();
    TArray<FGameplayAbilitySpecHandle> ToCancel;

    for (FGameplayAbilitySpec& Spec : ASC->GetActivatableAbilities())
    {
        if (!Spec.GetDynamicSpecSourceTags().HasTag(InputRoot))
        {
            continue;
        }

        Spec.InputPressed = false;
        if (Spec.IsActive() && !Spec.PendingRemove)
        {
            ToCancel.Add(Spec.Handle);
        }
    }

    // 취소 콜백이 기술 목록을 변경할 수 있어 순회 후 처리
    for (const FGameplayAbilitySpecHandle& Handle : ToCancel)
    {
        ASC->CancelAbilityHandle(Handle);
    }
}

// 입력 태그 및 부여 데이터 사전 검사
static bool BuildStartupSpecs(
    const UACAbilitySystemComponent& Component,
    const UACCharacterDefinition& Definition,
    TArray<FGameplayAbilitySpec>& OutSpecs)
{
    // 모든 세트를 검증한 뒤에만 ASC 변경
    const FGameplayTag InputRoot = GetInputRoot();
    TMap<FGameplayTag, UClass*> UsedTags;

    for (const FGameplayAbilitySpec& Existing : Component.GetActivatableAbilities())
    {
        if (Existing.Ability && !Existing.PendingRemove)
        {
            for (const FGameplayTag& Tag : Existing.GetDynamicSpecSourceTags())
            {
                UsedTags.Add(Tag, Existing.Ability->GetClass());
            }
        }
    }

    for (const UACAbilitySet* Set : Definition.AbilitySets)
    {
        if (!IsValid(Set))
        {
            UE_LOG(LogACPlayerState, Error, TEXT("Null ability set: %s"), *GetNameSafe(&Definition));
            return false;
        }

        for (const FACAbilitySetEntry& Entry : Set->GrantedAbilities)
        {
            UClass* AbilityClass = Entry.Ability.Get();
            const FGameplayTag Tag = Entry.InputTag;

            // 에셋 전환 전에도 기존 달리기 기술은 서버에서 지급하지 않음
            if (IsValid(AbilityClass) && AbilityClass->IsChildOf(UACGA_Sprint::StaticClass()))
            {
                continue;
            }

            if (!IsValid(AbilityClass) || AbilityClass->HasAnyClassFlags(CLASS_Abstract) ||
                Entry.AbilityLevel < 1 || !Tag.IsValid() || Tag == InputRoot ||
                !Tag.MatchesTag(InputRoot) || Tag == ACGameplayTags::Input_Sprint ||
                Entry.Ability.GetDefaultObject()->GetInstancingPolicy() != EGameplayAbilityInstancingPolicy::InstancedPerActor)
            {
                UE_LOG(LogACPlayerState, Error, TEXT("Invalid entry: %s / %s / %s"), *GetNameSafe(Set), *GetNameSafe(AbilityClass), *Tag.ToString());
                return false;
            }

            if (UClass* const* Previous = UsedTags.Find(Tag))
            {
                UE_LOG(LogACPlayerState, Error, TEXT("Duplicate %s: %s / %s"), *Tag.ToString(), *GetNameSafe(*Previous), *GetNameSafe(AbilityClass));
                return false;
            }

            UsedTags.Add(Tag, AbilityClass);

            FGameplayAbilitySpec& Spec = OutSpecs.Emplace_GetRef(Entry.Ability, Entry.AbilityLevel);
            Spec.GetDynamicSpecSourceTags().AddTag(Tag);
        }
    }

    // 기본 이동만 사용하는 캐릭터도 기술 지급 없이 초기 능력치 적용
    return true;
}

// 서버 최초 초기화
bool AACPlayerState::InitializeCharacterData(UACCharacterDefinition* Definition)
{
    TRACE_CPUPROFILER_EVENT_SCOPE_STR("AC.GAS.InitializeCharacterData");

    if (!HasAuthority() || bInitializing || !IsValid(Definition) ||
        !BoundAvatar.IsValid() || BoundAvatar->GetPlayerState() != this ||
        ASC->GetAvatarActor() != BoundAvatar.Get())
    {
        return false;
    }

    if (AppliedDefinition)
    {
        if (AppliedDefinition != Definition)
        {
            UE_LOG(LogACPlayerState, Error, TEXT("Character already initialized: %s"), *GetNameSafe(AppliedDefinition.Get()));
            return false;
        }

        return true;
    }

    TGuardValue<bool> Guard(bInitializing, true);

    const FACCharacterStatRow* Stats = Definition->GetBaseStats();

    if (!Stats || !IsValidMaximum(Stats->MaxHealth) ||
        !IsValidMaximum(Stats->MaxResource) || !IsValidMaximum(Stats->MaxUltimateGauge))
    {
        UE_LOG(LogACPlayerState, Error, TEXT("Invalid base stats: %s"), *GetNameSafe(Definition));
        return false;
    }

    TArray<FGameplayAbilitySpec> PendingSpecs;

    if (!BuildStartupSpecs(*ASC, *Definition, PendingSpecs))
    {
        return false;
    }

    // 부여 실패 시 이번 호출에서 추가한 기술만 회수
    TArray<FGameplayAbilitySpecHandle> Granted;

    for (const FGameplayAbilitySpec& Spec : PendingSpecs)
    {
        const FGameplayAbilitySpecHandle Handle = ASC->GiveAbility(Spec);

        if (!Handle.IsValid())
        {
            UE_LOG(LogACPlayerState, Error, TEXT("GiveAbility failed: %s"), *GetNameSafe(Spec.Ability.Get()));

            for (const FGameplayAbilitySpecHandle& Added : Granted)
            {
                ASC->ClearAbility(Added);
            }

            return false;
        }

        Granted.Add(Handle);
    }

    // 현재 수치가 이전 최댓값에 잘리지 않도록 최대 수치부터 설정
    Attributes->SetMaxHealth(Stats->MaxHealth);
    Attributes->SetMaxResource(Stats->MaxResource);
    Attributes->SetMaxUltimateGauge(Stats->MaxUltimateGauge);

    Attributes->SetHealth(Stats->MaxHealth);
    Attributes->SetResource(Stats->MaxResource);
    Attributes->SetUltimateGauge(0.0f);

    AppliedDefinition = Definition;

    ForceNetUpdate();

    return true;
}
