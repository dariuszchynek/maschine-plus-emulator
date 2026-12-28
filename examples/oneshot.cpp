#include "../sdk/Sampler.hpp"
#include <cstdio>
// Offline single hit, native float mono at 48 kHz on stdout.
int main() {
    mpe::Sampler bank;
    bank.defaults();
    bank.hit(0,3200);
    for (int i=0;i<12000;++i) {
        float sample=bank.next();
        if(std::fwrite(&sample,sizeof sample,1,stdout)!=1) return 1;
    }
}
