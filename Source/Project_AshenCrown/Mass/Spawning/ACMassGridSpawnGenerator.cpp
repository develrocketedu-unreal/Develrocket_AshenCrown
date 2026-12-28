#include "ACMassGridSpawnGenerator.h"

#include "GameFramework/Actor.h"
#include "MassSpawnLocationProcessor.h"
#include "ProfilingDebugging/CpuProfilerTrace.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

void UACMassGridSpawnGenerator::Generate(UObject& QueryOwner,
	TConstArrayView<FMassSpawnedEntityType> EntityTypes, int32 Count,
	FFinishedGeneratingSpawnDataSignature& FinishedGeneratingSpawnPointsDelegate) const
{
	TRACE_CPUPROFILER_EVENT_SCOPE(ACMass_GenerateGrid);
	TArray<FMassEntitySpawnDataGeneratorResult> Results;
	const AActor* Spawner = Cast<AActor>(&QueryOwner);
	if (!Spawner || Count <= 0 || EntityTypes.IsEmpty())
	{
#if !UE_BUILD_SHIPPING
		UE_LOG(LogACMass, Verbose, TEXT("Event=GridSkipped Owner=%s Actor=%d Requested=%d Types=%d"),
			*QueryOwner.GetName(), int32(Spawner != nullptr), Count, EntityTypes.Num());
#endif
		// 0개 요청도 정상 종료로 알려야 스포너가 다음 생성 단계를 진행할 수 있다.
		FinishedGeneratingSpawnPointsDelegate.ExecuteIfBound(Results);
		return;
	}

	// 엔진이 비율별로 배분한 실제 합계로 폭과 행 수를 구해야 일부 타입이 빠져도 위치가 맞는다.
	BuildResultsFromEntityTypes(Count, EntityTypes, Results);
	int32 Total = 0;
	for (const FMassEntitySpawnDataGeneratorResult& Result : Results)
	{
		Total += Result.NumEntities;
	}
	if (Total == 0)
	{
#if !UE_BUILD_SHIPPING
		UE_LOG(LogACMass, Verbose, TEXT("Event=GridEmpty Owner=%s Requested=%d Types=%d 할당된 개체가 없어 Config와 Proportion을 확인하세요."),
			*Spawner->GetName(), Count, EntityTypes.Num());
#endif
		FinishedGeneratingSpawnPointsDelegate.ExecuteIfBound(Results);
		return;
	}

	const int32 Width = FMath::Clamp(Columns, 1, Total);
	const int32 Rows = 1 + (Total - 1) / Width;
	const double Step = FMath::Max(1.f, Spacing);
	// 지면과 평행한 격자를 유지한다. 스포너의 Pitch·Roll·스케일은 간격과 높이에 반영하지 않는다.
	const FQuat Rotation = FRotator(0., Spawner->GetActorRotation().Yaw, 0.).Quaternion();
	const FVector RowStep = Rotation.GetForwardVector() * Step;
	const FVector ColumnStep = Rotation.GetRightVector() * Step;
	FVector Origin = Spawner->GetActorLocation() + FVector::UpVector * HeightOffset;
	if (bCentered)
	{
		Origin -= (RowStep * (Rows - 1) + ColumnStep * (Width - 1)) * 0.5;
	}

#if !UE_BUILD_SHIPPING
	UE_LOG(LogACMass, Verbose, TEXT("%s Event=Grid Owner=%s Requested=%d Assigned=%d Groups=%d Columns=%d Rows=%d StepCm=%.1f Origin=(%s)"),
		*AC::Mass::Debug::WorldLabel(Spawner->GetWorld()), *Spawner->GetName(), Count, Total, Results.Num(),
		Width, Rows, Step, *Origin.ToString());
#endif

	// 타입마다 슬롯을 0으로 되돌리면 서로 다른 타입이 같은 첫 행을 점유한다.
	int32 Slot = 0;
	for (FMassEntitySpawnDataGeneratorResult& Result : Results)
	{
		Result.SpawnDataProcessor = UMassSpawnLocationProcessor::StaticClass();
		FMassTransformsSpawnData& Data = Result.SpawnData.InitializeAs<FMassTransformsSpawnData>();
		// 위치 프로세서가 타입별로 슬롯 순서를 다시 섞지 않게 한다.
		Data.bRandomize = false;
		Data.Transforms.Reserve(Result.NumEntities);
		for (int32 Index = 0; Index < Result.NumEntities; ++Index, ++Slot)
		{
			const FVector Location = Origin + RowStep * (Slot / Width) + ColumnStep * (Slot % Width);
			Data.Transforms.Emplace(Rotation, Location);
		}
	}

	FinishedGeneratingSpawnPointsDelegate.ExecuteIfBound(Results);
}
