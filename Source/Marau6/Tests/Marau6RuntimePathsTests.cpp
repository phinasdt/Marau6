#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "Marau6RuntimePaths.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FMarau6RuntimePathsTest,"Marau6.Persistence.RuntimePaths",EAutomationTestFlags::EditorContext|EAutomationTestFlags::EngineFilter)
bool FMarau6RuntimePathsTest::RunTest(const FString&)
{
    FMarau6RuntimePaths P;
    TestTrue(TEXT("Legacy configuration accepted"),FMarau6RuntimePaths::Resolve(TEXT(""),TEXT("E:/Game/"),TEXT("E:/Game/Saved/"),true,P));
    TestEqual(TEXT("Legacy config"),P.Config,TEXT("E:/Game/LocalSettings/server.json"));
    TestEqual(TEXT("Legacy journal"),P.Journal,TEXT("E:/Game/Saved/Persistence/current.json"));
    TestFalse(TEXT("Normal execution"),P.bIntegration);
    const FString Run=TEXT("a1234567-1234-1234-1234-123456789abc");
    const FString Args=TEXT("-Marau6RuntimeRoot=\"E:/Private Runtime\" -Marau6Integration -Marau6IntegrationRun=")+Run;
    TestTrue(TEXT("Packaged test configuration"),FMarau6RuntimePaths::Resolve(*Args,TEXT("E:/Package/"),TEXT("E:/Package/Saved/"),true,P));
    TestTrue(TEXT("Isolated API mode"),P.bIntegration);
    TestEqual(TEXT("External private config"),P.Config,TEXT("E:/Private Runtime/integration-server.json"));
    TestEqual(TEXT("Per-run durable journal"),P.Journal,TEXT("E:/Private Runtime/Persistence/")+Run+TEXT(".json"));
    TestFalse(TEXT("Shipping rejects test mode"),FMarau6RuntimePaths::Resolve(*Args,TEXT("E:/Package/"),TEXT("E:/Package/Saved/"),false,P));
    TestFalse(TEXT("Relative runtime root rejected"),FMarau6RuntimePaths::Resolve(TEXT("-Marau6RuntimeRoot=../Other"),TEXT("E:/Package/"),TEXT("E:/Package/Saved/"),true,P));
    TestFalse(TEXT("Missing run rejected"),FMarau6RuntimePaths::Resolve(TEXT("-Marau6Integration"),TEXT("E:/Package/"),TEXT("E:/Package/Saved/"),true,P));
    TestFalse(TEXT("Malformed run rejected"),FMarau6RuntimePaths::Resolve(TEXT("-Marau6Integration -Marau6IntegrationRun=invalid"),TEXT("E:/Package/"),TEXT("E:/Package/Saved/"),true,P));
    TestTrue(TEXT("Normal external runtime"),FMarau6RuntimePaths::Resolve(TEXT("-Marau6RuntimeRoot=E:/Private"),TEXT("E:/Package/"),TEXT("E:/Package/Saved/"),false,P));
    TestEqual(TEXT("Normal external journal"),P.Journal,TEXT("E:/Private/Persistence/current.json"));
    return true;
}
#endif
