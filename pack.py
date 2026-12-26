import sys,re,os,struct
from pathlib import Path
sys.path.insert(0,str(Path(__file__).resolve().parent/'pkgs'))
import av
from fractions import Fraction
def vpack(files,dest,side=None,tb=Fraction(1001,24000)):

    total=0
    with av.open(str(dest),'w',format='matroska') as out:
        for raw,logs,n in files:
            pts=[int(x) for x in re.findall(rb'POC\s+(\d+) TId:',Path(logs).read_bytes())]
            assert sorted(pts)==list(range(n)), (logs,len(pts),n)
            with av.open(str(raw),format='vvc') as inp:
                if total==0:
                    st=out.add_stream_from_template(inp.streams.video[0],opaque=True)
                    st.time_base=tb
                    if side:
                        sound=av.open(str(side))
                        tracks={}
                        for s in sound.streams:
                            track=out.add_stream_from_template(s,opaque=True)
                            track.metadata.update({k:v for k,v in s.metadata.items() if k.lower() in ('language','title')})
                            track.disposition=s.disposition
                            tracks[s.index]=track
                        extras=(b for b in sound.demux() if b.size and b.pts is not None)
                        def pump(limit):
                            while queue and queue[0].pts*queue[0].time_base<=limit:
                                b=queue.pop()
                                b.stream=tracks[b.stream.index]
                                out.mux(b)
                                nb=next(extras,None)
                                if nb is not None:queue.append(nb)
                        queue=[next(extras)]
                count=0
                for p in inp.demux(video=0):
                    if not p.size:continue
                    p.stream=st
                    p.time_base=tb
                    p.pts=total+pts[count]
                    p.dts=total+count-16
                    p.duration=1
                    if side:pump(p.dts*tb)
                    out.mux(p)
                    count+=1
                assert count==n,(count,n)
                total+=count
        if side:
            pump(100000)
            sound.close()

