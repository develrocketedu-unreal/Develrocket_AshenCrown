#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "ACMassInterpolation.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"
#include "ACMassReplicationSubsystem.generated.h"

/** 템플릿 구성과 첫 접속 전에 월드별 복제 목록(Bubble) 클래스를 등록하는 서브시스템 */
UCLASS()
class UACMassReplicationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;

	/** 위치 복제 수신 시 클라이언트 표시 목표 등록 또는 재진입 위치 초기화 */
	void ReceivePose(FMassEntityHandle Entity, FTransform& Transform, const FVector& Position, float Yaw, bool bReset);
	int32 GetBlendCount() const { return Blends.Num(); }

#if !UE_BUILD_SHIPPING
	virtual void Deinitialize() override;

	// PIE와 맵 전환 시 서로 다른 월드의 타이머와 기록 분리
	AC::Mass::Debug::FWatch DebugWatch;
#endif

private:
	friend class UACMassInterpolationProcessor;
	TMap<FMassEntityHandle, FACMassPoseBlend> Blends;
};
