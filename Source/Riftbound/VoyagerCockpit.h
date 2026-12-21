#pragma once
#include "VoyagerFlightDeck.h"

namespace VoyagerDeck::Helm
{
// Centimetres in ship space. The same basis drives geometry, cockpit hit
// testing and UVs. The first three plates are screens, the rest key caps.
struct FPlate
{
    FVector Centre,Right,Up;
    double W,H;
    FIntRect Pixels;
    FVector Front()const{return Up^Right;}
    FVector At(double Y,double Z,double Raise=0)const{return Centre+Right*Y+Up*Z+Front()*Raise;}
    bool Contains(FVector Origin,FVector Direction)const;
};
constexpr int32 Displays=3,Keys=6;
constexpr int32 Width=1536,Height=384;
FPlate Instrument(uint8 Model,int32 Index);
FPlate Switch(uint8 Model,int32 Index);
void MakeDisplay(FDeck& Deck,AVoyagerShip* Owner);
}
