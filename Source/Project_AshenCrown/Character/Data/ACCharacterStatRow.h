#pragma once

#include "CoreMinimal.h"
#include "Engine/DataTable.h"
#include "ACCharacterStatRow.generated.h"


// =========================================================
// Character Base Stats
// =========================================================

USTRUCT(BlueprintType)
struct PROJECT_ASHENCROWN_API FACCharacterStatRow : public FTableRowBase
{
	GENERATED_BODY()

	// =========================================================
	// Health
	// =========================================================

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats|Health", meta = (ClampMin = "1.0"))
	float MaxHealth = 100.0f;


	// =========================================================
	// Resource
	// =========================================================

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats|Resource", meta = (ClampMin = "1.0"))
	float MaxResource = 100.0f;


	// =========================================================
	// Ultimate Gauge
	// =========================================================

	UPROPERTY(EditAnywhere, BlueprintReadOnly, Category = "Stats|Ultimate", meta = (ClampMin = "1.0"))
	float MaxUltimateGauge = 100.0f;
};
