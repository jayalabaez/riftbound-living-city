#include "VoyagerSidearmView.h"
#include "VoyagerFragments.h"
#include "VoyagerTraumaFX.h"
#include "VoyagerAirframe.h"
#include "Engine/World.h"

namespace VoyagerSidearmView
{
namespace
{
    using namespace VoyagerDeck::Geometry;
    constexpr double MuzzleX=29.35;
    constexpr double RifleMuzzle=58.;
    struct FModel
    {
        FName Frame,Slide,Meter;
        double Length,SightHeight,Recoil;
        FLinearColor Paint,Trim;
    };

    const FModel& Model(EVoyagerItem Weapon)
    {
        static const FModel Models[]={
            {TEXT("PulseSidearm"),TEXT("PulseCarriage"),TEXT("PulseCounter"),MuzzleX,6.6,1.,{.57f,.67f,.66f},{.85f,.192f,.021f}},
            {TEXT("PatrolCarbine"),TEXT("PatrolCarriage"),TEXT("PatrolCounter"),RifleMuzzle,6.6,.71,{.13f,.19f,.24f},{.035f,.43f,.51f}},
            {TEXT("BreachShotgun"),TEXT("BreachCarriage"),TEXT("BreachCounter"),49.,6.2,1.8,{.32f,.17f,.071f},{.98f,.48f,.049f}},
            {TEXT("MarksmanSniper"),TEXT("MarksmanCarriage"),TEXT("MarksmanCounter"),85.,9.4,1.38,{.19f,.25f,.18f},{.45f,.64f,.28f}},
            {TEXT("ServicePistol"),TEXT("ServiceCarriage"),TEXT("ServiceCounter"),25.8,5.05,.91,{.28f,.32f,.39f},{.53f,.052f,.041f}}
        };
        static_assert(UE_ARRAY_COUNT(Models)==1+int32(EVoyagerItem::Count)-VoyagerItems::SupplyCount);
        return Models[VoyagerItems::IsWeapon(Weapon)?1+int32(Weapon)-VoyagerItems::SupplyCount:0];
    }
    constexpr int32 Capacity=24;

    UProceduralMeshComponent* Find(USceneComponent* Parent,FName Name)
    {
        for(USceneComponent* Child:Parent->GetAttachChildren())
            if(IsValid(Child)&&Child->GetFName()==Name)return Cast<UProceduralMeshComponent>(Child);
        return nullptr;
    }

    // A swept, chamfered receiver section. Width and height are half extents.
    // The sweep keeps the moving carriage inside its rails during recoil.
    struct FProfile
    {
        double X,Y,Z,W,H,Chamfer;
        FVector Point(int32 Index)const
        {
            const double C=FMath::Min3(Chamfer,W,H);
            const FVector2D Rim[]={{W-C,H},{W,H-C},{W,C-H},{W-C,-H},
                {C-W,-H},{-W,C-H},{-W,H-C},{C-W,H}};
            const auto P=Rim[Index%8];
            return {X,Y+P.X,Z+P.Y};
        }
    };
    void Sweep(FBuilder& B,EFinish M,FProfile Start,FProfile End,bool Caps=false)
    {
        for(int32 I=0;I<8;++I)
        {
            const FVector A=Start.Point(I),C=Start.Point(I+1),D=End.Point(I+1),E=End.Point(I);
            B.Face(M,A,C,D,E,FVector(0.,A.Y+C.Y-2.*Start.Y,A.Z+C.Z-2.*Start.Z));
            if(Caps)
            {
                const FVector O(Start.X,Start.Y,Start.Z),Q(End.X,End.Y,End.Z);
                B.Face(M,A,C,O,O,-FVector::ForwardVector);
                B.Face(M,E,D,Q,Q,FVector::ForwardVector);
            }
        }
    }

    // Side-loading power cell, open trigger guard and a textured ribbed grip.
    void Lower(FBuilder& B)
    {
        Sweep(B,Charcoal,{.4,0,-1.63,2.87,1.52,.42},{13,0,-1.65,3.08,1.48,.65},true);
        Sweep(B,Alloy,{13,0,-1.65,3.08,1.48,.65},{22,0,-1.43,2.13,1.15,.48},true);
        Sweep(B,Charcoal,{21.8,0,-1.45,2.25,1.25,.56},{25.6,0,-.98,1.81,.92,.67},true);
        B.Beam(Charcoal,{4.2,0,-2.2},{.8,0,-15.9},4.55,6.4);
        B.Beam(Alloy,{11.35,0,-3.0},{9.54,0,-7.36},1.65,.72);
        B.Beam(Charcoal,{9.7,0,-7.15},{4.5,0,-7.72},1.63,.63);
        B.Beam(Alloy,{8.65,0,-3.1},{8.15,0,-5.69},.88,.63);
        B.Block(Charcoal,{.89,0,-15.65},{6.15,5.72,1.14},FRotator(-10,0,0).Quaternion());
        for(int32 I=0;I<10;++I)
            B.Block(Seat,{4.22-I*.32,0,-4.1-I*1.16},{6.37,4.65,.86},FRotator(-11,0,0).Quaternion());

        for(double S:{-1.,1.})
        {
            const double Y=S*3.01;
            B.Block(Teal,{9,Y,-1.55},{8.9,.25,1.5});
            B.Block(Amber,{11.9,Y+S*.137,-1.55},{1.5,.07,.56});
            for(int32 I=0;I<4;++I)
                B.Block(Charcoal,{5.61+I*.86,Y+S*.15,-1.55},{.33,.12,1.39},FRotator(24,0,0).Quaternion());
            B.Block(Alloy,{3.0,S*2.91,-1.6},{1.8,.32,1.42});
            B.Block(Charcoal,{3.0,S*3.08,-1.6},{.72,.12,.72},FRotator(45,0,0).Quaternion());
        }

        // Sealed pressure glove. Knuckles curl behind the trigger guard.
        Sweep(B,Seat,{-14,9,-18.8,5.62,5.1,2.5},{-3.4,3.5,-12.45,4.91,4.4,2.6},true);
        Sweep(B,Alloy,{-10.6,7.3,-17,6.,5.9,2.6},{-8.2,6.3,-15.58,5.86,5.56,2.56},true);
        Sweep(B,Seat,{-3.4,3.5,-12.45,4.91,4.4,2.6},{2.6,1.48,-9.28,4.05,5.67,2.14},true);
        B.Beam(Seat,{-2.4,.8,-9.97},{1.27,-3.02,-5.7},2.86,3.46);
        B.Beam(Seat,{1.04,-3.25,-5.75},{5.42,-2.78,-4.99},2.68,2.74);
        for(int32 I=0;I<3;++I)
        {
            const double X=6.36-.5*I,Z=-8.93-2.01*I;
            B.Beam(Seat,{X-3,3.18,Z},{X+.3,1.55,Z+.13},2.,2.18);
            B.Beam(Seat,{X,1.6,Z},{X-.37,-2.15,Z},2.14,1.88);
            B.Beam(Seat,{X-.14,-2.17,Z},{X-3.12,-2.61,Z+.03},2.28,1.88);
        }
        B.Beam(Seat,{3.77,3.81,-6.16},{8.48,1.97,-5.6},2.18,2.14);
        B.Beam(Seat,{8.24,1.92,-5.66},{7.87,-.37,-5.36},1.78,1.84);
    }

    void Barrel(FBuilder& B)
    {
        B.Ring(Charcoal,{13.,0,0},14.,2.14,1.79,20);
        for(int32 I=0;I<4;++I)
        {
            const double X=18.1+I*1.38;
            B.Ring(Alloy,{X,0,0},.72,2.51,2.23,20);
            B.Ring(Ice,{X+.71,0,0},.24,2.23,2.15,20);
        }
        B.Ring(Alloy,{24.,0,0},.72,2.,2.39,20);
        B.Ring(Charcoal,{24.72,0,0},2.65,2.39,2.39,20);
        B.Ring(Teal,{27.37,0,0},.52,2.39,2.35,20);
        B.Ring(Alloy,{27.89,0,0},1.46,2.35,1.98,20);
        B.Ring(Charcoal,{MuzzleX,0,0},.01,1.98,1.18,20);
        B.Ring(Charcoal,{MuzzleX,0,0},-2.2,1.18,1.04,20,true);
        B.Ring(Ice,{27.15,0,0},.01,1.04,0.,20);
        B.Block(Charcoal,{24.8,0,2.36},{3.57,1.8,1.25});
        B.Block(Alloy,{25.04,0,3.82},{1.65,.57,2.27});
        B.Block(Amber,{24.2,0,4.87},{.28,.61,.53});
    }

    // Open reflex sight. The front post and illuminated rear notches sit
    // below the centre ray at full focus, leaving the target unobstructed.
    void Sight(FBuilder& B)
    {
        B.Block(Charcoal,{4.7,0,3.08},{7.3,6.6,1.});
        for(double S:{-1.,1.})
        {
            B.Beam(Alloy,{2.7,S*2.65,3.4},{2.7,S*3.53,5.22},1.6,.73);
            B.Beam(Charcoal,{2.7,S*3.49,5.04},{2.7,S*3.21,8.73},1.72,.72);
            B.Beam(Alloy,{2.7,S*3.23,8.59},{2.7,S*2.43,9.47},1.75,.49);
            B.Block(Ice,{1.82,S*3.33,6.6},{.12,.43,.16});
            B.Block(Charcoal,{2.23,S*1.42,4.1},{2.3,1.0,1.64});
            B.Block(Ice,{1.06,S*1.42,4.61},{.15,.45,.41});
            B.Block(Alloy,{3.43,S*3.21,3.16},{2.74,.64,.72});
        }
    }

    // The patrol barrel, vented shroud, folding butt and supporting arm
    // share the receiver sections. No additional per-part draws or ticks.
    void RifleKit(FBuilder& B)
    {
        Sweep(B,Charcoal,{15,0,0,3.15,2.5,.65},{41,0,0,2.74,2.85,.8},true);
        Sweep(B,Ivory,{17,0,.34,3.32,2.62,.8},{34,0,.34,3.28,2.35,.8},true);
        B.Block(Alloy,{28,0,2.99},{24,2.7,.55});
        for(int32 I=0;I<12;++I)
            B.Block(Charcoal,{17.7+I*1.91,0,3.44},{1.19,3.83,.49});
        for(double S:{-1.,1.})
        {
            for(int32 I=0;I<7;++I)
                B.Block(Charcoal,{19.+I*2.18,S*3.3,.57},{.98,.32,2.51},FRotator(-23,0,0).Quaternion());
            B.Beam(Teal,{17,S*3.22,-1.42},{34,S*3.16,-1.19},.65,.44);
            B.Beam(Alloy,{3.,S*2.37,-2.25},{-13.,S*2.37,-4.4},.68,1.15);
        }
        B.Block(Seat,{-13.52,0,-6.7},{2.4,5.45,7.2},FRotator(-8,0,0).Quaternion());
        B.Block(Alloy,{-.24,0,-2.5},{1.2,5.87,1.24});
        B.Ring(Alloy,{41,0,0},9.4,1.6,1.44,16);
        for(int32 I=0;I<4;++I)
            B.Ring(Charcoal,{42.+I*1.27,0,0},.66,1.99,1.97,16);
        B.Ring(Teal,{48.7,0,0},.9,1.53,1.53,16);
        B.Ring(Charcoal,{50,0,0},8.,2.29,2.06,16);
        B.Ring(Alloy,{RifleMuzzle,0,0},.01,2.06,1.37,16);
        B.Ring(Charcoal,{RifleMuzzle,0,0},-2.48,1.37,1.14,16,true);
        B.Ring(Ice,{RifleMuzzle-2.48,0,0},.01,1.14,0.,16);
        B.Block(Alloy,{39.,0,4.23},{1.32,.52,2.94});
        B.Block(Amber,{38.31,0,5.46},{.25,.58,.48});

    }

    void SupportArm(FBuilder& B)
    {
        // Sleeved forearm and glove wrapped around an angled forward grip.
        B.Beam(Charcoal,{28,0,-2.36},{23.5,0,-12.47},4.29,4.48);
        Sweep(B,Seat,{-7,-28,-22,5.36,6.54,2.5},{16,-9,-12,5.29,5.21,2.31},true);
        Sweep(B,Alloy,{13,-11.2,-12.95,5.68,5.88,2.44},{16,-9,-12,5.87,5.53,2.54},true);
        Sweep(B,Seat,{16,-9,-12,4.85,4.91,2.35},{25,-3.43,-7,3.6,4.64,1.83},true);
        B.Beam(Seat,{21.7,-5.14,-5.8},{28.52,-3.46,-1.83},2.97,2.71);
        for(int32 I=0;I<4;++I)
        {
            const double X=29.12-I*.84,Z=-4.38-I*1.93;
            B.Beam(Seat,{X-5.,-4.,Z},{X,-2.,Z},2.16,2.12);
            B.Beam(Seat,{X,-2.,Z},{X,2.,Z},2.08,2.1);
            B.Beam(Seat,{X,2.,Z},{X-2.18,3.09,Z},2.12,2.14);
        }
    }

    // Paired bores, a guarded bead and broad sliding pump. The glove and
    // pump use the same moving batch as the bolt, including during reload.
    void Breacher(FBuilder& B,FBuilder& Slide)
    {
        Sweep(B,Ivory,{14.,0,0,3.46,2.98,.82},{22.,0,0,4.85,3.26,1.12},true);
        Sweep(Slide,Charcoal,{22.,0,-1.,5.,2.76,.86},{34.,0,-1.,5.,2.76,.86},true);
        for(int32 I=0;I<7;++I)
            Sweep(Slide,Ivory,{22.1+I*1.7,0,-1.,5.18,2.94,1.05},{23.14+I*1.7,0,-1.,5.18,2.94,1.05},true);
        B.Block(Alloy,{31.,0,2.64},{28.,1.6,.83});
        for(double Side:{-1.,1.})
        {
            const double Y=Side*2.32;
            B.Ring(Charcoal,{21.,Y,.86},28.,2.28,2.15,20);
            B.Ring(Alloy,{41.,Y,.86},6.,2.39,2.39,20);
            B.Ring(Teal,{46.,Y,.86},.64,2.45,2.45,20);
            B.Ring(Alloy,{49.,Y,.86},.01,2.16,1.63,20);
            B.Ring(Charcoal,{49.,Y,.86},-5.,1.63,1.49,20,true);
            B.Ring(Amber,{44.,Y,.86},.01,1.49,0.,20);
            B.Beam(Charcoal,{-1.,Y,3.},{1.,Y,5.73},1.76,1.04);
            B.Block(Amber,{.21,Y,5.37},{.23,.57,.28});
            B.Beam(Alloy,{3.,Y,-2.6},{-11.,Y,-5.65},1.4,2.);
            for(int32 I=0;I<4;++I)
            {
                const double X=4.+2.6*I;
                B.Beam(Teal,{X,Side*3.91,-1.67},{X,Side*3.91,1.78},1.8,1.8);
                B.Block(Alloy,{X,Side*3.91,2.1},{1.97,1.97,.72});
            }
        }
        B.Block(Seat,{-12.,0,-7.},{2.6,6.4,7.});
        B.Block(Charcoal,{44.,0,4.01},{2.1,1.21,2.54});
        B.Block(Amber,{42.86,0,5.26},{.37,.69,.68});
        SupportArm(Slide);
    }

    // Optical tube is physically open. No scene capture or magnified render
    // target: the camera itself zooms and the world stays visible down the bore.
    void Marksman(FBuilder& B)
    {
        Sweep(B,Ivory,{16.,0,0,3.62,3.42,.63},{48.,0,0,2.31,2.12,.95},true);
        Sweep(B,Charcoal,{-16.,0,-5.5,3.22,3.87,.83},{2.,0,-2.76,2.46,1.34,.64},true);
        B.Ring(Alloy,{48.,0,0},37.,1.43,1.13,20);
        B.Ring(Charcoal,{71.,0,0},14.,2.29,2.26,20);
        B.Ring(Teal,{72.,0,0},.77,2.36,2.36,20);
        B.Ring(Alloy,{85.,0,0},.01,2.26,1.33,20);
        B.Ring(Charcoal,{85.,0,0},-3.,1.33,1.17,20,true);
        for(int32 I=0;I<9;++I)
            B.Ring(Charcoal,{48.1+I*1.95,0,0},.99,1.98,1.77,16);
        for(double Side:{-1.,1.})
        {
            B.Beam(Teal,{18.,Side*3.55,-.31},{46.,Side*2.42,-.31},.46,.58);
            B.Beam(Alloy,{33.,Side*2.59,-1.7},{53.,Side*1.76,-2.44},1.23,1.44);
        }
        constexpr double Z=9.4;
        B.Block(Alloy,{14.,0,3.67},{28.,4.1,1.36});
        B.Ring(Charcoal,{-3.,0,Z},31.,5.65,5.78,32);
        B.Ring(Alloy,{-3.,0,Z},.01,4.94,5.65,32);
        B.Ring(Seat,{-3.,0,Z},31.,4.94,5.33,32,true);
        B.Ring(Teal,{-3.04,0,Z},.02,5.19,5.32,32);
        for(int32 I=0;I<4;++I)
            B.Ring(Alloy,{-2.+I*1.09,0,Z},.48,5.9,5.93,32);
        for(double X:{6.,22.})
        {
            B.Ring(Ivory,{X,0,Z},2.,6.14,6.14,32);
            B.Block(Charcoal,{X+1.,0,3.91},{2.72,6.64,1.5});
        }
        B.Block(Charcoal,{14.,0,15.68},{4.3,4.3,2.46});
        B.Block(Teal,{14.,0,16.17},{4.42,4.42,.29});
        SupportArm(B);
    }

    void ServicePistol(FBuilder& B,FBuilder& Slide)
    {
        Sweep(Slide,Ivory,{14.,0,.31,2.99,2.52,.52},{24.34,0,.36,2.49,2.14,.59},true);
        B.Ring(Charcoal,{22.,0,0},3.8,1.45,1.42,18);
        B.Ring(Alloy,{25.8,0,0},.01,1.42,.95,18);
        B.Ring(Charcoal,{25.8,0,0},-1.57,.95,.92,18,true);
        for(double Side:{-1.,1.})
        {
            Slide.Block(Charcoal,{1.22,Side*1.49,3.59},{2.25,1.34,1.74});
            Slide.Block(Ice,{.063,Side*1.49,3.89},{.24,.44,.37});
            for(int32 I=0;I<5;++I)
                Slide.Block(Charcoal,{17.+I*1.36,Side*(2.85-I*.069),.98},{.61,.39,1.67},FRotator(-25,0,0).Quaternion());
        }
        Slide.Block(Charcoal,{22.,0,3.35},{1.83,.61,1.86});
        Slide.Block(Amber,{21.,0,4.09},{.3,.49,.46});
    }

    void Carriage(FBuilder& B)
    {
        const FProfile Rear={0,0,.28,2.98,2.34,.5},Breech={2.11,0,.35,3.4,2.77,.74};
        const FProfile Bridge={12.62,0,.81,3.17,2.14,.72},Nose={18.2,0,1.,2.58,1.58,.59};
        Sweep(B,Alloy,Rear,Breech,true);
        Sweep(B,Ivory,Breech,Bridge);
        Sweep(B,Charcoal,Bridge,Nose,true);
        B.Block(Charcoal,{-.07,0,.24},{.32,5.21,3.71});
        B.Block(Alloy,{-.14,0,-1.77},{.33,4.3,.2});
        B.Block(Teal,{-.14,0,2.19},{.33,4.3,.18});
        for(double S:{-1.,1.})
        {
            // Flank vents, impact rails and fasteners, all in the slide batch.
            B.Beam(Teal,{2.08,S*3.37,-1.26},{12.52,S*3.16,-.34},.32,.53);
            B.Beam(Charcoal,{2.21,S*3.45,.06},{12.44,S*3.21,.70},.29,.94);
            B.Beam(Ice,{7.12,S*3.49,.37},{11.9,S*3.35,.65},.17,.25);
            for(int32 I=0;I<4;++I)
                B.Block(Alloy,{2.79+I*.83,S*(3.4-I*.014),.54},{.31,.29,2.12},FRotator(20,0,0).Quaternion());
            for(int32 I=0;I<5;++I)
            {
                B.Block(Alloy,{13.33+I*.94,S*(3.04-I*.09),1.18},{.41,.58,1.79},FRotator(-26,0,0).Quaternion());
                B.Block(Charcoal,{8.66+I*.8,S*1.23,2.97},{.26,1.05,.25});
            }
            B.Block(Charcoal,{1.11,S*2.67,2.24},{1.21,.69,.92},FRotator(0,0,-S*34).Quaternion());
            B.Block(Teal,{-.06,S*2.79,.3},{.21,.24,1.28});
        }
        B.Block(Alloy,{15.36,0,2.73},{5.9,1.34,.38});
        B.Block(Teal,{15.36,0,2.99},{3.69,.5,.14});
    }

    UMaterialInstanceDynamic* Finish(AActor* Owner,const TCHAR* Name,FLinearColor Tint,float Glow=0.f)
    {
        const FString Path=FString::Printf(TEXT("/Game/Ships/Materials/M_Kestrel%s.M_Kestrel%s"),Name,Name);
        auto* Parent=LoadObject<UMaterialInterface>(nullptr,*Path);
        if(!Parent)return nullptr;
        auto* Material=UMaterialInstanceDynamic::Create(Parent,Owner);
        Material->SetVectorParameterValue(TEXT("Tint"),Tint);
        if(Glow>0)Material->SetScalarParameterValue(TEXT("Glow"),Glow);
        return Material;
    }

    UProceduralMeshComponent* Build(AActor* Owner,USceneComponent* Camera,EVoyagerItem Weapon)
    {
        if(VoyagerTraumaFX::Level()==2)VoyagerFragments::Preload();
        UMaterialInstanceDynamic* Surface[Count]{};
        const auto& Kit=Model(Weapon);
        Surface[Ivory]=Finish(Owner,TEXT("HullPaint"),Kit.Paint);
        Surface[Teal]=Finish(Owner,TEXT("Livery"),Kit.Trim);
        Surface[Charcoal]=Finish(Owner,TEXT("DarkPanels"),{.026f,.039f,.051f});
        Surface[Alloy]=Finish(Owner,TEXT("BrushedMetal"),{.23f,.29f,.32f});
        Surface[Seat]=Finish(Owner,TEXT("Interior"),{.094f,.105f,.111f});
        Surface[Ice]=Finish(Owner,TEXT("Instrument"),{.025f,.85f,.9f},1.6f);
        Surface[Amber]=Finish(Owner,TEXT("Instrument"),{1.f,.29f,.025f},2.f);

        auto Attach=[&](FName Name,USceneComponent* Parent,FBuilder& B)
        {
            auto* View=NewObject<UProceduralMeshComponent>(Owner,Name,RF_Transient);
            Owner->AddInstanceComponent(View);
            View->SetupAttachment(Parent);
            View->SetOnlyOwnerSee(true);
            View->SetCastShadow(false);
            View->SetFirstPersonPrimitiveType(EFirstPersonPrimitiveType::FirstPerson);
            View->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            View->SetGenerateOverlapEvents(false);
            View->SetCanEverAffectNavigation(false);
            View->SetComponentTickEnabled(false);
            int32 Section=0;
            for(int32 I=0;I<Count;++I)
            {
                auto& P=B.Parts[I];
                if(P.V.IsEmpty())continue;
                for(auto& Texel:P.UV)Texel*=5.;
                View->CreateMeshSection_LinearColor(Section,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
                if(Surface[I])View->SetMaterial(Section,Surface[I]);
                ++Section;
            }
            View->RegisterComponent();
            return View;
        };
        FBuilder Fixed,Slide,Readout;
        Lower(Fixed);
        Carriage(Slide);
        switch(Weapon)
        {
        case EVoyagerItem::Carbine: RifleKit(Fixed); SupportArm(Fixed); Sight(Fixed); break;
        case EVoyagerItem::Shotgun: Breacher(Fixed,Slide); break;
        case EVoyagerItem::Sniper: Marksman(Fixed); break;
        case EVoyagerItem::Pistol: ServicePistol(Fixed,Slide); break;
        default: Barrel(Fixed); Sight(Fixed); break;
        }
        auto* Frame=Attach(Kit.Frame,Camera,Fixed);
        Frame->ComponentTags.Add(TEXT("VoyagerViewModel"));
        auto* Upper=Attach(Kit.Slide,Frame,Slide);
        auto* Meter=Attach(Kit.Meter,Upper,Readout);
        Meter->SetMaterial(0,Finish(Owner,TEXT("Instrument"),{.06f,1.f,.71f},1.5f));
        return Frame;
    }

    void Digits(UProceduralMeshComponent* Meter,int32 Ammo)
    {
        // The only variable topology is this tiny one-section readout.
        // Updating it on ammunition changes avoids a mesh per LED.
        const int32 Charge=FMath::Clamp(Ammo,0,Capacity);
        const FName Key(TEXT("Cell"),Charge+1);
        if(Meter->ComponentTags.Contains(Key))return;
        Meter->ComponentTags.Reset(1);
        Meter->ComponentTags.Add(Key);
        FBuilder B;
        constexpr uint8 Segments[]={0x3F,0x06,0x5B,0x4F,0x66,0x6D,0x7D,0x07,0x7F,0x6F};
        const FVector2D Offsets[]={{0.,1.},{.52,.5},{.52,-.5},{0.,-1.},{-.52,-.5},{-.52,.5},{0.,0.}};
        for(int32 Index=0;Index<2;++Index)
        {
            const uint8 Digit=Segments[Index==0?Charge/10:Charge%10];
            for(int32 I=0;I<7;++I)
            {
                if(!(Digit&(1<<I)))continue;
                const FVector2D P=Offsets[I];
                const bool Flat=I==0||I==3||I==6;
                B.Block(Ice,{-.264,Index*1.76-.88+P.X,.52+P.Y},{.036,Flat?.91:.155,Flat?.151:.84});
            }
        }
        // Four banks of six segments, plus the exact chamber count.
        for(int32 J=0;J<Charge;++J)
            B.Block(Ice,{-.264,-2.125+J*.179+(J/6)*.067,-1.10},{.036,.131,.255});
        auto& P=B.Parts[Ice];
        Meter->CreateMeshSection_LinearColor(0,P.V,P.Tri,P.N,P.UV,TArray<FLinearColor>(),P.T,false);
        if(auto* M=Cast<UMaterialInstanceDynamic>(Meter->GetMaterial(0)))
            M->SetVectorParameterValue(TEXT("Tint"),Charge==0?FLinearColor(1,.035f,.008f):
                Charge<=6?FLinearColor(1,.30f,.02f):FLinearColor(.065f,.95f,.84f));
    }
}

void Update(AActor* Owner,USceneComponent* Camera,float Focus,float Kick,float Reload,int32 Ammo,bool Visible,EVoyagerItem Weapon)
{
    if(!IsValid(Owner)||!IsValid(Camera)||Owner->GetNetMode()==NM_DedicatedServer)return;
    // Create each view model only on first use. Switching weapons reuses it.
    const auto& Kit=Model(Weapon);
    UProceduralMeshComponent* Frame=nullptr;
    for(USceneComponent* Child:Camera->GetAttachChildren())
    {
        if(!IsValid(Child)||!Child->ComponentHasTag(TEXT("VoyagerViewModel")))continue;
        if(Visible&&Child->GetFName()==Kit.Frame)Frame=Cast<UProceduralMeshComponent>(Child);
        else if(Child->GetVisibleFlag())Child->SetVisibility(false,true);
    }
    if(!Visible)return;
    if(!Frame)Frame=Build(Owner,Camera,Weapon);
    if(!Frame->GetVisibleFlag())Frame->SetVisibility(true,true);
    const double Aim=FMath::SmoothStep(0.,1.,double(Focus));
    const double Travel=FMath::Clamp(double(Kick),0.,1.)*Kit.Recoil;
    const double Cycle=FMath::Sin(UE_PI*FMath::Clamp(double(Reload),0.,1.));
    const double Sway=(1.-Aim)*FMath::Clamp(Owner->GetVelocity().Size()/580.,0.,1.);
    const double Phase=Owner->GetWorld()->GetTimeSeconds()*9.;
    const bool Scoped=Weapon==EVoyagerItem::Sniper;
    const FVector Hip=Scoped?FVector(33.,17.,-18.):FVector(32.,15.,-14.2);
    const FVector Grip=FMath::Lerp(Hip,FVector(Scoped?29.:39.,0.,-Kit.SightHeight),Aim);
    const FVector Shift(-Travel*2.3-Cycle*1.8,Sway*.51*FMath::Sin(Phase*.5)+Cycle*4.,
                        Sway*.43*FMath::Cos(Phase)+Travel*.27-Cycle*5.7);
    const double Pitch=FMath::Lerp(2.45,0.,Aim)+Travel*(5.1-(Scoped?4.65:3.3)*Aim)+Cycle*10.;
    const FRotator Rotation(Pitch,-6.*(1.-Aim)-Cycle*8.,3.5*(1.-Aim)+Travel*1.9-Cycle*39.);
    Frame->SetRelativeLocationAndRotation(Grip+Shift,Rotation);
    if(auto* Slide=Find(Frame,Kit.Slide))
    {
        Slide->SetRelativeLocation(FVector(-1.65*Travel-2.*Cycle*Cycle,0,0));
        if(auto* Meter=Find(Slide,Kit.Meter))Digits(Meter,Ammo);
    }
}

FVector Muzzle(AActor* Owner,USceneComponent* Camera)
{
    if(!IsValid(Camera))return IsValid(Owner)?Owner->GetActorLocation():FVector::ZeroVector;
    for(int32 Index=VoyagerItems::SupplyCount;Index<=int32(EVoyagerItem::Count);++Index)
    {
        const auto& Kit=Model(EVoyagerItem(Index));
        if(auto* Frame=Find(Camera,Kit.Frame);Frame&&Frame->GetVisibleFlag())
            return Frame->GetComponentTransform().TransformPosition(FVector(Kit.Length,0,0));
    }
    return Camera->GetComponentTransform().TransformPosition(FVector(61,12,-13));
}
}
