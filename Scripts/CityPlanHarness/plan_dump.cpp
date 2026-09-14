#include "VoyagerCityPlan.h"
#include <cstdio>
using namespace VoyagerCityPlan;
static uint32 PlanetSeedOf(int32 S,int32 P){return Voyager::Hash(uint32(S)*7919u+uint32(P)*104729u+4829u)&0x7fffffffu;}
static uint32 SiteSeedOf(int32 S,int32 P,int32 T){return Voyager::Hash(PlanetSeedOf(S,P)^uint32(T+1)*73856093u);}
static const char* Dc(EDistrict D){switch(D){case EDistrict::Civic:return "CV";case EDistrict::Commercial:return "CM";
    case EDistrict::MixedUse:return "MX";case EDistrict::Residential:return "RS";default:return "IN";}}
static const char* Rn(int32 R){static const char* N[]={"cafe","clin","mkt ","work","home","civc"};return N[R];}
int main(){
  const FCityForm& F=DefaultForm();
  for(int32 Site:{0,1}){
    const uint32 Seed=SiteSeedOf(42,4,Site);
    int32 Roles[PlotCount];AssignRoles(Seed,Roles);
    std::printf("\n=== system 42 planet 4 site %d ===\n",Site);
    std::printf("axis classes (0..8): ");
    for(int32 A=0;A<StreetAxes;++A)std::printf("%c ",RoadClassFor(A)==ERoadClass::Primary?'P':RoadClassFor(A)==ERoadClass::Secondary?'S':'l');
    std::printf("\n\n");
    for(int32 Row=0;Row<GridSize;++Row){
      for(int32 Col=0;Col<GridSize;++Col){
        const int32 I=PlotIndexAt(Col,Row);
        if(I==INDEX_NONE){std::printf("[  SQUARE  ]");continue;}
        FPlot P;BuildPlot(I,Seed,F,Roles,P);
        std::printf("[%s %s %2d]",Dc(P.District),Rn(P.Role),P.Storeys);
      }
      std::printf("\n");
    }
    // footprint / offset detail for one row
    std::printf("\nrow 0 geometry:\n");
    for(int32 Col=0;Col<GridSize;++Col){
      const int32 I=PlotIndexAt(Col,0);FPlot P;BuildPlot(I,Seed,F,Roles,P);
      const double CellX=(double(P.Column)-(GridSize-1)*.5)*PlotSpacingCm;
      const double CellY=(double(P.Row)-(GridSize-1)*.5)*PlotSpacingCm;
      std::printf("  plot %2d %s  %4.0f x %4.0f cm  yaw %+.3f  offset (%+5.0f,%+5.0f)  approach %3.0f\n",
        I,Dc(P.District),P.WidthCm,P.DepthCm,P.YawRadians,P.CentreXCm-CellX,P.CentreYCm-CellY,P.ApproachCm);
    }
  }
  std::printf("\nroad right of way (cm): primary %.0f  secondary %.0f  local %.0f\n",
    2*RoadHalfFootprintCm(4,F),2*RoadHalfFootprintCm(2,F),2*RoadHalfFootprintCm(1,F));
  return 0;}
