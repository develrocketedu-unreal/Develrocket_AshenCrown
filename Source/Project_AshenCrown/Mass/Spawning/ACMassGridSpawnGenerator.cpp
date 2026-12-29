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
		// 빈 요청에서도 스포너가 다음 단계로 넘어가도록 완료 통지
		FinishedGeneratingSpawnPointsDelegate.ExecuteIfBound(Results);
		return;
	}

	// 일부 타입의 배분 수량이 0인 경우까지 고려해 실제 할당량으로 격자 크기 계산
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
	// 높이와 간격이 변하지 않도록 스포너 회전 중 Yaw만 수평 격자에 적용
	const FQuat Rotation = FRotator(0., Spawner->GetActorRotation().Yaw, 0.).Quaternion();
	const FVector RowStep = Rotation.GetForwardVector() * Step;
	const FVector ColumnStep = Rotation.GetRightVector() * Step;
	FVector Origin = Spawner->GetActorLocation() + FVector::UpVector * HeightOffset;
	if (bCentered)
	{
		// 마지막 행의 빈 슬롯까지 포함한 격자 외곽을 기준으로 원점 보정
		Origin -= (RowStep * (Rows - 1) + ColumnStep * (Width - 1)) * 0.5;
	}

#if !UE_BUILD_SHIPPING
	UE_LOG(LogACMass, Verbose, TEXT("%s Event=Grid Owner=%s Requested=%d Assigned=%d Groups=%d Columns=%d Rows=%d StepCm=%.1f Origin=(%s)"),
		*AC::Mass::Debug::WorldLabel(Spawner->GetWorld()), *Spawner->GetName(), Count, Total, Results.Num(),
		Width, Rows, Step, *Origin.ToString());
#endif

	// 서로 다른 타입이 같은 슬롯을 점유하지 않도록 전체 결과에서 슬롯 번호 공유
	int32 Slot = 0;
	for (FMassEntitySpawnDataGeneratorResult& Result : Results)
	{
		Result.SpawnDataProcessor = UMassSpawnLocationProcessor::StaticClass();
		FMassTransformsSpawnData& Data = Result.SpawnData.InitializeAs<FMassTransformsSpawnData>();
		// 타입별 생성 순서를 유지하기 위해 위치 프로세서의 무작위 재배치 비활성화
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
