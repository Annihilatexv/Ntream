#include "../app/source/queue_policy.hpp"
#include <cassert>
#include "../app/source/library_status.hpp"
int main(){
 assert(library_status::baseId("0100123456789000")==0x0100123456789000ULL);
 assert(!library_status::baseId("0100123456789800"));
 assert(!library_status::baseId("slug"));
 assert(library_status::revision("v65536")==65536);
 assert(!library_status::revision("v1.2"));
 assert(!library_status::revision("20261231"));
 using library_status::VersionNumber;
 assert(VersionNumber("0.10.0").parts>VersionNumber("0.9.99").parts);
 assert(!VersionNumber("1.0.").valid);
 assert(!VersionNumber("1.0.1-beta").valid);
 using namespace queue_policy;
 assert(groupResume(true,false,false));
 assert(!groupResume(false,false,false));
 assert(!groupResume(true,true,false));
 assert(!groupResume(true,false,true));
 InstallSummary result;
 result.add(true);result.add(false);result.add(false);
 assert(result.accepted==1 && result.skipped==2);
 assert(fits(4,4)); assert(!fits(5,4)); assert(fits(1,-1));
 assert(park(true,false,false)); assert(!park(true,true,false)); assert(!park(true,false,true));
 assert(restorePaused("paused")); assert(!restorePaused("waiting"));
}
