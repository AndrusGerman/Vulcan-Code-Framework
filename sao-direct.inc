  // All five classes share the same CTU snapshot. Only copy available halo
  // samples. Right and bottom neighbours are inside the skipped margins.
  ::filters::Probe allProbe;
  auto& meter=::filters::meters[::filters::SaoAll];
  std::vector<int> gpuStats;
  if((!::filters::flow||::filters::capture)&&channelBitDepth==10&&width>=8&&height>=8&&width<=128&&height<=128&&allProbe.take(meter)){
    const int sx=isLeftAvail?0:1,sy=isAboveAvail?0:1;
    const int bx=width-(isRightAvail?skipLinesR:0),by=height-(isBelowAvail?skipLinesB:0);
    const int ex=isRightAvail?bx:width-1,ey=isBelowAvail?by:height-1;
    int bounds[]={sx,sy,bx,by,ex,ey,isAboveLeftAvail?0:1,isAboveAvail?ex:1,
                  isAboveAvail?sx:ex,(!isRightAvail&&isAboveRightAvail)?width:ex};
    std::vector<int16_t> input(bounds,bounds+10);
    const int pitch=width+2;
    input.resize(10+(height+1)*pitch);
    auto* halo=input.data()+10+pitch+1;
    for(int y=0;y<height;++y){
      auto row=srcBlk+y*srcStride;
      std::memcpy(halo+y*pitch,row,width*sizeof(Pel));
      if(isLeftAvail)halo[y*pitch-1]=row[-1];
    }
    if(isAboveAvail)std::memcpy(halo-pitch,srcBlk-srcStride,width*sizeof(Pel));
    if(isAboveLeftAvail)halo[-pitch-1]=srcBlk[-srcStride-1];
    if(!isRightAvail&&isAboveRightAvail)halo[width-pitch]=srcBlk[width-srcStride];
    ::filters::pack(input,orgBlk,orgStride,width,height);
    if(::filters::capture){
      ::filters::capture->items.push_back({std::move(input),std::vector<int>(104),unsigned(width),unsigned(height),unsigned(compIdx)});
      if(!::filters::audit)return;
    }else{
    gpuStats.resize(104);
    if(!::filters::run(::filters::SaoAll,input,width,height,1,gpuStats))gpuStats.clear();
    allProbe.finish();
    }
  }
  auto consumeStats=[&]{
    for(int mode=0;mode<5;mode++){
      const int type=mode==0?SAO_TYPE_EO_0:mode==1?SAO_TYPE_EO_90:mode==2?SAO_TYPE_EO_135:mode==3?SAO_TYPE_EO_45:SAO_TYPE_BO;
      auto& s=statsDataTypes[type];
      if(!allProbe.compare())s.reset();
      for(int k=0;k<(mode==4?32:5);k++){
        int index=mode*5+k;
        if(allProbe.compare()){
          meter.check(gpuStats[index],int(s.count[k]));
          meter.check(gpuStats[52+index],int(s.diff[k]));
        }
        s.count[k]=gpuStats[index];s.diff[k]=gpuStats[52+index];
      }
    }
  };
  if(!gpuStats.empty()&&!allProbe.compare()){consumeStats();return;}
