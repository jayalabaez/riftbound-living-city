#pragma once
#include "CoreMinimal.h"

class UMaterialInstanceDynamic;
class UTextRenderComponent;
class UProceduralMeshComponent;
class UStaticMeshComponent;
class AVoyagerShip;

// Centimetres in the moving ship's frame. +X is the nose.
namespace VoyagerDeck
{
    constexpr double Length=1680., Width=1560., Floor=-70.;
    constexpr double BoardRange=1190.;
    inline FVector Eye(){return {355,0,60};}
    inline FVector KeyCentre(int32 I){return {451.,(I-1)*33.,20.};}
    enum class EMode:uint8 { Chase, Cockpit, Walk };

    struct FDeck
    {
        EMode Mode=EMode::Chase;
        FVector2D Feet{-440,0};
        FRotator Look=FRotator::ZeroRotator;
        bool Long=false,Interceptor=false;
        int32 Fixture()const;
        int32 Using=0;
        float Until=0;
        bool bFreeLook=false, bWaitForNeutral=false;
        double Stride=0, Bob=0;
        float NextRefresh=0;
        TWeakObjectPtr<UProceduralMeshComponent> Interior;
        TWeakObjectPtr<UTextRenderComponent> Speed,Destination,Health;
        TWeakObjectPtr<USceneComponent> Gear,Instruments;
        TWeakObjectPtr<UStaticMeshComponent> Jets[2];
        TWeakObjectPtr<UMaterialInstanceDynamic> Drive;
        TWeakObjectPtr<UMaterialInstanceDynamic> Glass;
        float GearExtension=1;
        void Build(AVoyagerShip* Owner,USceneComponent* Root);
        void Update(AVoyagerShip* Owner,float Delta,float Age);
        void Move(float Forward,float Right,float Delta,bool Run);
        int32 Button()const;
        bool AtSeat()const{return Feet.X>178 && FMath::Abs(Feet.Y)<128;}
        bool AtHatch()const{return Feet.X<(Long?-1010:-377) && FMath::Abs(Feet.Y)<120;}
        FVector LocalEye()const{return Mode==EMode::Walk?FVector(Feet,Floor+164.+Bob):Eye();}
    };
}
