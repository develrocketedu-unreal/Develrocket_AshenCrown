#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

struct FACMassReplicatedAgent;
class UWorld;

DECLARE_LOG_CATEGORY_EXTERN(LogACMass, Log, All);

namespace AC::Mass::Debug
{
	/** 프로세스에서 추적하는 NetworkID. 0이면 꺼진다. 게임 스레드에서만 접근한다. */
	uint32 GetTraceID();

	/** 단일 프로세스 PIE에서도 서버와 원격 월드를 구별할 수 있게 한다. */
	FString WorldLabel(const UWorld* World);

	/** 호출자가 추적 대상을 고른 뒤에만 문자열을 만든다. ClientIndex는 서버의 연결 슬롯이다. */
	void LogAgent(const UWorld* World, const TCHAR* Event, const FACMassReplicatedAgent& Agent, int32 ClientIndex = INDEX_NONE);
}

#endif
