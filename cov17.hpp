// Injected into the non-weighted 4x4 ALF statistics loop.
      auto& covMeter=::filters::meters[::filters::Cov17];
      if(covMeter.limit && covMeter.issued.load(std::memory_order_relaxed)<covMeter.limit){
        ::filters::Probe probe;
        if(probe.take(covMeter)){
          const int w=shape.numCoeff,n=w*numBins+1;
          std::vector<int16_t> rows(n*16);
          for(int b=0;b<numBins;b++)for(int k=0;k<w;k++)
            std::memcpy(rows.data()+16*(b*w+k),&GET_ALF_COVAR(ELocal,b,k,0),32);
          std::memcpy(rows.data()+16*(n-1),yLocal,32);
          std::vector<int> matrix(n*n);
          bool used=::filters::run(::filters::Cov17,rows,w,numBins,1,matrix);
          probe.finish();
          if(used){
            if(probe.compare())for(int i=0;i<n;i++)for(int l=0;l<n;l++){
              int sum=0;
              for(int t=0;t<16;t++)sum+=rows[i*16+t]*rows[l*16+t];
              covMeter.check(matrix[i*n+l],sum);
            }
            auto& acc=alfCovariance[classIdx];
            for(int b=0;b<numBins;b++)for(int k=0;k<w;k++){
              const int row=(b*w+k)*n;
              for(int c=0;c<numBins;c++)for(int l=k;l<w;l++)
                acc.E[b][c][k][l]+=matrix[row+c*w+l];
              acc.y[b][k]+=matrix[row+n-1];
            }
            acc.pixAcc+=matrix.back();
            acc.all0=false;
            continue;
          }
        }
      }
