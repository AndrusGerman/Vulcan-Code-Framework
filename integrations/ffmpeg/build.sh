set -e
export PATH="$(cygpath -u "$VCToolsInstallDir")/bin/Hostx64/x64:$PATH"
which cl link make nasm
if [ ! -e config.h ]; then
bash ./configure --toolchain=msvc --arch=x86_64 --target-os=win64 --disable-autodetect --disable-debug --disable-doc --disable-everything --disable-ffplay --disable-ffprobe --disable-network --enable-ffmpeg --enable-static --disable-shared --enable-protocol=file,pipe --enable-indev=lavfi --enable-filter=scale,format,aresample,aformat,testsrc2,testsrc,color,trim,setpts,null,anull,fps --enable-demuxer=rawvideo,yuv4mpegpipe,matroska,mov,ivf,vvc --enable-muxer=vvc,ivf,matroska,rawvideo,null --enable-decoder=ffv1,vvc,rawvideo,wrapped_avframe,h264,hevc,av1 --enable-parser=vvc,h264,hevc,av1 --enable-encoder=wrapped_avframe,rawvideo,libvkcf_vvc,libsvtav2 --enable-libsvtav2 --extra-cflags="-MD -I../av2/Source/API -I../../../include" --extra-ldflags="-LIBPATH:../av2/Bin/Release -LIBPATH:../../../bin"
fi
make -j10 ffmpeg.exe
