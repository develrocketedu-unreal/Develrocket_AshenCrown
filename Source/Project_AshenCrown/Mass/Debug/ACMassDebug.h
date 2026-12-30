#pragma once

#include "CoreMinimal.h"

#if !UE_BUILD_SHIPPING

#include "Engine/TimerHandle.h"

struct FACMassReplicatedAgent;
class UWorld;

DECLARE_LOG_CATEGORY_EXTERN(LogACMass, Log, All);

namespace AC::Mass::Debug
{
	/** 월드별로 실행할 단기 관찰 타이머와 최근 관찰 기록 */
	struct FWatch
	{
		FTimerHandle Timer;
		TArray<FString> Samples;
	};

	/** 게임 스레드에서 공유하는 추적 대상 NetworkID 조회, 0은 추적 해제 상태 */
	uint32 GetTraceID();

	/** 근접 목록 대조와 예고 수신 확인을 위한 선택 계측 상태 */
	bool IsAuditEnabled();

	/** 단일 프로세스 PIE에서 월드와 네트워크 역할을 구분하기 위한 로그 접두어 */
	FString WorldLabel(const UWorld* World);

	/** 필터를 통과한 복제 개체의 템플릿·좌표·전송 상태 기록, ClientIndex는 서버 연결 슬롯 */
	void LogAgent(const UWorld* World, const TCHAR* Event, const FACMassReplicatedAgent& Agent, int32 ClientIndex = INDEX_NONE);
}

#endif
