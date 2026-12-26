#pragma once
#include <algorithm>
#include <cstdint>
#include <vector>
namespace field {
// A dense quadtree per picture. Level zero stores 8x8 leaves.
// A split flag describes the recommended tree, never a VVC syntax decision.
struct Partition {
    struct Node {unsigned char detail,split;};
    struct Level {unsigned cols,rows;std::vector<Node> nodes;} level[5];
    int poc;
    unsigned width,height;
    uint64_t branches=0,nodes=0;
    Partition(int id,unsigned w,unsigned h,const int16_t* plane,ptrdiff_t pitch):poc(id),width(w),height(h){
        unsigned cols=(w+7)/8,rows=(h+7)/8;
        for(unsigned k=0;k<5;k++){
            auto& l=level[k];l.cols=cols;l.rows=rows;
            l.nodes.resize(size_t(cols)*rows);nodes+=l.nodes.size();
            for(unsigned y=0;y<rows;y++)for(unsigned x=0;x<cols;x++){
                unsigned peak=0,low=255;
                if(!k){
                    if(x*8+8>w||y*8+8>h)peak=255;
                    else{
                        auto p=plane+pitch*(8*y+1)+8*x+1;
                        int a=p[0],b=p[5],c=p[5*pitch],d=p[5*pitch+5];
                        peak=std::min(255,std::max({a,b,c,d})-std::min({a,b,c,d}));
                    }
                }else{
                    auto& child=level[k-1];
                    for(unsigned j=2*y;j<std::min(child.rows,2*y+2);j++)
                        for(unsigned i=2*x;i<std::min(child.cols,2*x+2);i++){
                            unsigned v=child.nodes[j*child.cols+i].detail;
                            peak=std::max(peak,v);low=std::min(low,v);
                        }
                }
                bool branch=k&&(peak>48||peak-low>28);
                branches+=branch;
                l.nodes[y*cols+x]={uint8_t(peak),uint8_t(branch)};
            }
            cols=(cols+1)/2;rows=(rows+1)/2;
        }
    }
    bool split(unsigned x,unsigned y,unsigned size)const{
        unsigned k=0;
        while(k<4&&(8u<<k)<size)++k;
        auto& l=level[k];
        return size!=(8u<<k)||x%size||y%size||x>=width||y>=height||
            l.nodes[(y/size)*l.cols+x/size].split;
    }
};
}
