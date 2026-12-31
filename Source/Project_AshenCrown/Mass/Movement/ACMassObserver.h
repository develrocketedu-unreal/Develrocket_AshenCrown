#pragma once

#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/HUD.h"
#include "ACMassObserver.generated.h"

class AACMassFlowGoal;
class ACameraActor;

/** 플레이어 추적 시험 레벨에만 적용 */
UCLASS()
class PROJECT_ASHENCROWN_API AACMassChaseGameMode : public AGameModeBase
{
	GENERATED_BODY()
public:
	AACMassChaseGameMode();
	virtual void InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage) override;
};

/** 카메라 액터만 움직이고 빙의한 Pawn은 유지. 입력 매핑은 이 레벨에서만 사용 */
UCLASS()
class PROJECT_ASHENCROWN_API UACMassObserverComponent : public UActorComponent
{
	GENERATED_BODY()

public:
	UACMassObserverComponent();
	virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction) override;
	virtual void EndPlay(const EEndPlayReason::Type Reason) override;

	bool IsFreeView() const { return bFreeView; }
	bool IsAutoRunning() const { return bAutoRun; }
	bool IsOverlayVisible() const { return bOverlay; }
	bool ShowsCollision() const { return bCollision; }
	AACMassFlowGoal* GetGoal() const { return Goal.Get(); }
	ACameraActor* GetCamera() const { return Camera; }

private:
	UFUNCTION(Server, Reliable)
	void ServerOrder(FVector_NetQuantize10 Eye, FVector_NetQuantizeNormal Direction);

	void ResetView(APlayerController& PC);
	void DrivePlayer(APlayerController& PC, const FVector& Axis, double MouseX, double MouseY);
	TWeakObjectPtr<AACMassFlowGoal> Goal;
	UPROPERTY(Transient)
	TObjectPtr<ACameraActor> Camera;
	bool bFreeView = true;
	bool bAutoRun = true;
	bool bOverlay = true;
	bool bCollision = false;
	bool bInputSuppressed = false;
	int32 Course = 0;
	double LastOrder = -1.;
};

UCLASS()
class PROJECT_ASHENCROWN_API AACMassObserverHUD : public AHUD
{
	GENERATED_BODY()
public:
	virtual void DrawHUD() override;
};
