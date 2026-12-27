// Standalone cache regression test. Build from the MSVC x64 developer shell.
#include "rd30.hpp"
#include <array>
#include <cstdio>
#include <stdexcept>
#include <vector>
struct Plane {const int16_t* buf;int stride;};
static void require30(bool ok){if(!ok)throw std::runtime_error("RD30 cache regression");}
int main(){
    auto& s=rd30::scratch;
    unsigned checks=0;
    // Deliberately unequal, unaligned pitches. Use both 10-bit extremes.
    for(int frame=0;frame<5;++frame){
        s.begin(frame);
        for(int pass=0;pass<2;pass++)for(int list=0;list<2;list++){
            std::vector<int16_t> pixels[3];
            int pitches[]={141,79,77};
            for(int c=0;c<3;c++){
                pixels[c].resize(pitches[c]*128+1);
                int i=0;
                for(auto& x:pixels[c]){
                    x=frame==0?(list?-1023:1023):int((i*97+frame*67+list*31+c*23)%2047)-1023;
                    ++i;
                }
            }
            for(int n:{64,32,16,32,64})for(int y=0;y<128;y+=n)for(int x=0;x<128;x+=n){
                Plane p[3];
                for(int c=0;c<3;c++){
                    const int div=c?2:1;
                    p[c]={pixels[c].data()+1+(y/div)*pitches[c]+x/div,pitches[c]};
                }
                uint64_t sums[3]{};
                rd30::distortion(list,x,y,n,n,p,sums);
                for(int c=0;c<3;c++){
                    const int side=c?n/2:n;
                    uint64_t expected=0;
                    for(int j=0;j<side;j++)for(int i=0;i<side;i++){
                        int d=p[c].buf[j*p[c].stride+i];expected+=d*d;
                    }
                    require30(sums[c]==expected);++checks;
                }
            }
        }
        require30(s.misses==128&&s.cross>0&&s.hits>s.cross);
        s.flush();
    }
    rd30::reset(true,true);
    rd30::Wait timer;
    timer.block(0);timer.block(0);timer.block(3);timer.begin();timer.end();
    timer.begin();timer.end();
    require30(rd30::ctus==2&&rd30::stalled==1&&rd30::polls[0]==2&&rd30::polls[3]==1&&rd30::changes==1);
    std::printf("RD30 OK: %u component sums, two lists, five epochs and dependency transitions\n",checks);
}
