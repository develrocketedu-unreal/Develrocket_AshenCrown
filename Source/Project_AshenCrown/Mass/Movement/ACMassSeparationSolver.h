#pragma once

#include "CoreMinimal.h"

namespace AC::Mass::Separation
{
	inline constexpr double CommandClearance = 20.;

	struct FBody;
	struct FPassage
	{
		FVector2D Entry = FVector2D::ZeroVector;
		FVector2D Exit = FVector2D::ZeroVector;
	};

	/** 같은 목표로 향하는 모든 병사가 공유하는 평지의 직사각형 장애물 우회 경로 */
	class FGroundRoutes
	{
	public:
		void Build(const FBox2D& Floor, TConstArrayView<FBox2D> Obstacles, FVector2D Goal, double Radius);
		void Distribute(TArray<FBody>& Bodies) const;
		FVector2D Next(const FBody& Body) const;
		bool GuideArrival(TArrayView<FBody> Bodies, double Dt) const;
		FVector2D GetEnd() const { return Corners.IsEmpty() ? FVector2D::ZeroVector : Corners[0].Point; }
		FVector2D RestrictStep(const FVector2D& Start, const FVector2D& Step, double Radius) const;

	private:
		struct FCorner
		{
			FVector2D Point;
			double Cost = TNumericLimits<double>::Max();
			bool bSettled = false;
		};
		bool Clear(const FVector2D& Start, const FVector2D& End) const;
		FBox2D Bounds = FBox2D(ForceInit);
		TArray<FBox2D> Walls;
		TArray<FBox2D> Inflated;
		TArray<FCorner> Corners;
	};

	struct FBody
	{
		FVector2D Position;
		FVector2D Intent;
		double Radius;
		double Speed;
		FPassage Passage;
		FVector2D Step = FVector2D::ZeroVector;
		int32 Next = INDEX_NONE;
	};

	struct FPlayerDisc
	{
		FVector2D Center;
		FVector2D Velocity;
		double Radius;
	};

	/** 경로 선택과 분리하여 현재 프레임의 희망 이동량만 입력받는 원판 분리기 */
	struct FSolver
	{
		TArray<FBody> Bodies;
		TArray<FPlayerDisc> Players;
		void Advance(double DeltaSeconds, const FGroundRoutes* Routes, bool bMarch);

	private:
		struct FPair
		{
			int32 A;
			int32 B;
			FVector2D Normal;
			double Gap;
		};
		void GatherPairs(double CellSize, double Dt, double Margin);
		void Solve(double Dt, double Fraction, const FGroundRoutes* Routes, double Margin);
		TMap<FIntPoint, int32> Heads;
		TArray<FPair> Pairs;
	};
}
