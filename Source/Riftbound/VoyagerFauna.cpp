#include "VoyagerFauna.h"
#include <type_traits>
#include "VoyagerData.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "Serialization/JsonSerializer.h"

namespace VoyagerFauna
{
    const FSpecies& Species(int32 Id)
    {
        static const TArray<FSpecies> All = []
        {
            TArray<FSpecies> SpeciesList;
            SpeciesList.SetNum(SpeciesCount);
            FString Text;
            TSharedPtr<FJsonObject> Document;
            const TArray<TSharedPtr<FJsonValue>>* Rows = nullptr;
            if(!FFileHelper::LoadFileToString(Text, *(FPaths::ProjectContentDir()/TEXT("CityData/wildlife.json"))) ||
               !FJsonSerializer::Deserialize(TJsonReaderFactory<>::Create(Text),Document) || !Document ||
               !Document->TryGetArrayField(TEXT("species"),Rows) || Rows->Num()!=SpeciesCount)
            {
                UE_LOG(LogTemp,Error,TEXT("VOYAGER invalid wildlife catalog, using default grazers"));
                return SpeciesList;
            }
            for(int32 I=0; I<Rows->Num(); ++I)
            {
                const TSharedPtr<FJsonObject>* Row = nullptr;
                FSpecies S;
                int32 Key = INDEX_NONE;
                auto Read = [&Row](const TCHAR* Field, auto& Value, double Min, double Max)
                {
                    double N;
                    if(!(*Row)->TryGetNumberField(Field,N)||!FMath::IsFinite(N)||N<Min||N>Max)return false;
                    Value = static_cast<std::remove_reference_t<decltype(Value)>>(N);
                    return true;
                };
                if(!(*Rows)[I]->TryGetObject(Row) || !(*Row)->TryGetNumberField(TEXT("id"),Key) || Key!=I ||
                   !(*Row)->TryGetStringField(TEXT("name"),S.Name) || S.Name.IsEmpty() ||
                   !Read(TEXT("alert_cm"),S.Alert,100,4000) || !Read(TEXT("walk_cm_s"),S.Walk,20,350) ||
                   !Read(TEXT("run_cm_s"),S.Run,S.Walk,1500) || !Read(TEXT("graze"),S.Graze,0,1) ||
                   !Read(TEXT("health"),S.Health,1,500) || !Read(TEXT("meat"),S.Meat,1,10) ||
                   !Read(TEXT("hide"),S.Hide,1,10) || !Read(TEXT("bone"),S.Bone,1,10))
                {
                    UE_LOG(LogTemp,Error,TEXT("VOYAGER invalid wildlife catalog entry %d"),I);
                    continue;
                }
                SpeciesList[I] = MoveTemp(S);
            }
            return SpeciesList;
        }();
        return All[FMath::Clamp(Id,0,SpeciesCount-1)];
    }

    int32 NativeSpecies(int32 System,int32 Planet,const FVector& Direction,uint32 Seed)
    {
        const int32 Family = Voyager::Biome(System,Planet);
        const double Elevation = Voyager::TerrainHeight(System,Planet,Direction);
        // Lynxes follow the reed beds. Rams and shieldbacks favor high
        // outcrops. Snowveil herds and orchid stilts prefer valleys.
        const double Favor[] = {
            1.-FMath::SmoothStep(-29000.,18000.,Elevation),
            FMath::SmoothStep(5000.,54000.,Elevation),
            1.-FMath::SmoothStep(6000.,57000.,Elevation),
            FMath::SmoothStep(10000.,62000.,Elevation),
            1.-FMath::SmoothStep(-27000.,30000.,Elevation)
        };
        const uint32 Lineage = Voyager::Hash(uint32(Voyager::PlanetSeed(System,Planet))^0x818ab217u);
        const double Chance = .28 + .28*Favor[Family] + double(Lineage%11)*.01;
        return Family + (Voyager::Hash(Seed^Lineage)%10000 < 10000.*Chance ? 5 : 0);
    }

    const FAnatomy& Anatomy(int32 Id)
    {
        static constexpr FAnatomy Forms[] = {
            // hip, half length, half width, rib depth, rise, reach, head, tail, pairs, fall, sRGB coat
            {123,110,42,54,70,48,67, 74,2,1.23f,0x955336,0xe8cb96,0x422c21},
            {134, 99,37,45,73,74,62,147,1,1.07f,0xc58749,0xf6d49b,0x703225},
            {100,138,74,80, 6,42,90, 60,2,1.48f,0x888481,0xe5d8c2,0x47434a},
            {129, 94,40,46,60,56,67,117,1,1.12f,0x3e4147,0x948273,0xc86029},
            {102,126,57,60,46,38,61, 93,3,1.39f,0x565074,0xbe95ac,0x82c6a9},
            { 83, 94,33,39,20,34,55,132,2,1.04f,0x916640,0xe3c394,0x33281e},
            { 94, 96,46,53,33,32,64, 45,2,1.21f,0xbca277,0xede0c2,0x594330},
            {134,101,43,51,73,47,63, 39,2,1.29f,0xb4bab7,0xfaf1dd,0x515861},
            { 73,123,70,63, 2,43,65,108,3,1.43f,0x524841,0xaa8566,0xb6592b},
            {141, 85,33,38,76,58,70,101,1,1.10f,0x745272,0xe8ada5,0x49a49f}
        };
        static_assert(UE_ARRAY_COUNT(Forms)==SpeciesCount);
        return Forms[FMath::Clamp(Id,0,SpeciesCount-1)];
    }
}
