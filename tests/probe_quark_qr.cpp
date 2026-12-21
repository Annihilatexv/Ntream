#include <ntream/cloud_auth.hpp>
#include <ntream/http.hpp>
#include <atomic>
#include <iostream>
int main() {
    if(!ntream::initializeHttp()){std::cout<<"QR endpoint probe: HTTP initialization failed\n";return 1;}
    std::atomic<bool> cancel{false};
    bool received=false;
    // Request one QR challenge, immediately cancel before polling. No real account, no QR/URL output.
    const auto result=ntream::quarkQrLogin(cancel,[&](const std::string& url){
        received=!url.empty();cancel.store(true);
    });
    ntream::shutdownHttp();
    if(received){std::cout<<"QR endpoint probe: service challenge received; cancelled before phone authorization\n";return 0;}
    std::cout<<"QR endpoint probe: no usable challenge ("<<result.error<<")\n";return 1;
}
