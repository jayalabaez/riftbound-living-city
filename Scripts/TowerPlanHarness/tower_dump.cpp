#include "VoyagerTowerPlan.h"
#include <cstdio>
using namespace VoyagerTower;
static const char* FN(EFootprint F){static const char*N[]={"rect","chamfer","cross","round","twin","slab"};return N[int(F)];}
static const char* CN(ECrown C){static const char*N[]={"flat","mast","dome","blade","terrace","cluster"};return N[int(C)];}
static const char* PN(EProgramme P){static const char*N[]={"lobby","retail","market","office","habitat","plant","civic","penthouse"};return N[int(P)];}
int main(){
  const double BlockHalf=4270.0,MaxHeight=SkylineHeightCm;
  for(int32 Pick=0;Pick<3;++Pick){
    // A short, a middling and a giant.
    uint32 Seed=0;FTowerPlan Plan;
    for(uint32 S=0;S<100000;++S){
      Plan=PlanFor(Voyager::Hash(S*2654435761u+17u),BlockHalf,MaxHeight);
      const bool bWant=Pick==0?Plan.Storeys<20:Pick==1?(Plan.Storeys>40&&Plan.Storeys<60):Plan.Storeys>100;
      if(bWant){Seed=Voyager::Hash(S*2654435761u+17u);break;}
    }
    std::printf("\n=== tower seed %u : %d storeys, %.0f m + %.0f m crown, %s footprint, %s crown, entrance side %d ===\n",
      Seed,Plan.Storeys,Plan.HeightCm()/100,Plan.CrownHeightCm/100,FN(Plan.Footprint),CN(Plan.Crown),Plan.EntranceSide);
    if(Plan.bSkybridge)std::printf("    skybridge at storey %d\n",Plan.SkybridgeStorey);
    if(Plan.PlantStride)std::printf("    plant floor every %d storeys\n",Plan.PlantStride);
    for(int32 I=0;I<Plan.SegmentCount;++I){
      const FSegment&S=Plan.Segments[I];
      std::printf("    segment %d  storeys %3d..%-3d  %6.1f x %-6.1f m  yaw %+.2f  %-9s %s%s\n",
        I,S.FirstStorey,S.FirstStorey+S.Storeys-1,S.HalfWidthCm*2/100,S.HalfDepthCm*2/100,S.YawRadians,
        PN(S.Programme),S.bBalconies?"balconies ":"",S.bRibs?"ribs":"");
    }
    for(int32 Storey:{0,1,Plan.Storeys/2,Plan.Storeys-1}){
      FRoom Rooms[MaxRoomsPerStorey];
      const int32 N=StoreyLayout(Plan,Storey,Rooms,MaxRoomsPerStorey);
      double W=0,Dp=0,Y=0;PlateAt(Plan,Storey,W,Dp,Y);
      const FCore Core=CoreAt(Plan,Storey);
      std::printf("    storey %3d  %-9s plate %5.1f x %-5.1f m  core %4.1f x %-4.1f m  rooms %d",
        Storey,PN(ProgrammeAt(Plan,Storey)),W*2/100,Dp*2/100,Core.HalfWidthCm*2/100,Core.HalfDepthCm*2/100,N);
      if(N>0)std::printf("  (first %.1f x %.1f m)",Rooms[0].HalfWidthCm*2/100,Rooms[0].HalfDepthCm*2/100);
      std::printf("\n");
    }
  }
  return 0;}
