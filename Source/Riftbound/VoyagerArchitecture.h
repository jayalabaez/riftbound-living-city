#pragma once
#include "VoyagerData.h"

namespace VoyagerArchitecture
{
    enum class EForm : uint8 { Cascade, Lantern, Foundry, Meridian, Orchard, Sail };
    struct FDesign
    {
        EForm Form;
        int32 Finish;
        double Crown;
        // Retract only the rear wall. The stair and lift coordinates remain
        // invariant, and each smaller slab leaves the previous roof as a ledge.
        double Retreat(int32 Level,int32 Floors,double Depth) const
        {
            if(Level<2 || Floors<4)return 0.;
            const double Limit=FMath::Clamp(Depth-1490.,0.,Depth*.31);
            switch(Form)
            {
            case EForm::Cascade: return Limit*FMath::FloorToDouble(4.*Level/Floors)/3.;
            case EForm::Sail: return Limit*FMath::Square(double(Level-1)/(Floors-2));
            case EForm::Foundry: return Level>=Floors-1 ? Limit*.7 : 0.;
            default: return 0.;
            }
        }
    };
    inline FDesign Design(uint32 Seed,int32 Index,int32 Role)
    {
        const uint32 H=Voyager::Hash(Seed^uint32(Index+1)*46817u);
        // Apartments preserve both rows of eight homes and the external lift apron.
        const auto Form=Role==4 ? ((H&1)?EForm::Orchard:EForm::Meridian) :
            Role==3 ? EForm::Foundry : EForm((H>>5)%6);
        return {Form,int32((H>>10)%4),410.+double((H>>15)%670)};
    }
}
