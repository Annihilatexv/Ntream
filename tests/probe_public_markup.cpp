// Observational check: only public document HTTP and markup counts.
// No share URL, image URL, QR payload, response body, or credential is printed.
#include <ntream/http.hpp>
#include <ntream/search.hpp>
#include <iostream>
int main() {
    if(!ntream::initializeHttp()) {std::cout<<"PUBLIC PROBE HTTP initialization failed\n";return 0;}
    const char* pages[]={"https://www.gamer520.com/152754.html","https://www.gamer520.com/7379.html"};
    for(int i=0;i<2;++i) {
        const auto response=ntream::httpsGet(pages[i],{},4*1024*1024,false);
        std::cout<<"PUBLIC PROBE P"<<i+1<<" HTTP "<<response.status<<" "<<response.mediaKind
                 <<" "<<response.body.size()<<" bytes\n";
        if(!response.ok()) {std::cout<<"PUBLIC PROBE transport: "<<response.error<<"\n";continue;}
        try {
            ntream::GameListing listing;listing.sourceId="gamer520";listing.pageUrl=pages[i];
            const auto detail=ntream::parseSiteDetail(listing,response.body);
            std::cout<<detail.resourceDiagnostics<<"\n";
            if(!detail.resourceStatus.empty()) std::cout<<detail.resourceStatus<<"\n";
        } catch (...) {std::cout<<"PUBLIC PROBE parse exception\n";}
    }
    ntream::shutdownHttp();
}
