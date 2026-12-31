#pragma once

#include "CoreMinimal.h"
#include "ACMassSeparationSolver.h"
#include "MassEntityQuery.h"
#include "MassEntityTraitBase.h"
#include "MassEntityTypes.h"
#include "MassProcessor.h"
#include "ACMassSeparationProcessor.generated.h"

class AACMassFlowGoal;

/** 서버와 원격 클라이언트에서 각자 표시 중인 위치에 충돌 캡슐을 붙이는 대상 */
USTRUCT()
struct FACMassCollisionTag : public FMassTag
{
	GENERATED_BODY()
};

USTRUCT()
struct PROJECT_ASHENCROWN_API FACMassSeparationFragment : public FMassFragment
{
	GENERATED_BODY()

	FVector2D MarchDelta = FVector2D::ZeroVector;
	int32 BodyIndex = INDEX_NONE;
	AC::Mass::Separation::FPassage Passage;
};

UCLASS(meta = (DisplayName = "AC Mass Player Chase and Separation"))
class PROJECT_ASHENCROWN_API UACMassSeparationTrait : public UMassEntityTraitBase
{
	GENERATED_BODY()
public:
	virtual void BuildTemplate(FMassEntityTemplateBuildContext& BuildContext, const UWorld& World) const override;
};

UCLASS()
class PROJECT_ASHENCROWN_API UACMassSeparationProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UACMassSeparationProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
	AC::Mass::Separation::FSolver Solver;
	AC::Mass::Separation::FGroundRoutes Routes;
	TWeakObjectPtr<AACMassFlowGoal> Goal;
	int32 CachedOrder = INDEX_NONE;
	int32 CachedCount = 0;
	double GatherTime = 0.;
	double CachedRadius = 0.;
};

UCLASS()
class UACMassCollisionProcessor : public UMassProcessor
{
	GENERATED_BODY()
public:
	UACMassCollisionProcessor();

protected:
	virtual void ConfigureQueries(const TSharedRef<FMassEntityManager>& EntityManager) override;
	virtual void Execute(FMassEntityManager& EntityManager, FMassExecutionContext& Context) override;

private:
	FMassEntityQuery EntityQuery;
	TWeakObjectPtr<AACMassFlowGoal> Goal;
};
