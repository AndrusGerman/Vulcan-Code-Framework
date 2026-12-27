// Collect all eligible 4x4 blocks of this area before submitting.
// VVenC consumes these statistics only after getPreBlkStats returns.
  auto& covMeter=::filters::meters[::filters::Cov17];
  ::filters::Probe probe17;
  const bool collect17=covMeter.limit &&
    covMeter.issued.load(std::memory_order_relaxed)<covMeter.limit && probe17.take(covMeter);
  const int width17=shape.numCoeff,n17=width17*numBins+1;
  std::vector<int16_t> rows17;
  std::vector<int> classes17;
  if(collect17){
    int count=((areaDst.width+3)/4)*((areaDst.height+3)/4);
    classes17.reserve(count);
    rows17.reserve(count*16*n17);
  }
  auto flush17=[&](){
    if(classes17.empty())return;
    int w=width17,n=n17;
    std::vector<int> result(classes17.size()*n*n);
    bool ok=::filters::run(::filters::Cov17,rows17,w,numBins,unsigned(classes17.size()),result);
    probe17.finish();
    for(size_t bIdx=0;bIdx<classes17.size();bIdx++){
      auto* matrix=result.data()+bIdx*n*n;
      if(!ok||probe17.compare()){
        auto* rows=rows17.data()+bIdx*n*16;
        for(int i=0;i<n;i++)for(int l=0;l<n;l++){
          int sum=0;
          for(int t=0;t<16;t++)sum+=rows[i*16+t]*rows[l*16+t];
          if(ok)covMeter.check(matrix[i*n+l],sum);
          else matrix[i*n+l]=sum;
        }
      }
      // Accumulate in original traversal order to retain rounding behavior.
      auto& acc=alfCovariance[classes17[bIdx]];
      for(int b=0;b<numBins;b++)for(int k=0;k<w;k++){
        const int row=(b*w+k)*n;
        for(int c=0;c<numBins;c++)for(int l=k;l<w;l++)
          acc.E[b][c][k][l]+=matrix[row+c*w+l];
        acc.y[b][k]+=matrix[row+n-1];
      }
      acc.pixAcc+=matrix[n*n-1];
      acc.all0=false;
    }
    rows17.clear();
    classes17.clear();
  };
