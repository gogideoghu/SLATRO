using UnrealBuildTool;

public class SlatroReview : ModuleRules
{
    public SlatroReview(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PrivateDependencyModuleNames.AddRange(new[] {
            "Core", "CoreUObject", "Engine", "UnrealEd", "InputCore", "Slate", "SlateCore",
            "Json", "Projects", "WorkspaceMenuStructure", "MainFrame", "ImageCore"
        });
    }
}
