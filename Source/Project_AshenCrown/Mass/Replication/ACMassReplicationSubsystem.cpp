#include "ACMassReplicationSubsystem.h"

#include "ACMassClientBubble.h"
#include "MassReplicationSubsystem.h"
#if !UE_BUILD_SHIPPING
#include "Engine/World.h"
#include "TimerManager.h"
#endif

void UACMassReplicationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 월드의 템플릿이 복제 목록 클래스를 찾을 수 있도록 엔진 복제 서브시스템부터 초기화
	if (UMassReplicationSubsystem* Replication = Collection.InitializeDependency<UMassReplicationSubsystem>())
	{
		Replication->RegisterBubbleInfoClass(AACMassClientBubbleInfo::StaticClass());
#if !UE_BUILD_SHIPPING
		UE_LOG(LogACMass, Verbose, TEXT("%s Event=Register Class=%s"),
			*AC::Mass::Debug::WorldLabel(GetWorld()), *AACMassClientBubbleInfo::StaticClass()->GetName());
#endif
	}
}

#if !UE_BUILD_SHIPPING
void UACMassReplicationSubsystem::Deinitialize()
{
	// 맵 전환 후에도 같은 GameInstance의 타이머가 실행되지 않도록 월드 종료 전에 해제
	GetWorld()->GetTimerManager().ClearTimer(DebugWatch.Timer);
	DebugWatch.Samples.Reset();
	Super::Deinitialize();
}
#endif
