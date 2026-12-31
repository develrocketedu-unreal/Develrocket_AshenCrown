#pragma once

#include "CoreMinimal.h"
#include "Engine/TargetPoint.h"
#include "MassEntityQuery.h"
#include "MassEntityTraitBase.h"
#include "MassEntityTypes.h"
#include "MassProcessor.h"
#include "ACMassFlowMovement.generated.h"

class AACFlowField;
class UCapsuleComponent;

/** 대열 중심의 최종 목적지. 중앙 장애물 양옆의 경로는 각각 원본 ACFlowField가 계산 */
UCLASS()
class PROJECT_ASHENCROWN_API AACMassFlowGoal : public ATargetPoint
{
	GENERATED_BODY()

public:
	explicit AACMassFlowGoal(const FObjectInitializer& ObjectInitializer);
	virtual void BeginPlay() override;
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	/** 켜면 카메라 명령 대신 플레이어 캐릭터를 계속 추적 */
	UPROPERTY(EditInstanceOnly, Category = "AC|Formation")
	bool bChasePlayers = false;

	bool TraceFloor(const FVector& Eye, const FVector& Direction, FVector& OutLocation) const;
	bool IssueOrder(const FVector& Eye, const FVector& Direction);
	int32 GetOrder() const { return Order; }
	bool IsGathered() const { return bGathered; }
	void SetGathered(bool bValue)
	{
		if (bGathered == bValue) return;
		bGathered = bValue;
		ForceNetUpdate();
	}
	FVector GetDestination() const { return Order ? Destination : GetActorLocation(); }
	const TArray<FBox2D>& GetWalls() const { return Walls; }
	const FBox2D& GetFloor() const { return Floor; }

	// 질의용 캡슐은 엔티티당 하나씩 재사용. 생존 목록에서 빠진 캡슐은 즉시 비활성화
	void UpdateBody(int32 Index, FMassEntityHandle Entity, const FVector& Feet, float Radius);
	void FinishBodies(int32 Count);
	FMassEntityHandle FindBody(const UPrimitiveComponent* Component) const;
	int32 GetBodyCount() const { return BodyEntities.Num(); }
	void DrawCollisionRadii() const;

	UPROPERTY(EditInstanceOnly, Category = "AC|Formation")
	TObjectPtr<AActor> FormationOrigin;

	UPROPERTY(EditInstanceOnly, Category = "AC|Flow")
	TObjectPtr<AACFlowField> LeftField;

	UPROPERTY(EditInstanceOnly, Category = "AC|Flow")
	TObjectPtr<AACFlowField> RightField;

	UPROPERTY(EditInstanceOnly, Category = "AC|Flow")
	FIntPoint LeftEntryCell = FIntPoint(3, 0);

	UPROPERTY(EditInstanceOnly, Category = "AC|Flow")
	FIntPoint RightEntryCell = FIntPoint(2, 0);

	/** 필드 앞뒤에서 각 열이 갈라지거나 합쳐지는 거리 */
	UPROPERTY(EditInstanceOnly, Category = "AC|Formation", meta = (ClampMin = "100", Units = "cm"))
	float ApproachLength = 4100.f;

	/** 통로에서의 열 간격 비율. 출발지와 목적지에서는 원래 간격 유지 */
	UPROPERTY(EditInstanceOnly, Category = "AC|Formation", meta = (ClampMin = "0.1", ClampMax = "1"))
	float PassageSpacingScale = 0.88f;

private:
	void AttachObservers();
	FTimerHandle ObserverTimer;
	TWeakObjectPtr<AActor> Ground;
	TArray<FBox2D> Walls;
	FBox2D Floor = FBox2D(ForceInit);

	UPROPERTY(Replicated)
	int32 Order = 0;

	UPROPERTY(Replicated)
	bool bGathered = false;

	UPROPERTY(Replicated)
	FVector Destination = FVector::ZeroVector;

	UPROPERTY(Transient)
	TArray<TObjectPtr<UCapsuleComponent>> Bodies;
	TMap<const UPrimitiveComponent*, FMassEntityHandle> BodyEntities;
};

enum class EACMassFlowStage : uint8
{
	Pending,
	Moving,
	Arrived,
	Blocked
};

USTRUCT()
struct PROJECT_ASHENCROWN_API FACMassFlowMovementFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector2D Slot = FVector2D::ZeroVector;
	int32 Lane = INDEX_NONE;
	int32 Waypoint = 0;
	uint32 Generation = 0;
	EACMassFlowStage Stage = EACMassFlowStage::Pending;
};

/** 이 Trait을 추가한 설정만 서버의 행군에 참여 */
UCLASS(meta = (DisplayName = "AC Mass Flow Movement"))
class PROJECT_ASHENCROWN_API UACMassFlowMovementTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()

public:
	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};

/** 서버에서 이동과 회전만 갱신. 애니메이션·복제는 기존 후속 프로세서에서 처리 */
UCLASS()
class PROJECT_ASHENCROWN_API UACMassFlowMovementProcessor : public UMassProcessor
{
	GENERATED_BODY()

public:
	UACMassFlowMovementProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	bool PrepareRoutes(UWorld& World);
	int32 FindOrBuildLane(const UWorld& World, const FVector& Start);

	FMassEntityQuery EntityQuery;
	TWeakObjectPtr<AACMassFlowGoal> Goal;
	uint32 LeftRevision = 0;
	uint32 RightRevision = 0;
	uint32 Generation = 0;
	TArray<FVector2D> LeftRoute;
	TArray<FVector2D> RightRoute;
	TMap<int32, int32> ColumnToLane;
	TArray<TArray<FVector2D>> Lanes;
};
