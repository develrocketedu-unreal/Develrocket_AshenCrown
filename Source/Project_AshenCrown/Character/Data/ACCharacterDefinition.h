#pragma once

#include "CoreMinimal.h"
#include "Engine/DataAsset.h"
#include "Engine/DataTable.h"
#include "Templates/SubclassOf.h"
#include "Character/Data/ACCharacterStatRow.h"
#include "AbilitySystem/Data/ACAbilitySet.h"
#include "ACCharacterDefinition.generated.h"


class USkeletalMesh;
class UAnimInstance;


UCLASS(BlueprintType)
class PROJECT_ASHENCROWN_API UACCharacterDefinition : public UPrimaryDataAsset
{
	GENERATED_BODY()

public:
	// =========================================================
	// Character Information
	// =========================================================

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Information")
	FText CharacterName;

	// 캐릭터별 UI에 표시할 자원 명칭
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Information")
	FText ResourceName;


	// 전력질주를 지원하지 않는 직업도 기본 달리기 속도 유지
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Movement")
	bool bCanSprint = true;


	// =========================================================
	// Character Appearance
	// =========================================================

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Appearance")
	TObjectPtr<USkeletalMesh> CharacterMesh = nullptr;

	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Appearance")
	TSubclassOf<UAnimInstance> AnimInstanceClass;


	// =========================================================
	// Character Stats
	// =========================================================

	// 캐릭터 기본 능력치가 정의된 데이터 테이블 행
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Stats", meta = (RowType = "/Script/Project_AshenCrown.ACCharacterStatRow"))
	FDataTableRowHandle BaseStats;

	/** 캐릭터 기본 능력치 조회 */
	const FACCharacterStatRow* GetBaseStats() const
	{
		if (!BaseStats.DataTable || BaseStats.RowName.IsNone())
		{
			return nullptr;
		}

		return BaseStats.GetRow<FACCharacterStatRow>(TEXT("UACCharacterDefinition::GetBaseStats"));
	}


	// =========================================================
	// Ability Sets
	// =========================================================

	// 공통 및 직업별 어빌리티 세트
	UPROPERTY(EditDefaultsOnly, BlueprintReadOnly, Category = "Character|Abilities")
	TArray<TObjectPtr<UACAbilitySet>> AbilitySets;
};
