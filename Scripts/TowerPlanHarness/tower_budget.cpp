// Counts the instances the exterior presenter emits, from the same plan it reads.
// Mirrors VoyagerEcumenopolis::Build's part emission; if that changes, change this.
#include "VoyagerTowerPlan.h"
#include <cstdio>
#include <algorithm>
#include <vector>
using namespace VoyagerTower;
constexpr int32 MaxDressingParts=8;

static int32 PartsFor(const FTowerPlan& P,bool Fine)
{
    if(!Fine)return 9;                               // current coarse 3-by-3 impostor cluster
    int32 N=1;                                        // podium
    for(int32 I=1;I<P.SegmentCount;++I)
        N += P.Footprint==EFootprint::Twin ? 2
           : P.Footprint==EFootprint::Cross ? 2
           : (Fine&&P.Footprint==EFootprint::Chamfered) ? 2 : 1;
    switch(P.Crown){
        case ECrown::Mast: N += Fine?2:1; break;
        case ECrown::Dome: case ECrown::Blade: case ECrown::Terrace: N += 1; break;
        case ECrown::Cluster: N += 3; break;
        default: break; }
    int32 Dress=3;                                    // podium strip, two plant boxes
    if(P.PlantStride>0)
        for(int32 S=P.PlantStride;S<P.Storeys;S+=P.PlantStride)
            if(ProgrammeAt(P,S)==EProgramme::Plant)++Dress;
    for(int32 I=1;I<P.SegmentCount;++I) if(P.Segments[I].bBalconies) Dress+=2;
    Dress+=P.SignCount;
    if(P.bSkybridge)++Dress;
    return N+std::min(Dress,MaxDressingParts);
}
int main(){
    const double BlockHalf=4270.0,MaxHeight=SkylineHeightCm;
    const int32 Cells=24,Blocks=64;
    for(int32 Pass=0;Pass<2;++Pass){
        const bool Fine=Pass==0;
        std::vector<int32> PerCell;
        long long Total=0;int32 WorstTower=0;
        for(int32 C=0;C<4000;++C){
            int32 CellTotal=0;
            for(int32 B=0;B<Blocks;++B){
                const uint32 Seed=Voyager::Hash(uint32(C)*2654435761u^uint32(B)*104729u);
                const int32 Parts=PartsFor(PlanFor(Seed,BlockHalf,MaxHeight),Fine);
                CellTotal+=Parts;Total+=Parts;WorstTower=std::max(WorstTower,Parts);
            }
            PerCell.push_back(CellTotal);
        }
        std::sort(PerCell.begin(),PerCell.end());
        const double Mean=double(Total)/PerCell.size();
        std::printf("%s cells: per tower mean %.1f worst %d | per cell mean %.0f p99 %d worst %d | %d cells -> mean %.0f worst %d\n",
            Fine?"fine  ":"coarse",Mean/Blocks,WorstTower,Mean,PerCell[PerCell.size()*99/100],PerCell.back(),
            Cells,Mean*Cells,PerCell.back()*Cells);
    }
    return 0;}
