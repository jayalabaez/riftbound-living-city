#include "VoyagerFragments.h"
#include "Components/SkeletalMeshComponent.h"
#include "Engine/SkeletalMesh.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "ProceduralMeshComponent.h"
#include "Serialization/MemoryReader.h"

namespace VoyagerFragments
{
double HalfLength(int Part){return Part==1?12.:Part>3?44.:34.;}

namespace
{
    constexpr int32 Slots=5;
    struct FPiece { FProcMeshSection Surfaces[Slots]; };

    // The baked surfaces use the same UVs as the characters. Build tangent
    // frames once, so original cloth and skin normal maps still work in flight.
    bool ReadSection(FMemoryReader& File,double Half,FProcMeshSection& Surface)
    {
        int32 N=0,M=0;
        File<<N<<M;
        if(File.IsError()||N<0||N>30000||M<0||M>100000||M%3||(N==0)!=(M==0)||
            File.TotalSize()-File.Tell()<N*32+M*4)return false;
        auto& Vertices=Surface.ProcVertexBuffer;
        auto& Indices=Surface.ProcIndexBuffer;
        Vertices.SetNum(N);
        Indices.SetNum(M);
        for(auto& V:Vertices)
        {
            float F[8];
            File.Serialize(F,sizeof(F));
            for(float X:F)if(!FMath::IsFinite(X)||FMath::Abs(X)>160.f)return false;
            V.Position={F[0]-Half,F[1],F[2]};
            V.Normal=FVector(F[3],F[4],F[5]).GetSafeNormal();
            V.UV0={F[6],F[7]};
            V.Tangent.TangentX=FVector::ZeroVector;
            Surface.SectionLocalBox+=V.Position;
        }
        if(!M)return true;
        File.Serialize(Indices.GetData(),M*4);
        for(uint32 I:Indices)if(I>=uint32(N))return false;
        for(int32 I=0;I<M;I+=3)
        {
            auto& A=Vertices[Indices[I]];
            auto& B=Vertices[Indices[I+1]];
            auto& C=Vertices[Indices[I+2]];
            const auto U=B.UV0-A.UV0,V=C.UV0-A.UV0;
            const double Det=U.X*V.Y-U.Y*V.X;
            if(FMath::Abs(Det)<1.e-10)continue;
            const FVector X=(((B.Position-A.Position)*V.Y-(C.Position-A.Position)*U.Y)/Det).GetSafeNormal();
            for(auto* Corner:{&A,&B,&C})
            {
                Corner->Tangent.TangentX+=X;
                Corner->Tangent.bFlipTangentY=Det>0.;
            }
        }
        for(auto& V:Vertices)
        {
            FVector& Axis=V.Tangent.TangentX;
            Axis=FVector::VectorPlaneProject(Axis,V.Normal);
            if(!Axis.Normalize())Axis=FRotationMatrix::MakeFromZ(V.Normal).GetUnitAxis(EAxis::X);
        }
        return !File.IsError();
    }

    struct FLibrary
    {
        FPiece Parts[3][5];
        bool Ready=false;
        bool Load()
        {
            TArray<uint8> Bytes;
            if(!FFileHelper::LoadFileToArray(Bytes,*(FPaths::ProjectContentDir()/TEXT("CityData/trauma_fragments.bin"))))return false;
            FMemoryReader In(Bytes);
            int32 Magic=0;
            In<<Magic;
            if(Magic!=0x31465254)return false;
            for(auto& Model:Parts)for(int32 I=0;I<5;++I)
            {
                int32 Total=0;
                for(auto& Surface:Model[I].Surfaces)
                {
                    if(!ReadSection(In,HalfLength(I+1),Surface))return false;
                    Total+=Surface.ProcVertexBuffer.Num();
                }
                if(Total==0)return false;
            }
            return !In.IsError()&&In.Tell()==In.TotalSize();
        }
        FLibrary()
        {
            Ready=Load();
            if(!Ready)UE_LOG(LogTemp,Error,TEXT("Missing or invalid trauma_fragments.bin. Run Scripts/bake_voyager_fragments.py"));
        }
    };
    const FLibrary& Library(){static const FLibrary Surfaces;return Surfaces;}

    // The helmet is a separate procedural component on the head socket.
    // Copy its actual visor, plates and paint into the moving head frame.
    bool Helmet(UProceduralMeshComponent* View,USkeletalMeshComponent* Body)
    {
        const FTransform ToPiece=View->GetComponentTransform().Inverse();
        int32 Out=8;
        for(USceneComponent* Child:Body->GetAttachChildren())
        {
            auto* Kit=Cast<UProceduralMeshComponent>(Child);
            if(!Kit||Kit->GetAttachSocketName()!=TEXT("head"))continue;
            const auto Local=Kit->GetComponentTransform()*ToPiece;
            for(int32 I=0;I<Kit->GetNumSections();++I)
            {
                const auto* Original=Kit->GetProcMeshSection(I);
                if(!Original||Original->ProcIndexBuffer.IsEmpty())continue;
                FProcMeshSection Section=*Original;
                Section.SectionLocalBox.Init();
                for(auto& V:Section.ProcVertexBuffer)
                {
                    V.Position=Local.TransformPosition(V.Position);
                    V.Normal=Local.TransformVectorNoScale(V.Normal);
                    V.Tangent.TangentX=Local.TransformVectorNoScale(V.Tangent.TangentX);
                    Section.SectionLocalBox+=V.Position;
                }
                View->SetProcMeshSection(Out,Section);
                View->SetMaterial(Out++,Kit->GetMaterial(I));
            }
        }
        return Out>8;
    }
}

void Preload(){Library();}

bool Mount(UProceduralMeshComponent* View,USkeletalMeshComponent* Body,int Part)
{
    const auto& L=Library();
    if(!L.Ready||Part<1||Part>5||!Body||!Body->GetSkeletalMeshAsset())return false;
    const FString Name=Body->GetSkeletalMeshAsset()->GetName();
    const int32 Model=Name.Contains(TEXT("Guard"))?0:Name.Contains(TEXT("Female"))?2:1;
    const auto& Piece=L.Parts[Model][Part-1];
    if(Part==1&&Helmet(View,Body))return true;
    static const FName Names[]={TEXT("M_CharacterSkin"),TEXT("M_CharacterCloth"),TEXT("M_CharacterBoots"),
                                TEXT("M_CharacterHair"),TEXT("M_CharacterEyes")};
    for(int32 I=0;I<Slots;++I)
    {
        const auto& Section=Piece.Surfaces[I];
        if(Section.ProcIndexBuffer.IsEmpty())continue;
        const int32 Slot=Body->GetMaterialIndex(Names[I]);
        View->SetProcMeshSection(4+I,Section);
        View->SetMaterial(4+I,Body->GetMaterial(Slot==INDEX_NONE?I:Slot));
    }
    return true;
}
}
