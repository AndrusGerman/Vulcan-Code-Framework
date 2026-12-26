"""Prueba de dos pasadas por modo. La entrada YUV se decodifica una vez."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import subprocess
import tempfile
from convertir import ENC, tool, probe, color
from fractions import Fraction

def main():
    p=argparse.ArgumentParser()
    p.add_argument("video",type=Path)
    p.add_argument("--inicio", type=float,default=1920)
    p.add_argument("--frames", type=int,default=96)
    args=p.parse_args()
    src=next(v for v in probe(args.video)["streams"] if v["codec_type"]=="video")
    w,h=src["width"],src["height"]
    with tempfile.TemporaryDirectory() as tmp:
        raw=Path(tmp)/"sample.yuv"
        subprocess.run([tool("ffmpeg"),"-v","error","-ss",str(args.inicio),"-i",args.video,"-map","0:v:0",
                        "-pix_fmt","yuv420p10le","-frames:v",str(args.frames),"-f","rawvideo",raw],check=True)
        if raw.stat().st_size!=args.frames*w*h*3:
            raise ValueError("Tamaño de muestra incorrecto")
        digest=None
        for mode in ("cpu","vulkan","vulkan","cpu"):
            env=os.environ.copy()
            env.pop("VVC_MOTION_VK",None)
            if mode=="vulkan":env["VVC_MOTION_VK"]="1"
            coded=Path(tmp)/"test.266"
            result=subprocess.run([ENC,"-i",raw,"-s",f"{w}x{h}","-c","yuv420_10","--fps",src["avg_frame_rate"],
                "--preset","faster","-t","16",*color(src),"-q","30","-ip","120",
                "-v","5","-f",str(args.frames),"-o",coded],env=env,capture_output=True,check=True)
            text=(result.stderr+result.stdout).decode(errors="replace")
            if mode=="vulkan" and ("[motion-vk] calls=" not in text or "fallback" in text):
                raise RuntimeError("No se ejecutó Vulkan")
            hsh=hashlib.sha256(coded.read_bytes()).hexdigest()
            if digest and hsh!=digest:
                raise RuntimeError("Resultados distintos")
            digest=hsh
            print(json.dumps(dict(modo=mode,sha256=hsh,registro=[s for s in text.splitlines() if "Total Time" in s or "motion-vk" in s])),flush=True)
if __name__=="__main__":main()

