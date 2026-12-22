// Compile as C++17 with Mados WoW/Source/WorldClient/HD on the include path.
#include "HdCataViewDistance.h"
#include <cassert>
#include <cstdio>
using namespace HD::CataViewDistance;
int main() {
 constexpr uint64_t memory=8*OneGiB;
 const float custom = 1250;
 assert(CataFarClip(177,4,custom,memory,false)==MinimumFar);
 assert(CataFarClip(350,0,custom,memory,false)==185);
 assert(CataFarClip(350,4,custom,memory,false)==1250);
 assert(CataFarClip(350,2,0,memory,false)==727);
 assert(CataFarClip(507,4,custom,memory,true)==RestrictedFar);
 assert(CataFarClip(507,0,custom,OneGiB,true)==185);
 assert(CataFarClip(350,4,1500,memory,false)==1500);
 const auto oldFar=ClampFar(custom,memory,false,ExtendedFar);
 const auto low=CataFarClip(177,4,custom,memory,false);
 const auto oldBudget=EstimatePools(oldFar,24),lowBudget=EstimatePools(low,24);
 assert(oldBudget.chunks>lowBudget.chunks && lowBudget.chunks>0);
 std::printf("Stock Low effective far %.2f -> %.2f; HD horizon %.2f -> %.2f; estimated terrain pool chunks %u -> %u\n",oldFar,low,oldFar*4,low*4,oldBudget.chunks,lowBudget.chunks);
}
