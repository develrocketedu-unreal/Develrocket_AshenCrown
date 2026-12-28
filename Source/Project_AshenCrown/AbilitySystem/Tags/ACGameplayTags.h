#pragma once

#include "NativeGameplayTags.h"

namespace ACGameplayTags
{
	// =========================================================
	// Input Tags
	// =========================================================

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Primary);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Secondary);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Sprint);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Slide);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Ultimate);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Input_Skill);


	// =========================================================
	// State Tags
	// =========================================================

	// Combat
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Attacking);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Guarding);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Parrying);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Aiming);

	// Movement
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Sprinting);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Sliding);

	// Life
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Downed);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(State_Dead);


	// =========================================================
	// Data Tags
	// =========================================================

	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Damage);
	UE_DECLARE_GAMEPLAY_TAG_EXTERN(Data_Heal);
}