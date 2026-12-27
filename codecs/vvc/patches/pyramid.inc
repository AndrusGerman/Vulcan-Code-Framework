// Reference and current pictures enter the same VVenC hierarchical search.
static bool makePyramid(const PelStorage& source, PelStorage& half, PelStorage& quarter,
                        PelStorage& eighth,bool extra,int padding){
  auto y=source.Y();
  unsigned w=y.width,h=y.height;
  if(!::filters::pyramidLimit||!w||!h||w%16||h%16||uint64_t(w)*h>12000000||
     ::filters::pyramidJobs.fetch_add(1)>=::filters::pyramidLimit)return false;
  static std::mutex guard;
  std::lock_guard<std::mutex> lk(guard);
  const int16_t* results=nullptr;
  try{
    static motionvk::Engine device;
    auto* dst=static_cast<int16_t*>(device.input.ptr);
    for(unsigned r=0;r<h;r++)std::memcpy(dst+r*w,y.buf+r*y.stride,w*2);
    trace::Vulkan cost;
    device.dispatch(w/16,h/16,1,{w,h,1,0},cost);
    ++device.calls;device.blocks+=w*h/256;device.ms+=cost.submitWait;
    results=static_cast<const int16_t*>(device.output.ptr);
  }catch(const std::exception& e){
    ++::filters::pyramidFailures;
    std::fprintf(stderr,"Pyramid: %s\n",e.what());return false;
  }
  const PelStorage* prev=&source;
  for(PelStorage* next:{&half,&quarter,&eighth}){
    if(next==&eighth&&!extra)break;
    w/=2;h/=2;
    next->create(CHROMA_400,Area(0,0,w,h),0,padding);
    auto d=next->Y();
    if(::filters::audit){
      auto p=prev->Y();
      g_pelBufOP.downsample2x2(p.buf,p.stride,d.buf,d.stride,w,h);
      for(unsigned j=0;j<h;j++)if(std::memcmp(d.buf+j*d.stride,results+j*w,2*w))++::filters::pyramidFailures;
      ::filters::pyramidChecks+=w*h;
    }
    for(unsigned j=0;j<h;j++)std::memcpy(d.buf+j*d.stride,results+j*w,2*w);
    next->extendBorderPel(padding,padding);
    ::filters::pyramidValues+=w*h;results+=w*h;prev=next;
  }
  return true;
}
