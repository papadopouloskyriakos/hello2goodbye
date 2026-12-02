// alsatool: minimal ALSA mixer/capture helper for 32-bit ARM Android (no tinyalsa on the HELLO).
// Usage:
//   alsatool ctl-list <card>
//   alsatool ctl-get  <card> <name>
//   alsatool ctl-set  <card> <name> <enum-item-name | integer>
//   alsatool refine   <pcm-device-path>
//   alsatool cap      <pcm-device-path> <channels> <rate> <seconds> <out.raw>   (S16_LE interleaved)
// Struct layouts are for arm32 EABI only.
package main

import (
	"encoding/binary"
	"fmt"
	"os"
	"strconv"
	"syscall"
	"unsafe"
)

var le = binary.LittleEndian

func ioc(dir, typ, nr, size uintptr) uintptr { return dir<<30 | size<<16 | typ<<8 | nr }
func ioctl(fd int, req uintptr, buf []byte) error {
	var p unsafe.Pointer
	if len(buf) > 0 {
		p = unsafe.Pointer(&buf[0])
	}
	_, _, e := syscall.Syscall(syscall.SYS_IOCTL, uintptr(fd), req, uintptr(p))
	if e != 0 {
		return e
	}
	return nil
}

const (
	idSize, listSize, infoSize, valSize = 64, 72, 272, 712
	hwSize                             = 604
)

func elemID(name string) []byte {
	b := make([]byte, idSize)
	le.PutUint32(b[4:], 2) // SNDRV_CTL_ELEM_IFACE_MIXER
	copy(b[16:60], name)
	return b
}
func cstr(b []byte) string {
	for i, c := range b {
		if c == 0 {
			return string(b[:i])
		}
	}
	return string(b)
}

type ctlInfo struct {
	typ, count, items uint32
	numid             uint32
}

func getInfo(fd int, id []byte) (ctlInfo, error) {
	b := make([]byte, infoSize)
	copy(b, id)
	if err := ioctl(fd, ioc(3, 'U', 0x11, infoSize), b); err != nil {
		return ctlInfo{}, err
	}
	return ctlInfo{typ: le.Uint32(b[64:]), count: le.Uint32(b[72:]), items: le.Uint32(b[80:]), numid: le.Uint32(b[0:])}, nil
}
func enumName(fd int, id []byte, item uint32) string {
	b := make([]byte, infoSize)
	copy(b, id)
	le.PutUint32(b[84:], item)
	if ioctl(fd, ioc(3, 'U', 0x11, infoSize), b) != nil {
		return "?"
	}
	return cstr(b[88:152])
}
func readVal(fd int, id []byte) ([]byte, error) {
	b := make([]byte, valSize)
	copy(b, id)
	return b, ioctl(fd, ioc(3, 'U', 0x12, valSize), b)
}
func describe(fd int, id []byte) string {
	inf, err := getInfo(fd, id)
	if err != nil {
		return "info error: " + err.Error()
	}
	v, err := readVal(fd, id)
	if err != nil {
		return "read error: " + err.Error()
	}
	s := ""
	for i := uint32(0); i < inf.count && i < 8; i++ {
		x := le.Uint32(v[72+4*i:])
		if inf.typ == 3 {
			s += fmt.Sprintf("%q ", enumName(fd, id, x))
		} else {
			s += fmt.Sprintf("%d ", int32(x))
		}
	}
	if inf.typ == 3 {
		s += "  [items:"
		for i := uint32(0); i < inf.items && i < 24; i++ {
			s += " " + enumName(fd, id, i) + ","
		}
		s += "]"
	}
	return s
}

func hwInit() []byte {
	b := make([]byte, hwSize)
	for m := 0; m < 3; m++ {
		le.PutUint32(b[4+32*m:], 0xffffffff)
		le.PutUint32(b[4+32*m+4:], 0xffffffff)
	}
	for i := 0; i < 12; i++ {
		le.PutUint32(b[260+12*i+4:], 0xffffffff)
	}
	le.PutUint32(b[512:], 0xffffffff) // rmask
	le.PutUint32(b[520:], 0xffffffff) // info
	return b
}
func setInt(b []byte, param int, v uint32) {
	o := 260 + 12*(param-8)
	le.PutUint32(b[o:], v)
	le.PutUint32(b[o+4:], v)
	le.PutUint32(b[o+8:], 4) // integer
}
func setMask(b []byte, m int, bit uint) {
	o := 4 + 32*m
	for i := 0; i < 32; i++ {
		b[o+i] = 0
	}
	le.PutUint32(b[o:], 1<<bit)
}

func main() {
	a := os.Args
	if len(a) < 3 {
		fmt.Println("usage: see source header")
		os.Exit(2)
	}
	switch a[1] {
	case "ctl-list", "ctl-get", "ctl-set":
		fd, err := syscall.Open("/dev/snd/controlC"+a[2], syscall.O_RDWR, 0)
		if err != nil {
			fmt.Println("open:", err)
			os.Exit(1)
		}
		if a[1] == "ctl-list" {
			hdr := make([]byte, listSize)
			if err := ioctl(fd, ioc(3, 'U', 0x10, listSize), hdr); err != nil {
				fmt.Println("list:", err)
				os.Exit(1)
			}
			n := le.Uint32(hdr[12:])
			ids := make([]byte, int(n)*idSize)
			le.PutUint32(hdr[4:], n)
			le.PutUint32(hdr[16:], uint32(uintptr(unsafe.Pointer(&ids[0]))))
			if err := ioctl(fd, ioc(3, 'U', 0x10, listSize), hdr); err != nil {
				fmt.Println("list2:", err)
				os.Exit(1)
			}
			for i := 0; i < int(n); i++ {
				id := ids[i*idSize : (i+1)*idSize]
				fmt.Printf("%-40s %s\n", cstr(id[16:60]), describe(fd, id))
			}
			return
		}
		id := elemID(a[3])
		if a[1] == "ctl-get" {
			fmt.Println(a[3], "=", describe(fd, id))
			return
		}
		inf, err := getInfo(fd, id)
		if err != nil {
			fmt.Println("info:", err)
			os.Exit(1)
		}
		var val uint32
		found := false
		if inf.typ == 3 {
			for i := uint32(0); i < inf.items; i++ {
				if enumName(fd, id, i) == a[4] {
					val, found = i, true
				}
			}
		}
		if !found {
			x, err := strconv.Atoi(a[4])
			if err != nil {
				fmt.Println("no such enum item:", a[4])
				os.Exit(1)
			}
			val = uint32(x)
		}
		b := make([]byte, valSize)
		copy(b, id)
		for i := uint32(0); i < inf.count; i++ {
			le.PutUint32(b[72+4*i:], val)
		}
		if err := ioctl(fd, ioc(3, 'U', 0x13, valSize), b); err != nil {
			fmt.Println("write:", err)
			os.Exit(1)
		}
		fmt.Println(a[3], "=", describe(fd, id))
	case "refine":
		fd, err := syscall.Open(a[2], syscall.O_RDWR|syscall.O_NONBLOCK, 0)
		if err != nil {
			fmt.Println("open:", err)
			os.Exit(1)
		}
		b := hwInit()
		if err := ioctl(fd, ioc(3, 'A', 0x10, hwSize), b); err != nil {
			fmt.Println("refine:", err)
			os.Exit(1)
		}
		names := map[int]string{8: "sample_bits", 10: "channels", 11: "rate", 13: "period_size", 15: "periods"}
		for _, p := range []int{8, 10, 11, 13, 15} {
			o := 260 + 12*(p-8)
			fmt.Printf("%-12s min=%d max=%d\n", names[p], le.Uint32(b[o:]), le.Uint32(b[o+4:]))
		}
		fmt.Printf("format mask  0x%08x\n", le.Uint32(b[4+32:]))
	case "cap":
		ch, _ := strconv.Atoi(a[3])
		rate, _ := strconv.Atoi(a[4])
		secs, _ := strconv.Atoi(a[5])
		fd, err := syscall.Open(a[2], syscall.O_RDWR, 0)
		if err != nil {
			fmt.Println("open:", err)
			os.Exit(1)
		}
		b := hwInit()
		setMask(b, 0, 3) // ACCESS RW_INTERLEAVED
		setMask(b, 1, 2) // FORMAT S16_LE
		setMask(b, 2, 0) // SUBFORMAT STD
		setInt(b, 8, 16)
		setInt(b, 9, uint32(16*ch))
		setInt(b, 10, uint32(ch))
		setInt(b, 11, uint32(rate))
		setInt(b, 13, 1024)
		setInt(b, 15, 4)
		if err := ioctl(fd, ioc(3, 'A', 0x11, hwSize), b); err != nil {
			fmt.Println("hw_params:", err)
			os.Exit(1)
		}
		if err := ioctl(fd, ioc(0, 'A', 0x40, 0), nil); err != nil {
			fmt.Println("prepare:", err)
			os.Exit(1)
		}
		out, err := os.Create(a[6])
		if err != nil {
			fmt.Println("create:", err)
			os.Exit(1)
		}
		defer out.Close()
		want := ch * 2 * rate * secs
		buf := make([]byte, 1024*ch*2)
		got := 0
		for got < want {
			n, err := syscall.Read(fd, buf)
			if err != nil {
				fmt.Println("read:", err, "after", got, "bytes")
				os.Exit(1)
			}
			out.Write(buf[:n])
			got += n
		}
		fmt.Println("captured", got, "bytes")
	}
}
