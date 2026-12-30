#pragma once

#include "CoreMinimal.h"
#include "Containers/Ticker.h"
#include "HAL/PlatformProcess.h"

class UACMassBakeSettings;

/** 작업 탭을 닫아도 모듈이 소유하는 별도 UE 명령릿 한 개의 실행 상태 */
class FACMassBakeRunner
{
public:
	~FACMassBakeRunner();
	void Start(UACMassBakeSettings& Settings, bool bCheck);
	void ShowResult() const;
	void ShowLog() const;

	bool IsRunning() const { return Process.IsValid(); }
	bool HasResult() const { return !ResultPackage.IsEmpty(); }
	bool HasLog() const { return !Directory.IsEmpty(); }
	const FText& GetStatus() const { return Status; }
	float GetProgress() const { return Progress; }

private:
	bool Poll(float DeltaTime);
	void ScanOutputs(const TArray<TSharedPtr<class FJsonValue>>& Assets);

	FProcHandle Process;
	FTSTicker::FDelegateHandle Ticker;
	FString Directory;
	FString ResultPackage;
	FText Status = FText::FromString(TEXT("입력 에셋을 저장한 뒤 검사를 실행하세요. 기존 에셋은 유지됩니다."));
	float Progress = 0.f;
};
