#!/system/bin/sh
# SPDX-License-Identifier: Apache-2.0
# rawcap.sh <out dir> <frames> <exposure:gain> ... : raw Bayer frames from the ISP main path at fixed
# exposure (lines) and analogue gain (128 = 1x), for noise measurements. Run as root. Stops
# hello-camerad for the duration and restores the normal YUV pipeline at the end.
T=/data/local/tmp
MC="$T/media-ctl -d /dev/media0"
V=$T/v4l2-ctl
out=$1; n=$2; shift 2
mkdir -p $out || exit 1
[ "$(dumpsys media.camera 2>/dev/null | grep -A1 "Active Camera Clients:" | tail -1)" = "[]" ] || { echo "camera in use"; exit 1; }
setprop ctl.stop vendor.hello-camerad
for i in 1 2 3 4 5 6 7 8 9 10; do pidof hello-camerad >/dev/null || break; sleep 0.3; done
pidof hello-camerad >/dev/null && { echo "hello-camerad still running"; exit 1; }
restore() {
	$MC -l '"rkisp1_isp":2 -> "rkisp1_resizer_selfpath":0 [1]'
	$MC -V '"rkisp1_isp":2 [fmt:YUYV8_2X8/1920x1080]'
	/vendor/bin/hello-camerad -1 >/dev/null 2>&1
	setprop ctl.start vendor.hello-camerad
}
trap restore EXIT
$MC -l '"rkisp1_isp":2 -> "rkisp1_resizer_selfpath":0 [0]' || exit 1
$MC -V '"rkisp1_isp":2 [fmt:SRGGB10_1X10/1920x1080]' || exit 1
$MC -V '"rkisp1_resizer_mainpath":0 [fmt:SRGGB10_1X10/1920x1080]' || exit 1
$MC -V '"rkisp1_resizer_mainpath":1 [fmt:SRGGB10_1X10/1920x1080]' || exit 1
for eg in "$@"; do
	e=${eg%:*}; g=${eg#*:}
	$V -d /dev/v4l-subdev4 -c exposure=$e,analogue_gain=$g || exit 1
	timeout 30 $V -d /dev/video0 --set-fmt-video=width=1920,height=1080,pixelformat=RG10 \
		--stream-mmap=4 --stream-skip=6 --stream-count=$n --stream-to=$out/raw_e${e}_g${g}.bin 2>&1 | tail -1
	ls -l $out/raw_e${e}_g${g}.bin | awk '{print $5, $NF}'
done
