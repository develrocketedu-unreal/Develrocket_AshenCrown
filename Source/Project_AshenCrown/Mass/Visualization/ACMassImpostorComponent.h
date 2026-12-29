#pragma once

#include "CoreMinimal.h"
#include "Components/InstancedStaticMeshComponent.h"
#include "ACMassImpostorComponent.generated.h"

/** Mass가 위치와 LOD를 갱신하는 원거리 임포스터 전용 ISM 컴포넌트 */
UCLASS(meta = (DisplayName = "AC Mass Impostor ISM"))
class PROJECT_ASHENCROWN_API UACMassImpostorComponent final : public UInstancedStaticMeshComponent
{
	GENERATED_BODY()

public:
	UACMassImpostorComponent();
};
