#include "ACMassObserver.h"

#include "ACMassFlowMovement.h"
#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Engine/Canvas.h"
#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/Pawn.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"
#include "Player/ACPlayerState.h"

AACMassChaseGameMode::AACMassChaseGameMode()
{
	PlayerStateClass = AACPlayerState::StaticClass();
}

void AACMassChaseGameMode::InitGame(const FString& MapName, const FString& Options, FString& ErrorMessage)
{
	Super::InitGame(MapName, Options, ErrorMessage);
	DefaultPawnClass = LoadClass<APawn>(nullptr, TEXT("/Game/_Game/Blueprints/Characters/Player/BP_Warrior.BP_Warrior_C"));
	if (!DefaultPawnClass) ErrorMessage = TEXT("MassEffect_Separation requires BP_Warrior");
}

UACMassObserverComponent::UACMassObserverComponent()
{
	SetIsReplicatedByDefault(true);
	PrimaryComponentTick.bCanEverTick = true;
	PrimaryComponentTick.TickGroup = TG_PostPhysics;
}

void UACMassObserverComponent::ResetView(APlayerController& PC)
{
	const bool bChase = Goal->bChasePlayers;
	const FVector Focus = bChase && PC.GetPawn() ? PC.GetPawn()->GetActorLocation() : FVector(0., 1050., 0.);
	const FVector Offset = bChase ? FVector(-4200., 0., 9900.) : FVector(-4900., 0., 12000.);
	Camera->SetActorLocationAndRotation(Focus + Offset, (-Offset).Rotation());
}

void UACMassObserverComponent::DrivePlayer(APlayerController& PC, const FVector& Axis, double MouseX, double MouseY)
{
	APawn* Pawn = PC.GetPawn();
	if (!Pawn) return;
	if (!bFreeView)
	{
		const FRotator Look = PC.GetControlRotation();
		const FRotator Facing(FMath::Clamp(FRotator::NormalizeAxis(Look.Pitch) + MouseY, -85., 80.), Look.Yaw + MouseX, 0.);
		PC.SetControlRotation(Facing);
		Pawn->AddMovementInput(FRotator(0., Facing.Yaw, 0.).RotateVector(Axis.GetClampedToMaxSize(1.)));
		return;
	}
	if (!bAutoRun) return;
	// 실제 PlayerController가 빙의한 플레이어를 이동 입력으로 안내. 군중은 이 경로를 알지 못함
	static const FVector2D Points[] = { {1850., 500.}, {300., 1820.}, {-1950., 250.}, {0., -1750.} };
	const FVector2D Delta = Points[Course] - FVector2D(Pawn->GetActorLocation());
	if (Delta.Size() < 75.) Course = (Course + 1) % UE_ARRAY_COUNT(Points);
	Pawn->AddMovementInput(FVector(Delta.GetSafeNormal(), 0.));
}

void UACMassObserverComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* TickFunction)
{
	Super::TickComponent(Dt, TickType, TickFunction);
	APlayerController* PC = Cast<APlayerController>(GetOwner());
	if (!PC || !PC->IsLocalController() || !PC->PlayerInput) return;
	if (!Goal.IsValid())
	{
		for (TActorIterator<AACMassFlowGoal> It(GetWorld()); It; ++It) { Goal = *It; break; }
		if (!Goal.IsValid()) return;
	}
	if (!IsValid(Camera))
	{
		Camera = GetWorld()->SpawnActor<ACameraActor>();
		if (!Camera) return;
		Camera->GetCameraComponent()->bConstrainAspectRatio = false;
		Camera->GetCameraComponent()->SetFieldOfView(78.f);
		ResetView(*PC);
		AddTickPrerequisiteActor(PC);
		if (!Goal->bChasePlayers)
		{
			PC->SetIgnoreMoveInput(true);
			PC->SetIgnoreLookInput(true);
			bInputSuppressed = true;
		}
	}
	const auto Press = [PC](const FKey& Key) { return PC->WasInputKeyJustPressed(Key); };
	const auto Down = [PC](const FKey& Key) { return PC->IsInputKeyDown(Key) ? 1. : 0.; };
	if (Press(EKeys::H)) bOverlay = !bOverlay;
	if (Press(EKeys::C)) bCollision = !bCollision;
	if (bCollision) Goal->DrawCollisionRadii();
	if (Goal->bChasePlayers && Press(EKeys::F))
	{
		bFreeView = !bFreeView;
		if (!bFreeView) PC->SetControlRotation(FRotator(-22., Camera->GetActorRotation().Yaw, 0.));
	}
	if (bFreeView && Press(EKeys::R)) ResetView(*PC);
	const FVector Axis(Down(EKeys::W) - Down(EKeys::S), Down(EKeys::D) - Down(EKeys::A), 0.);
	double MX, MY;
	PC->GetInputMouseDelta(MX, MY);
	MX *= 2.;
	MY *= 2.;
	if (Goal->bChasePlayers)
	{
		if (Press(EKeys::T)) bAutoRun = !bAutoRun;
		DrivePlayer(*PC, Axis, MX, MY);
	}
	AActor* View = bFreeView ? static_cast<AActor*>(Camera.Get()) : PC->GetPawn();
	if (View && PC->GetViewTarget() != View) PC->SetViewTarget(View);
	if (!bFreeView) return;

	FRotator Look = Camera->GetActorRotation();
	Look.Yaw += MX;
	Look.Pitch = FMath::Clamp(Look.Pitch + MY, -89.9, 89.9);
	const FVector Input = Look.RotateVector(Axis) + FVector::UpVector * (Down(EKeys::SpaceBar) - Down(EKeys::LeftControl));
	const double Speed = Down(EKeys::LeftShift) ? 6800. : 1750.;
	FVector Eye = Camera->GetActorLocation() + Input.GetClampedToMaxSize(1.) * Dt * Speed;
	Eye.Z = FMath::Clamp(Eye.Z, Goal->GetActorLocation().Z + 24., Goal->GetActorLocation().Z + 60000.);
	Camera->SetActorLocationAndRotation(Eye, Look);
	if (!Goal->bChasePlayers && Press(EKeys::E))
	{
		ServerOrder(Eye, Look.Vector());
	}
}

void UACMassObserverComponent::ServerOrder_Implementation(FVector_NetQuantize10 Eye, FVector_NetQuantizeNormal Direction)
{
	const double Now = GetWorld()->GetTimeSeconds();
	if (Now - LastOrder < .08) return;
	LastOrder = Now;
	for (TActorIterator<AACMassFlowGoal> It(GetWorld()); It; ++It)
	{
		// 서버에서 동일한 첫 충돌을 다시 확인. 클라이언트가 월드 좌표를 바로 지정하지 않음
		if (!It->IssueOrder(Eye, Direction)) UE_LOG(LogTemp, Display, TEXT("MassOrder Rejected Previous=%d"), It->GetOrder());
		break;
	}
}

void UACMassObserverComponent::EndPlay(const EEndPlayReason::Type Reason)
{
	if (auto* PC = Cast<APlayerController>(GetOwner()); PC && bInputSuppressed)
	{
		PC->SetIgnoreMoveInput(false);
		PC->SetIgnoreLookInput(false);
	}
	if (IsValid(Camera)) Camera->Destroy();
	Super::EndPlay(Reason);
}

void AACMassObserverHUD::DrawHUD()
{
	Super::DrawHUD();
	APlayerController* PC = GetOwningPlayerController();
	auto* Observer = PC ? PC->FindComponentByClass<UACMassObserverComponent>() : nullptr;
	const AACMassFlowGoal* Goal = Observer ? Observer->GetGoal() : nullptr;
	if (!Goal || !Canvas || !Observer->IsOverlayVisible() || !Observer->GetCamera()) return;
	const bool bChase = Goal->bChasePlayers;
	const bool bFree = Observer->IsFreeView();
	const FLinearColor Mint(.10f, 1.f, .70f);
	const FLinearColor Gold(1.f, .67f, .18f);
	const FLinearColor White(.92f, .96f, 1.f);
	const float W = Canvas->SizeX, H = Canvas->SizeY;
	const float Scale = FMath::Clamp(W / 1200.f, .85f, 1.45f);
	FVector Point;
	const auto* Camera = Observer->GetCamera();
	const bool bValid = !bChase && Goal->TraceFloor(Camera->GetActorLocation(), Camera->GetActorForwardVector(), Point);
	if (!bChase)
	{
		const FLinearColor Tint = bValid ? Mint : Gold;
		for (const float S : {-1.f, 1.f})
		{
			DrawLine(W / 2 + 4 * S, H / 2, W / 2 + 12 * S, H / 2, Tint, 2.f);
			DrawLine(W / 2, H / 2 + 4 * S, W / 2, H / 2 + 12 * S, Tint, 2.f);
		}
	}
	if (bFree && (!bChase || PC->GetPawn()))
	{
		const FVector Target = bChase ? PC->GetPawn()->GetActorLocation() + FVector(0.,0.,155.) : Goal->GetDestination();
		FVector2D Screen;
		if (PC->ProjectWorldLocationToScreen(Target, Screen, true))
		{
			const FLinearColor Tint = bChase ? Gold : Mint;
			DrawLine(Screen.X - 8, Screen.Y - 16, Screen.X, Screen.Y - 6, Tint, 3.f);
			DrawLine(Screen.X + 8, Screen.Y - 16, Screen.X, Screen.Y - 6, Tint, 3.f);
			DrawText(bChase ? TEXT("PLAYER") : TEXT("GOAL"), Tint, Screen.X - 20 * Scale, Screen.Y - 36 * Scale, GEngine->GetMediumFont(), Scale);
		}
	}
	const FString Status = bChase ? (!bFree ? TEXT("PLAYER") : Observer->IsAutoRunning() ? TEXT("FREE CAM   /   CHASE") : TEXT("FREE CAM   /   HOLD"))
		: FString::Printf(TEXT("FREE CAM   /   ORDER %02d   /   %s%s"), Goal->GetOrder(), bValid ? TEXT("FLOOR") : TEXT("BLOCKED"), Goal->IsGathered() ? TEXT("   /   ARRIVED") : TEXT(""));
	const FString Keys = bChase ? (bFree ? TEXT("F  Camera / Player     T  Auto     R  Overview") : TEXT("F  Free camera")) : TEXT("E  Set destination     R  Overview");
	const FString Details = FString::Printf(TEXT("C  Collision %s     H  HUD     %d bodies"), Observer->ShowsCollision() ? TEXT("ON") : TEXT("OFF"), Goal->GetBodyCount());
	const FString Fly = bFree ? TEXT("WASD  Fly     Space / Ctrl  Up / Down     Shift  Fast") : TEXT("WASD  Move     Mouse  Look");
	DrawRect(FLinearColor(.012f,.021f,.038f,.86f), 14, 14, FMath::Min(W - 28.f, 384 * Scale), 98 * Scale);
	DrawRect(bChase ? Gold : Mint, 14, 14, 3, 98 * Scale);
	DrawText(Status, bChase ? Gold : Mint, 28, 14 + 7 * Scale, GEngine->GetMediumFont(), Scale);
	DrawText(Keys, White, 28, 14 + 31 * Scale, GEngine->GetMediumFont(), Scale);
	DrawText(Fly, White, 28, 14 + 51 * Scale, GEngine->GetMediumFont(), Scale);
	DrawText(Details, Observer->ShowsCollision() ? Mint : White, 28, 14 + 71 * Scale, GEngine->GetMediumFont(), Scale);
}
