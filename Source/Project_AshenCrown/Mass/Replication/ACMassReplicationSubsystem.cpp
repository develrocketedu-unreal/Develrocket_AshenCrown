#include "ACMassReplicationSubsystem.h"

#include "ACMassClientBubble.h"
#include "MassReplicationSubsystem.h"
#include "Project_AshenCrown/Mass/Debug/ACMassDebug.h"

void UACMassReplicationSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Super::Initialize(Collection);

	// 엔진 서브시스템이 먼저 준비되어야 이 월드의 템플릿이 Bubble 클래스를 찾을 수 있다.
	if (UMassReplicationSubsystem* Replication = Collection.InitializeDependency<UMassReplicationSubsystem>())
	{
		Replication->RegisterBubbleInfoClass(AACMassClientBubbleInfo::StaticClass());
#if !UE_BUILD_SHIPPING
		UE_LOG(LogACMass, Verbose, TEXT("%s Event=Register Class=%s"),
			*AC::Mass::Debug::WorldLabel(GetWorld()), *AACMassClientBubbleInfo::StaticClass()->GetName());
#endif
	}
}
