#pragma once
class USkeletalMeshComponent;
class UProceduralMeshComponent;

namespace VoyagerFragments
{
    void Preload();
    double HalfLength(int Part);
    bool Mount(UProceduralMeshComponent* View,USkeletalMeshComponent* Body,int Part);
}
