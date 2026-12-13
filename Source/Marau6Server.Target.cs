using UnrealBuildTool;

public class Marau6ServerTarget : TargetRules
{
    public Marau6ServerTarget(TargetInfo Target) : base(Target)
    {
        Type = TargetType.Server;
        DefaultBuildSettings = BuildSettingsVersion.V7;
        IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_8;
        ExtraModuleNames.Add("Marau6");
    }
}
