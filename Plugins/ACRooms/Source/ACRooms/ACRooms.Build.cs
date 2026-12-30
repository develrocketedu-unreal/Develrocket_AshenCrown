using UnrealBuildTool;

public class ACRooms : ModuleRules
{
    public ACRooms(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[]
        {
            "Core", "CoreUObject", "Engine", "InputCore", "Slate", "SlateCore",
            "OnlineBase", "OnlineSubsystem", "OnlineSubsystemUtils", "SocketSubsystemEOS"
        });
    }
}
