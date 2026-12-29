#pragma once

#include "CoreMinimal.h"
#include "MassEntitySpawnDataGeneratorBase.h"
#include "ACMassGridSpawnGenerator.generated.h"

/** 여러 엔티티 타입을 스포너의 Yaw에 맞춘 수평 격자 하나에 배치하는 생성기 */
UCLASS(meta = (DisplayName = "AC Mass Grid Spawn Generator"))
class PROJECT_ASHENCROWN_API UACMassGridSpawnGenerator : public UMassEntitySpawnDataGeneratorBase
{
	GENERATED_BODY()

public:
	/** 로컬 Y축 방향의 열 수, 한 행을 채운 뒤 로컬 X축 방향으로 이동 */
	UPROPERTY(EditAnywhere, Category = "Grid", meta = (ClampMin = "1"))
	int32 Columns = 40;

	/** 스포너 스케일에 영향을 받지 않는 인접 피벗 간 거리(cm) */
	UPROPERTY(EditAnywhere, Category = "Grid", meta = (ClampMin = "1.0", Units = "cm"))
	float Spacing = 150.f;

	/** 스포너에서 메시 피벗까지의 월드 Z 오프셋(cm), 중앙 피벗 큐브의 접지에는 높이의 절반 사용 */
	UPROPERTY(EditAnywhere, Category = "Grid", meta = (Units = "cm"))
	float HeightOffset = 50.f;

	/** 활성화 시 격자 외곽의 중심을, 비활성화 시 첫 슬롯을 스포너의 XY 위치에 정렬 */
	UPROPERTY(EditAnywhere, Category = "Grid")
	bool bCentered = true;

	/** 결과가 비어 있어도 요청당 한 번만 완료 델리게이트 호출 */
	virtual void Generate(UObject& QueryOwner, TConstArrayView<FMassSpawnedEntityType> EntityTypes,
		int32 Count, FFinishedGeneratingSpawnDataSignature& FinishedGeneratingSpawnPointsDelegate) const override;
};
