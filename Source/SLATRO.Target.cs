using UnrealBuildTool;

public class SLATROTarget : TargetRules
{
    public SLATROTarget(TargetInfo target) : base(target)
    {
        Type = TargetType.Game;
        DefaultBuildSettings = BuildSettingsVersion.V8;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_9;
        ExtraModuleNames.Add("SLATRO");
    }
}
