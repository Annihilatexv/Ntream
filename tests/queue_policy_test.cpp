#include "../app/source/queue_policy.hpp"
#include <cassert>
int main(){
 using namespace queue_policy;
 assert(fits(4,4)); assert(!fits(5,4)); assert(fits(1,-1));
 assert(park(true,false,false)); assert(!park(true,true,false)); assert(!park(true,false,true));
 assert(restorePaused("paused")); assert(!restorePaused("waiting"));
}
