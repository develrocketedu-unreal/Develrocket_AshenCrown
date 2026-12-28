#pragma once

#include "CoreMinimal.h"
#include "AttributeSet.h"
#include "AbilitySystemComponent.h"
#include "ACAttributeSet.generated.h"

UCLASS()
class PROJECT_ASHENCROWN_API UACAttributeSet : public UAttributeSet
{
    GENERATED_BODY()

public:
    // =========================================================
    // Constructor
    // =========================================================

    UACAttributeSet();


    // =========================================================
    // Replication
    // =========================================================

    virtual void GetLifetimeReplicatedProps(
        TArray<FLifetimeProperty>& OutLifetimeProps
    ) const override;


    // =========================================================
    // Attribute Change
    // =========================================================

    virtual void PreAttributeChange(
        const FGameplayAttribute& Attribute,
        float& NewValue
    ) override;

    virtual void PreAttributeBaseChange(
        const FGameplayAttribute& Attribute,
        float& NewValue
    ) const override;

    virtual void PostAttributeChange(
        const FGameplayAttribute& Attribute,
        float OldValue,
        float NewValue
    ) override;


    // =========================================================
    // Health
    // =========================================================

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MaxHealth, Category = "Attributes|Health")
    FGameplayAttributeData MaxHealth;
    ATTRIBUTE_ACCESSORS_BASIC(UACAttributeSet, MaxHealth)

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Health, Category = "Attributes|Health")
    FGameplayAttributeData Health;
    ATTRIBUTE_ACCESSORS_BASIC(UACAttributeSet, Health)


    // =========================================================
    // Resource
    // =========================================================

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MaxResource, Category = "Attributes|Resource")
    FGameplayAttributeData MaxResource;
    ATTRIBUTE_ACCESSORS_BASIC(UACAttributeSet, MaxResource)

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_Resource, Category = "Attributes|Resource")
    FGameplayAttributeData Resource;
    ATTRIBUTE_ACCESSORS_BASIC(UACAttributeSet, Resource)


    // =========================================================
    // Ultimate Gauge
    // =========================================================

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_MaxUltimateGauge, Category = "Attributes|Ultimate")
    FGameplayAttributeData MaxUltimateGauge;
    ATTRIBUTE_ACCESSORS_BASIC(UACAttributeSet, MaxUltimateGauge)

    UPROPERTY(BlueprintReadOnly, ReplicatedUsing = OnRep_UltimateGauge, Category = "Attributes|Ultimate")
    FGameplayAttributeData UltimateGauge;
    ATTRIBUTE_ACCESSORS_BASIC(UACAttributeSet, UltimateGauge)


protected:
    // =========================================================
    // Health Replication
    // =========================================================

    UFUNCTION()
    void OnRep_MaxHealth(const FGameplayAttributeData& OldValue);

    UFUNCTION()
    void OnRep_Health(const FGameplayAttributeData& OldValue);


    // =========================================================
    // Resource Replication
    // =========================================================

    UFUNCTION()
    void OnRep_MaxResource(const FGameplayAttributeData& OldValue);

    UFUNCTION()
    void OnRep_Resource(const FGameplayAttributeData& OldValue);


    // =========================================================
    // Ultimate Gauge Replication
    // =========================================================

    UFUNCTION()
    void OnRep_MaxUltimateGauge(const FGameplayAttributeData& OldValue);

    UFUNCTION()
    void OnRep_UltimateGauge(const FGameplayAttributeData& OldValue);


private:
    // =========================================================
    // Utility
    // =========================================================

    void ClampAttribute(
        const FGameplayAttribute& Attribute,
        float& NewValue
    ) const;
};
