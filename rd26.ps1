# Source-pair analysis can only prioritize trials. VVenC computes final syntax and reconstruction.
$cu26=Resolve-Path 'src/source/Lib/EncoderLib/EncCu.cpp'
$c26=[IO.File]::ReadAllText($cu26).Replace("`r","")
$c26=Set-HotHook $c26 '    if(hint>=2){limit16=hint>=3?2u:3u;}' @'
    if(hint>=2){limit16=hint>=3?2u:3u;}
    if(::multi13::policy26>=2 && pu.slice->TLayer>=4 && hint>=5 &&
       pu.lwidth()>=16 && pu.lheight()>=16 && !pu.slice->isIRAP()){
      // Require a good first prediction in addition to the source-pair hint.
      limit16=1;
    }
'@
$c26=Set-HotHook $c26 '    if(uiMergeCand>=limit16 && m_mergeItemList.size()>0 && !pu.cs->sps->CIIP && !pu.cs->sps->MMVD){' @'
    if(limit16==1 && uiMergeCand==1 && m_mergeItemList.size()>0){
      const double threshold26=double(pu.lwidth()*pu.lheight())*(::multi13::policy26==3?6.0:2.5);
      if(m_mergeItemList.getMergeItemInList(0)->cost>threshold26)limit16=2;
      else if(!pu.cs->sps->CIIP&&!pu.cs->sps->MMVD)++::multi13::merge26;
    }
    if(uiMergeCand>=limit16 && m_mergeItemList.size()>0 && !pu.cs->sps->CIIP && !pu.cs->sps->MMVD){
'@
$c26=Set-HotHook $c26 '      if(stopCand>1){stopCand=1;++::multi13::singleRD;}' @'
      if(stopCand>1){stopCand=1;++::multi13::singleRD;}
      if(::multi13::policy26>=2 && hint>=5 && slice.TLayer>=4 && !slice.isIRAP() &&
         size.width>=16 && size.height>=16 && item->cost<=double(size.area())*(::multi13::policy26==3?4.0:1.75)){
        beginPass16=1;++::multi13::skip26;
      }
'@
$c26=Set-HotHook $c26 '            if(::recon19::v21){' @'
            if(::multi13::policy26>=2 && advice>=5 && !cuECtx.qtEnforced &&
               !slice.isIRAP() && !cu->ciip && !cu->geo && !cu->affine &&
               fieldArea.width>=16 && fieldArea.height>=16 && !cu->rootCbf &&
               slice.TLayer>=(::multi13::policy26==3?2:3) && qp>=22 && qp<=44){
              const double norm26=bestCS->cost/double(uint64_t(1)<<SCALE_BITS);
              if(norm26<6.0+fieldArea.area()*(::multi13::policy26==3?0.18:0.09)){
                if(!leaf19)++::multi13::leaf26;
                leaf19=true;reuseMerge=true;
              }
            }
            if(::recon19::v21){
'@
[IO.File]::WriteAllText($cu26,$c26)
$is26=Resolve-Path 'src/source/Lib/EncoderLib/InterSearch.cpp'
$c26=[IO.File]::ReadAllText($is26).Replace("`r","")
$c26=Set-HotHook $c26 '      }else if(::multi13::balance==1 || error>=(::multi13::balance==3?7u:4u) ||' @'
      }else if(::multi13::policy26>=2 && level16>=5 && cu.slice->TLayer>=3 &&
               error<(::multi13::policy26==3?12u:7u)){
        if(error>=4)++::multi13::search26;
      }else if(::multi13::balance==1 || error>=(::multi13::balance==3?7u:4u) ||
'@
$c26=Set-HotHook $c26 '    if ( m_pcEncCfg->m_fastSubPel != 2 )' @'
    bool integer26=false;
    if(::multi13::policy26==4 && !bBi && cu.slice->TLayer>=3 && !cu.slice->isIRAP() &&
       cu.lwidth()>=16 && cu.lheight()>=16 && ruiCost<Distortion(cu.lwidth()*cu.lheight())*8){
      const auto loc=cu.lumaPos();
      int mx26=0,my26=0;
      const unsigned tag=::multi13::action(cu.slice->poc,loc.x,loc.y,cu.lwidth(),cu.lheight(),&mx26,&my26);
      const int distance=cu.slice->poc-cu.slice->getRefPic(refPicList,iRefIdxPred)->poc;
      // Only skip the fractional search for a winning integer prediction
      // corroborated by the actual reference's best integer vector.
      integer26=tag==7 && std::abs(distance)<=4 &&
        rcMv.hor==mx26*distance && rcMv.ver==my26*distance;
      if(integer26){
        cMvHalf.set(0,0);cMvQter.set(0,0);
        ++::multi13::integer26;
      }
    }
    if ( !integer26 && m_pcEncCfg->m_fastSubPel != 2 )
'@
[IO.File]::WriteAllText($is26,$c26)
