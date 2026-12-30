#include "../app/source/settings_document.hpp"
#include <cassert>
int main(){
 using namespace ntream::settings;
 assert(!validSettings("{bad}"));
 assert(!validSettings("{}"));
 assert(validSettings(R"({"theme":"dark","parallelDownloads":2})"));
 assert(!validSettings(R"({"theme":"light","parallelDownloads":"4"})"));
}