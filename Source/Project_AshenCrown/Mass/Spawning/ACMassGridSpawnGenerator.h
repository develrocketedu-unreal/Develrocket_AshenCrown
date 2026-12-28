#pragma once

#include "CoreMinimal.h"
#include "MassEntitySpawnDataGeneratorBase.h"
#include "ACMassGridSpawnGenerator.generated.h"

/** 스포너의 Yaw를 기준으로 수평 격자를 만든다. 모든 엔티티 타입이 하나의 격자를 이어 쓴다. */
UCLASS(meta = (DisplayName = "AC Mass Grid Spawn Generator"))
class PROJECT_ASHENCROWN_API UACMassGridSpawnGenerator : public UMassEntitySpawnDataGeneratorBase
{
	GENERATED_BODY()

public:
	/** 로컬 Y축 방향의 열 수. 한 줄이 차면 로컬 X축 방향으로 다음 행을 시작한다. */
	UPROPERTY(EditAnywhere, Category = "Grid", meta = (ClampMin = "1"))
	int32 Columns = 40;

	/** 인접한 피벗 간 거리(cm). 스포너의 스케일을 바꿔도 배치 간격은 유지된다. */
	UPROPERTY(EditAnywhere, Category = "Grid", meta = (ClampMin = "1.0", Units = "cm"))
	float Spacing = 150.f;

	/** 스포너에서 메시 피벗까지의 월드 Z 오프셋(cm). 중앙 피벗인 100cm 큐브에는 50cm를 사용한다. */
	UPROPERTY(EditAnywhere, Category = "Grid", meta = (Units = "cm"))
	float HeightOffset = 50.f;

	/** 켜면 격자 외곽을 기준으로 중앙을 맞춘다. 끄면 스포너의 XY 위치가 첫 슬롯이 된다. */
	UPROPERTY(EditAnywhere, Category = "Grid")
	bool bCentered = true;

	/** 결과가 비어 있어도 요청마다 완료 델리게이트를 한 번 호출한다. */
	virtual void Generate(UObject& QueryOwner, TConstArrayView<FMassSpawnedEntityType> EntityTypes,
		int32 Count, FFinishedGeneratingSpawnDataSignature& FinishedGeneratingSpawnPointsDelegate) const override;
};
