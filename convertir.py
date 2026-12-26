"""Conversor H.266 de prueba para archivos MKV de frecuencia constante."""
import argparse, hashlib, json, os, re, shutil, subprocess, tempfile, time
from fractions import Fraction
from pathlib import Path
from pack import av, vpack

ROOT = Path(__file__).resolve().parent
FF = Path(os.environ.get("FFMPEG_BIN",r"C:\Users\ASUS\Documents\Codex\2026-12-10\https-github-com-deepbeepmeep-wangp-https\work\WanGP\ffmpeg_bins"))
ENC = ROOT / "bin/vvenc-vk.exe"

def tool(name):
    local = FF / (name+".exe")
    if local.is_file():
        return str(local)
    return shutil.which(name) or name

def probe(path):
    data = subprocess.check_output([tool("ffprobe"),"-v","error","-show_streams",
        "-show_format","-of","json",str(path)])
    return json.loads(data)

def color(video):
    trc = video.get("color_transfer")
    if trc == "smpte2084":
        if video.get("color_space") != "bt2020nc":
            raise ValueError("Se requiere PQ con matriz BT.2020 no constante.")
        args = ["--hdr","hdr10_2020"]
        for info in video.get("side_data_list",[]):
            if info.get("side_data_type") == "Mastering display metadata":
                fields = "green_x green_y blue_x blue_y red_x red_y white_point_x white_point_y max_luminance min_luminance".split()
                vals = [str(round(Fraction(info[f])*(50000 if i<8 else 10000))) for i,f in enumerate(fields)]
                args += ["--additional","MasteringDisplayColourVolume="+",".join(vals)]
        return args
    if trc in (None,"bt709","unknown"):
        return ["--hdr","off"]
    raise ValueError("Se admite SDR o HDR10 PQ.")

def encode(args, video, folder, mode, tb, frames):
    width,height = video["width"],video["height"]
    raw,log = folder/(mode+".266"),folder/(mode+".log")
    dec = [tool("ffmpeg"),"-hide_banner","-nostdin","-v","error"]
    if args.nvdec:
        dec += ["-hwaccel","cuda"]
    dec += ["-ss",str(args.inicio),"-i",args.entrada,"-map","0:v:0",
            "-frames:v",str(frames),"-fps_mode","passthrough","-pix_fmt","yuv420p10le","-f","rawvideo","pipe:1"]
    rate = ["-q","30"] if args.modo=="comparar" else ["--bitrate",str((args.kbps or 4700)*1000),"--passes","1"]
    cmd = [ENC,"-i","-","-s",f"{width}x{height}","-c","yuv420_10","--fps",f"{tb.denominator}/{tb.numerator}",
           "--preset",args.preset,"-t",str(args.hilos),*rate,
           "-ip","120","-v","5","-f",str(frames),"-o",raw,*color(video)]
    env = os.environ.copy()
    env.pop("VVC_MOTION_VK", None)
    if mode=="vulkan":
        env["VVC_MOTION_VK"]="1"
    print(f"{mode} | {width}x{height} | {frames} fotogramas",flush=True)
    start=time.perf_counter()
    with log.open("wb") as stream, subprocess.Popen(dec,stdout=subprocess.PIPE,stderr=stream) as decoder:
        try:
            result=subprocess.run(cmd,env=env,stdin=decoder.stdout,stdout=stream,stderr=stream)
        finally:
            decoder.stdout.close()
        rc=decoder.wait()
    wall=time.perf_counter()-start
    text=log.read_text(errors="replace")
    if rc or result.returncode or "CPU fallback" in text:
        raise RuntimeError(text[-1800:])
    if len(re.findall(r"POC\s+\d+ TId:",text))!=frames:
        raise ValueError("La cuenta no coincide. Comprueba la duración y la frecuencia fija del video.")
    with raw.open("rb") as f:
        digest=hashlib.file_digest(f,"sha256").hexdigest()
    stats={"modo":mode,"fotogramas":frames,"segundos":round(wall,3),"fps":round(frames/wall,3),
           "bytes_video":raw.stat().st_size,"sha256":digest,
           "vulkan":[line for line in text.splitlines() if line.startswith("[motion-vk]")]}
    if mode=="vulkan" and not stats["vulkan"]:
        raise RuntimeError("VVenC no activó la etapa de búsqueda. Prueba más fotogramas o el modo cpu.")
    print(json.dumps(stats,ensure_ascii=False,indent=2))
    return stats,(raw,log,frames)

def main():
    p=argparse.ArgumentParser(description=__doc__)
    p.add_argument("entrada",type=Path)
    p.add_argument("salida",type=Path)
    p.add_argument("--modo",choices=["cpu","vulkan","comparar"],default="comparar")
    p.add_argument("--inicio",type=float,default=0)
    p.add_argument("--segundos",type=float,default=4,help="0 para el resto de la película")
    p.add_argument("--kbps",type=int,help="Objetivo en modo cpu o vulkan, por defecto 4700. Comparar usa QP 30.")
    p.add_argument("--hilos",type=int,default=16)
    p.add_argument("--preset",choices=["faster","fast","medium","slow"],default="faster")
    p.add_argument("--nvdec",action="store_true",help="Decodificar la entrada mediante NVIDIA")
    args=p.parse_args()
    dest=args.salida.resolve()
    report=dest.with_suffix(".json")
    if dest.exists() or report.exists() or dest.suffix.lower()!=".mkv":
        p.error("Usa un nombre MKV nuevo, sin archivo JSON previo.")
    if args.modo=="comparar" and args.kbps is not None:
        p.error("Comparar usa QP 30 fijo. Elige cpu o vulkan para usar --kbps.")
    if min(args.inicio,args.segundos)<0 or args.hilos<1 or (args.kbps is not None and args.kbps<1):
        p.error("Parámetros fuera de rango")
    info=probe(args.entrada)
    video=next(s for s in info["streams"] if s["codec_type"]=="video")
    tb=1/Fraction(video["avg_frame_rate"])
    if tb!=1/Fraction(video["r_frame_rate"]):
        p.error("Solo se admite una tasa de fotogramas constante.")
    tracks=[s for s in info["streams"] if s["codec_type"] in ("audio","subtitle")]
    if any(s["codec_name"]=="mov_text" for s in tracks):
        p.error("Convierte los subtítulos mov_text a SRT antes de usar este prototipo.")
    if args.segundos:
        frames=round(args.segundos/float(tb))
    else:
        data=subprocess.check_output([tool("ffprobe"),"-v","error","-select_streams","v:0","-count_packets",
            "-show_entries","stream=nb_read_packets","-of","csv=p=0",args.entrada])
        frames=int(data.strip())-round(args.inicio/float(tb))
    if frames<1:
        p.error("Tramo vacío")
    dest.parent.mkdir(parents=True,exist_ok=True)
    with tempfile.TemporaryDirectory(dir=dest.parent) as directory:
        temp=Path(directory)
        modes=["cpu","vulkan"] if args.modo=="comparar" else [args.modo]
        results=[]
        for mode in modes:
            stats,files=encode(args,video,temp,mode,tb,frames)
            results.append(stats)
        if len(results)==2 and results[0]["sha256"]!=results[1]["sha256"]:
            raise RuntimeError("Los videos difieren. No se publicará una comparación no validada.")
        side=None
        if tracks:
            side=temp/"pistas.mka"
            seek=["-ss",str(args.inicio)] if args.inicio else []
            duration=["-t",str(float(frames*tb))] if args.segundos else []
            subprocess.run([tool("ffmpeg"),"-v","error","-nostdin",*seek,*duration,"-i",args.entrada,
                            "-ss","0",*duration,"-map","0:a?","-map","0:s?","-c","copy",side],check=True)
        target=temp/"salida.mkv"
        vpack([files],target,side,tb)
        with av.open(str(target)) as mux:
            stamps=sorted(pkt.pts for pkt in mux.demux(video=0) if pkt.size)
            if len(stamps)!=frames or any(abs(t-1000*i*float(tb))>1 for i,t in enumerate(stamps)):
                raise ValueError("Error de marcas de tiempo")
        streams=probe(target)["streams"]
        if len(streams)!=len(tracks)+1 or streams[0]["codec_name"]!="vvc":
            raise ValueError("Faltan pistas en el MKV.")
        if video.get("color_transfer")=="smpte2084" and streams[0].get("color_transfer")!="smpte2084":
            raise ValueError("No se conservó la transferencia PQ.")
        target.rename(dest)
        report.write_text(json.dumps(results,ensure_ascii=False,indent=2),encoding="utf8")
        print(dest)
if __name__=="__main__":
    main()
