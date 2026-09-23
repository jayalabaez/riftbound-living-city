#pragma once
#include "CoreMinimal.h"

/** Where loose rubble comes to rest around one building, by rule and without a scene query.
 *
 * Inside the walls it is the top of the storeys still standing, or, for something already inside
 * a storey, that storey's floor. Around the walls it is the foundation apron, which stands on the
 * highest corner of the plot. Beyond the apron it is the planet's analytic ground, the surface the
 * city's own roads and sidewalks are laid on. Every machine computes the same answer from the same
 * inputs, which a heap with collision needs; the fragment shower confirms it with one trace where
 * a fragment lands (D-066).
 *
 * Local building frame: centimetres, +Z up from the building's ground datum (its floor).
 */
struct FVoyagerRuinGround
{
    /** A fragment or box may step up this far onto a ledge; anything taller is a wall to it. */
    static constexpr double StepCm=40.0;

    /** Standing: storeys still up. ReachCm: how far beyond the walls the ground is wanted. */
    void Init(int32 System,int32 Planet,const FVector& Origin,const FQuat& Rotation,double HalfWidth,double HalfDepth,
        double FloorHeight,int32 Standing,double ReachCm);
    bool IsInside(double X,double Y) const{return FMath::Abs(X)<=HalfW&&FMath::Abs(Y)<=HalfD;}
    bool IsOnApron(double X,double Y) const{return FMath::Abs(X)<=HalfW+Apron&&FMath::Abs(Y)<=HalfD+Apron;}
    /** The top of what still stands, local height. */
    double Top() const{return double(Standing)*FloorHeight;}
    /** The surface under (X,Y) for something coming down from FromZ. */
    double Below(double X,double Y,double FromZ) const;
    /** The analytic planet surface, bilinear over a lattice sampled once in Init. */
    double Ground(double X,double Y) const;

    double HalfW=0,HalfD=0,FloorHeight=480,Apron=225;
    int32 Standing=0;
private:
    static constexpr int32 LatticeSize=9;
    double Lattice[LatticeSize*LatticeSize]={};
    double LatticeHalf=1,LatticeStep=1;
};
