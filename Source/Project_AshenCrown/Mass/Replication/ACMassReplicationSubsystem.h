#pragma once

#include "Subsystems/WorldSubsystem.h"
#include "ACMassReplicationSubsystem.generated.h"

/** 월드마다 복제 목록(Bubble) 클래스를 등록한다. 템플릿 구성과 첫 접속보다 등록이 앞서야 한다. */
UCLASS()
class UACMassReplicationSubsystem : public UWorldSubsystem
{
	GENERATED_BODY()

public:
	virtual void Initialize(FSubsystemCollectionBase& Collection) override;
};
