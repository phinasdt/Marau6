#pragma once
#include "CoreMinimal.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"

/** Server-operator paths only. Clients never read this configuration. */
struct FMarau6RuntimePaths
{
    FString Config,Journal,Error;
    bool bIntegration=false;
    static bool Resolve(const TCHAR* Args,const FString& Project,const FString& Saved,bool bAllowIntegration,FMarau6RuntimePaths& Out)
    {
        Out=FMarau6RuntimePaths();
        FString Root;
        const bool bHasRoot=FParse::Value(Args,TEXT("Marau6RuntimeRoot="),Root);
        if(bHasRoot && (Root.IsEmpty() || FPaths::IsRelative(Root)))
        {Out.Error=TEXT("Marau6RuntimeRoot deve ser um caminho absoluto");return false;}
        if(bHasRoot){Root=FPaths::ConvertRelativePathToFull(Root);FPaths::NormalizeDirectoryName(Root);}
        Out.bIntegration=FParse::Param(Args,TEXT("Marau6Integration"));
        FString Run;
        if(Out.bIntegration)
        {
            FGuid Id;
            if(!bAllowIntegration || !FParse::Value(Args,TEXT("Marau6IntegrationRun="),Run) || !FGuid::Parse(Run,Id) || !Id.IsValid())
            {Out.Error=TEXT("Modo de teste indisponivel ou identificador de execucao invalido");return false;}
            Run=Id.ToString(EGuidFormats::DigitsWithHyphensLower);
        }
        Out.Config=FPaths::Combine(bHasRoot?Root:FPaths::Combine(Project,TEXT("LocalSettings")),Out.bIntegration?TEXT("integration-server.json"):TEXT("server.json"));
        Out.Journal=bHasRoot?FPaths::Combine(Root,TEXT("Persistence"),Out.bIntegration?Run+TEXT(".json"):TEXT("current.json")):
            Out.bIntegration?FPaths::Combine(Saved,TEXT("Automation/Persistence"),Run+TEXT(".json")):FPaths::Combine(Saved,TEXT("Persistence/current.json"));
        return true;
    }
};
