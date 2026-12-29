param([string]$AV2)
$p="$AV2/Source/Lib/Codec/enc_dec_process.c"
Update-Source $p '       p->is_highest_layer || !p->temporal_layer_index || (side!=128 && side!=256) ||' @'
       p->is_highest_layer || (side!=128 && side!=256) ||
'@
Update-Source $p '    unsigned mode=vkcf_seed_policy(p->scs->static_config.vkcf_session);
    if(!mode || (mode<=2 && p->temporal_layer_index<2))return false;
    seed->policy=mode;
    const uint32_t* words=p->vkcf_map+11*tiles;' @'
    const unsigned root=vkcf_root_policy(p->scs->static_config.vkcf_session);
    const unsigned mode=root?root:vkcf_seed_policy(p->scs->static_config.vkcf_session);
    if(!mode || (!root && (!p->temporal_layer_index || (mode<=2 && p->temporal_layer_index<2))))return false;
    if(root && cells<=15*tiles+((pitch+7)/8)*((height+7)/8))return false;
    seed->policy=mode;
    const uint32_t* words=p->vkcf_map+(root?15:11)*tiles;
'@
Update-Source $p '    if(difficult>(mode>=3 && p->temporal_layer_index>=2?side/128:0u))return false;' @'
    const unsigned limit=root?(mode<=2?0u:mode<=4?(side/128)*(side/128):16u):
                              (mode>=3 && p->temporal_layer_index>=2?side/128:0u);
    if(difficult>limit)return false;
'@
