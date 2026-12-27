# Apply after RD26. Only use pixel payloads on validated zero-residual predictions.
$path='EncoderLib/InterSearch.cpp'
$code=Read-ReconSource $path
$code=Set-HotHook $code '    if(::multi13::policy26==4 && !bBi' '    if(::multi13::policy26>=4 && !bBi'
$code=Set-HotHook $code '  bool cached19=false,skip19=false;' @'
  bool cached19=false,skip19=false;
  const uint32_t* pixels27=nullptr;
  auto restore27=[&](){
    if(!cached19||!luma||!chroma||numValidComponents!=3)return false;
    if(::recon19::compact29){
      // The caller reached a zero-residual branch and already has the exact
      // predictor. Let VVenC copy it once, without a second PCIe payload.
      ++::recon19::local29;
      return false;
    }
    if(!pixels27)return false;
    auto* src=reinterpret_cast<const unsigned char*>(pixels27);
    for(int c=0;c<3;c++){
      const auto dst=cs.getRecoBuf(ComponentID(c));
      const auto pred=cs.getPredBuf(ComponentID(c));
      const unsigned n=c?8:16;
      if(dst.width!=n||dst.height!=n||pred.width!=n||pred.height!=n)return false;
      if(::recon19::audit)for(unsigned y=0;y<n;y++)
        if(std::memcmp(pred.buf+y*pred.stride,src+2*n*y,2*n)){
          ++::recon19::stats.errors;return false;
        }
      src+=2*n*n;
    }
    src=reinterpret_cast<const unsigned char*>(pixels27);
    for(int c=0;c<3;c++){
      auto dst=cs.getRecoBuf(ComponentID(c));
      for(unsigned y=0;y<dst.height;y++,src+=2*dst.width)
        std::memcpy(dst.buf+y*dst.stride,src,2*dst.width);
    }
    ++::recon19::material27;
    return true;
  };
'@
$code=Set-HotHook $code 'identity22,dx20,dy20,&coded20);' 'identity22,dx20,dy20,&coded20,&pixels27);'
$code=Set-HotHook $code '        // Optional approximation: only allow a regular merge on upper layers' @'
        // Exact YUV match on the real motion-compensated reference. No coded
        // residual can improve zero distortion. Keep CABAC and merge costs live.
        if(::recon19::rd27 && !::recon19::uhd27 && cached19 && !skipResidual && cu.mergeFlag &&
           !cu.mmvdMergeFlag && cu.mergeType==MRG_TYPE_DEFAULT_N && luma && chroma &&
           numValidComponents==3 && !(sums[0]|sums[1]|sums[2])){
          skip19=true;++::recon19::exact27;
        }
        // Optional approximation: only allow a regular merge on upper layers
'@
$code=Set-HotHook $code 'if(cached19 && ::recon19::fast && cu.Y().y' 'if(!skip19 && cached19 && ::recon19::fast && cu.Y().y'
$code=Set-HotHook $code '    else cs.getRecoBuf().copyFrom(cs.getPredBuf() );' '    else if(!restore27())cs.getRecoBuf().copyFrom(cs.getPredBuf() );'
$code=Set-HotHook $code '    cs.getRecoBuf().copyFrom( cs.getPredBuf(), luma, chroma );' '    if(!restore27())cs.getRecoBuf().copyFrom( cs.getPredBuf(), luma, chroma );'
Write-ReconSource $path $code
$path='EncoderLib/EncCu.cpp'
$code=Read-ReconSource $path
$code=Set-HotHook $code '            if(::recon19::v21){' @'
            if(::recon19::rd27 && !advice && (prune||reuseMerge||leaf19) &&
               (slice.TLayer<5 || cu->rootCbf || fieldArea.width>32)){
              ++::recon19::protected27;
              leaf19=prune=reuseMerge=false;
            }
            if(::recon19::v21){
'@
Write-ReconSource $path $code
