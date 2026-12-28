#include "AbilitySystem/Attributes/ACAttributeSet.h"

#include "Net/UnrealNetwork.h"


// =========================================================
// Constructor
// =========================================================

UACAttributeSet::UACAttributeSet()
{
    // Health
    InitMaxHealth(100.0f);
    InitHealth(GetMaxHealth());

    // Resource
    InitMaxResource(100.0f);
    InitResource(GetMaxResource());

    // Ultimate Gauge
    InitMaxUltimateGauge(100.0f);
    InitUltimateGauge(0.0f);
}


// =========================================================
// Replication
// =========================================================

void UACAttributeSet::GetLifetimeReplicatedProps(
    TArray<FLifetimeProperty>& OutLifetimeProps
) const
{
    Super::GetLifetimeReplicatedProps(OutLifetimeProps);

    // Health
    DOREPLIFETIME_CONDITION_NOTIFY(
        UACAttributeSet,
        MaxHealth,
        COND_None,
        REPNOTIFY_Always
    );

    DOREPLIFETIME_CONDITION_NOTIFY(
        UACAttributeSet,
        Health,
        COND_None,
        REPNOTIFY_Always
    );

    // Resource
    DOREPLIFETIME_CONDITION_NOTIFY(
        UACAttributeSet,
        MaxResource,
        COND_OwnerOnly,
        REPNOTIFY_Always
    );

    DOREPLIFETIME_CONDITION_NOTIFY(
        UACAttributeSet,
        Resource,
        COND_OwnerOnly,
        REPNOTIFY_Always
    );

    // Ultimate Gauge
    DOREPLIFETIME_CONDITION_NOTIFY(
        UACAttributeSet,
        MaxUltimateGauge,
        COND_OwnerOnly,
        REPNOTIFY_Always
    );

    DOREPLIFETIME_CONDITION_NOTIFY(
        UACAttributeSet,
        UltimateGauge,
        COND_OwnerOnly,
        REPNOTIFY_Always
    );
}


// =========================================================
// Attribute Change
// =========================================================

void UACAttributeSet::PreAttributeChange(
    const FGameplayAttribute& Attribute,
    float& NewValue
)
{
    Super::PreAttributeChange(Attribute, NewValue);

    ClampAttribute(Attribute, NewValue);
}


void UACAttributeSet::PreAttributeBaseChange(
    const FGameplayAttribute& Attribute,
    float& NewValue
) const
{
    Super::PreAttributeBaseChange(Attribute, NewValue);

    ClampAttribute(Attribute, NewValue);
}


void UACAttributeSet::PostAttributeChange(
    const FGameplayAttribute& Attribute,
    float OldValue,
    float NewValue
)
{
    Super::PostAttributeChange(Attribute, OldValue, NewValue);

    // 최대 수치가 감소한 경우에만 보정
    if (NewValue >= OldValue)
    {
        return;
    }

    const UAbilitySystemComponent* ASC = GetOwningAbilitySystemComponent();

    // 서버에서만 현재 수치 보정
    if (!ASC || !ASC->IsOwnerActorAuthoritative())
    {
        return;
    }

    // Health
    if (Attribute == GetMaxHealthAttribute())
    {
        if (GetHealth() > NewValue)
        {
            SetHealth(NewValue);
        }
    }
    // Resource
    else if (Attribute == GetMaxResourceAttribute())
    {
        if (GetResource() > NewValue)
        {
            SetResource(NewValue);
        }
    }
    // Ultimate Gauge
    else if (Attribute == GetMaxUltimateGaugeAttribute())
    {
        if (GetUltimateGauge() > NewValue)
        {
            SetUltimateGauge(NewValue);
        }
    }
}


// =========================================================
// Health Replication
// =========================================================

void UACAttributeSet::OnRep_MaxHealth(
    const FGameplayAttributeData& OldValue
)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(
        UACAttributeSet,
        MaxHealth,
        OldValue
    );
}


void UACAttributeSet::OnRep_Health(
    const FGameplayAttributeData& OldValue
)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(
        UACAttributeSet,
        Health,
        OldValue
    );
}


// =========================================================
// Resource Replication
// =========================================================

void UACAttributeSet::OnRep_MaxResource(
    const FGameplayAttributeData& OldValue
)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(
        UACAttributeSet,
        MaxResource,
        OldValue
    );
}


void UACAttributeSet::OnRep_Resource(
    const FGameplayAttributeData& OldValue
)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(
        UACAttributeSet,
        Resource,
        OldValue
    );
}


// =========================================================
// Ultimate Gauge Replication
// =========================================================

void UACAttributeSet::OnRep_MaxUltimateGauge(
    const FGameplayAttributeData& OldValue
)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(
        UACAttributeSet,
        MaxUltimateGauge,
        OldValue
    );
}


void UACAttributeSet::OnRep_UltimateGauge(
    const FGameplayAttributeData& OldValue
)
{
    GAMEPLAYATTRIBUTE_REPNOTIFY(
        UACAttributeSet,
        UltimateGauge,
        OldValue
    );
}


// =========================================================
// Utility
// =========================================================

void UACAttributeSet::ClampAttribute(
    const FGameplayAttribute& Attribute,
    float& NewValue
) const
{
    // Max Attributes
    if (Attribute == GetMaxHealthAttribute() ||
        Attribute == GetMaxResourceAttribute() ||
        Attribute == GetMaxUltimateGaugeAttribute())
    {
        NewValue = FMath::Max(NewValue, 1.0f);
    }
    // Health
    else if (Attribute == GetHealthAttribute())
    {
        NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxHealth());
    }
    // Resource
    else if (Attribute == GetResourceAttribute())
    {
        NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxResource());
    }
    // Ultimate Gauge
    else if (Attribute == GetUltimateGaugeAttribute())
    {
        NewValue = FMath::Clamp(NewValue, 0.0f, GetMaxUltimateGauge());
    }
}