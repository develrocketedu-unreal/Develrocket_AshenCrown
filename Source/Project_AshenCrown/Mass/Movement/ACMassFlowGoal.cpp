#include "ACMassFlowMovement.h"

#include "ACMassObserver.h"
#include "Components/CapsuleComponent.h"
#include "Components/StaticMeshComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/StaticMeshActor.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/PlayerController.h"
#include "Net/UnrealNetwork.h"
#include "TimerManager.h"

void AACMassFlowGoal::BeginPlay()
{
	Super::BeginPlay();
	// 두 실험 맵의 수평 바닥과 축 정렬 장벽. 장식과 유닛은 경로 장애물에서 제외
	const double Z = GetActorLocation().Z;
	for (TActorIterator<AStaticMeshActor> It(GetWorld()); It; ++It)
	{
		const UStaticMeshComponent* Mesh = It->GetStaticMeshComponent();
		if (!It->GetActorEnableCollision() || !Mesh || !Mesh->IsQueryCollisionEnabled() ||
			Mesh->GetCollisionResponseToChannel(ECC_Pawn) != ECR_Block) continue;
		const FBox Bounds = Mesh->Bounds.GetBox();
		const FBox2D Rect(FVector2D(Bounds.Min), FVector2D(Bounds.Max));
		if (FMath::Abs(Bounds.Max.Z - Z) < 1. && (!Ground.IsValid() || Rect.GetArea() > Floor.GetArea()))
		{
			Ground = *It;
			Floor = Rect;
		}
		else if (Bounds.Max.Z > Z + 1. && Bounds.Min.Z < Z + 192.) Walls.Add(Rect);
	}
	if (GetNetMode() != NM_Client && HasAuthority())
	{
		AttachObservers();
		GetWorldTimerManager().SetTimer(ObserverTimer, this, &AACMassFlowGoal::AttachObservers, .5f, true);
	}
}

void AACMassFlowGoal::AttachObservers()
{
	for (auto It = GetWorld()->GetPlayerControllerIterator(); It; ++It)
	{
		APlayerController* PC = It->Get();
		if (!IsValid(PC) || PC->FindComponentByClass<UACMassObserverComponent>()) continue;
		auto* Controls = NewObject<UACMassObserverComponent>(PC);
		Controls->RegisterComponent();
		PC->ClientSetHUD(AACMassObserverHUD::StaticClass());
	}
}

void AACMassFlowGoal::GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const
{
	Super::GetLifetimeReplicatedProps(OutLifetimeProps);
	DOREPLIFETIME(AACMassFlowGoal, Order);
	DOREPLIFETIME(AACMassFlowGoal, bGathered);
	DOREPLIFETIME(AACMassFlowGoal, Destination);
}

bool AACMassFlowGoal::TraceFloor(const FVector& Eye, const FVector& Direction, FVector& OutLocation) const
{
	if (!Ground.IsValid() || Eye.ContainsNaN() || Direction.ContainsNaN() || Direction.Z >= 0. ||
		Eye.Z <= GetActorLocation().Z || FVector::DistSquared(Eye, GetActorLocation()) > FMath::Square(150000.)) return false;

	// 먼저 맞은 정적 물체가 실제 바닥일 때만 허용. 벽 너머나 벽 윗면을 선택하지 않음
	FHitResult Hit;
	const FVector End = Eye + Direction.GetSafeNormal() * 200000.;
	if (!GetWorld()->LineTraceSingleByObjectType(Hit, Eye, End, FCollisionObjectQueryParams(ECC_WorldStatic)) ||
		Hit.GetActor() != Ground.Get() || Hit.ImpactNormal.Z < .99) return false;
	OutLocation = Hit.ImpactPoint;
	return true;
}

bool AACMassFlowGoal::IssueOrder(const FVector& Eye, const FVector& Direction)
{
	FVector Point;
	if (!HasAuthority() || bChasePlayers || !TraceFloor(Eye, Direction, Point)) return false;
	Destination = Point;
	bGathered = false;
	++Order;
	ForceNetUpdate();
	UE_LOG(LogTemp, Display, TEXT("MassOrder Accepted=%d Point=%s"), Order, *Destination.ToString());
	return true;
}

void AACMassFlowGoal::UpdateBody(const int32 Index, FMassEntityHandle Entity, const FVector& Feet, const float Radius)
{
	const float HalfHeight = FMath::Max(96.f, Radius);
	const FVector Center = Feet + FVector(0., 0., HalfHeight);
	if (Index == Bodies.Num())
	{
		auto* Body = NewObject<UCapsuleComponent>(this, NAME_None, RF_Transient);
		Body->SetMobility(EComponentMobility::Movable);
		Body->InitCapsuleSize(Radius, HalfHeight);
		Body->SetGenerateOverlapEvents(false);
		Body->SetCanEverAffectNavigation(false);
		Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
		Body->SetCollisionObjectType(ECC_Pawn);
		Body->SetCollisionResponseToAllChannels(ECR_Ignore);
		Body->SetCollisionResponseToChannel(ECC_Visibility, ECR_Block);
		Body->SetCollisionResponseToChannel(ECC_Pawn, ECR_Block);
		Body->CanCharacterStepUpOn = ECB_No;
		Body->SetWorldLocation(Center);
		Body->RegisterComponent();
		Bodies.Add(Body);
	}
	UCapsuleComponent* Body = Bodies[Index];
	if (Body->GetUnscaledCapsuleRadius() != Radius) Body->SetCapsuleSize(Radius, HalfHeight, false);
	if (!Body->IsQueryCollisionEnabled()) Body->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
	if (!Body->GetComponentLocation().Equals(Center, UE_SMALL_NUMBER))
		Body->SetWorldLocation(Center, false, nullptr, ETeleportType::TeleportPhysics);
	BodyEntities.FindOrAdd(Body) = Entity;
}

void AACMassFlowGoal::FinishBodies(int32 Count)
{
	const int32 Previous = BodyEntities.Num();
	for (int32 I = Count; I < Previous; ++I)
	{
		Bodies[I]->SetCollisionEnabled(ECollisionEnabled::NoCollision);
		BodyEntities.Remove(Bodies[I].Get());
	}
}

FMassEntityHandle AACMassFlowGoal::FindBody(const UPrimitiveComponent* Component) const
{
	return BodyEntities.FindRef(Component);
}

void AACMassFlowGoal::DrawCollisionRadii() const
{
	for (int32 I = 0; I < BodyEntities.Num(); ++I)
	{
		const UCapsuleComponent* Body = Bodies[I];
		const FVector Base = Body->GetComponentLocation() - FVector(0., 0., Body->GetScaledCapsuleHalfHeight() - 5.);
		DrawDebugCircle(GetWorld(), Base, Body->GetScaledCapsuleRadius(), 16, FColor(40, 246, 183),
			false, -1.f, 0, 0.f, FVector::ForwardVector, FVector::RightVector, false);
	}
}
