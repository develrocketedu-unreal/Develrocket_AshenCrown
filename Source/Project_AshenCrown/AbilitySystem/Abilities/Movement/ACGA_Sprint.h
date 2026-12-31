#pragma once

#include "CoreMinimal.h"
#include "AbilitySystem/Abilities/ACGameplayAbility.h"
#include "ACGA_Sprint.generated.h"


// 기존 GA_Sprint 블루프린트의 부모 참조 보존용. 신규 부여 및 실행 대상에서 제외
UCLASS(Abstract, HideDropdown)
class PROJECT_ASHENCROWN_API UACGA_Sprint : public UACGameplayAbility
{
    GENERATED_BODY()
};
