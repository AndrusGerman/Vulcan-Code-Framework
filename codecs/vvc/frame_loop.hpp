#pragma once
// Keep the frame endpoint on exactly the same initialized VVC toolchain as
// file conversion. One reply for every input or flush request, in coding order.
inline void serveFrames(vkcf::Port& port,Encoder& enc,bool gpu){
    auto& m=*port.channel;
    const auto c=m.config;
    auto& u=*enc.au;
    bool done=false;
    int64_t fed=0,emitted=0;
    auto reply=[&]{
        require(u.payloadUsedSize>=0 && uint32_t(u.payloadUsedSize)<=vkcf::capacity(c),"Packet capacity");
        m.bytes=u.payloadUsedSize;
        if(m.bytes)memcpy(m.pixels(),u.payload,m.bytes);
        m.pts=u.cts;m.dts=u.dts;m.key=u.rap;m.done=done;
        m.status=0;port.reply(&port);
    };
    reply();
    while(port.wait(&port)){
        if(m.action==vkcf::Stop)break;
        require(!done,"Already drained");
        vvencYUVBuffer mapped=*enc.buf;
        vvencYUVBuffer* pic=nullptr;
        if(m.action==vkcf::InputFrame){
            // The caller cannot overwrite the shared input until the reply.
            // VVenC consumes the planes inside vvenc_encode.
            pic=&mapped;
            auto src=reinterpret_cast<int16_t*>(m.pixels());
            for(auto& plane:pic->planes){
                plane.ptr=src;plane.stride=plane.width;
                src+=size_t(plane.width)*plane.height;
            }
            pic->sequenceNumber=fed;pic->cts=fed++;pic->ctsValid=true;
            if(multi13::rapid){
                auto& p=pic->planes[0];
                multi13::ahead(int(fed-1),{p.ptr,p.stride,p.width,p.height});
            }
        }else{
            require(m.action==vkcf::Drain&&fed>0,"Frame action");
            slot28::draining=true;
        }
        do {
            u.payloadUsedSize=0;
            enc.verify(vvenc_encode(enc.handle,pic,&u,&done));
        }while(!pic&&!done&&!u.payloadUsedSize);
        if(u.payloadUsedSize){
            require(u.ctsValid&&u.dtsValid,"Missing packet times");++emitted;
        }
        if(done){
            if(mctf23::overlap)mctf23::drain();
            require(fed==emitted,"Frame count");
            require(!gpu||(!diag28::errors&&!diag28::faults&&diag28::owners==1),"Vulkan worker");
        }
        reply();
    }
}
